// SPDX-FileCopyrightText: 2026 The dde-rpm-installer contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "dnf5_backend.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusPendingCallWatcher>
#include <QDBusServiceWatcher>
#include <QLocale>
#include <QRegularExpression>

#include <fcntl.h>
#include <unistd.h>

#include "utils/ddlog.h"

static const QString kService = QStringLiteral("org.rpm.dnf.v0");
static const QString kManagerPath = QStringLiteral("/org/rpm/dnf/v0");
static const QString kManager = QStringLiteral("org.rpm.dnf.v0.SessionManager");
static const QString kBase = QStringLiteral("org.rpm.dnf.v0.Base");
static const QString kGoal = QStringLiteral("org.rpm.dnf.v0.Goal");
static const QString kRpm = QStringLiteral("org.rpm.dnf.v0.rpm.Rpm");
static const QString kRepo = QStringLiteral("org.rpm.dnf.v0.rpm.Repo");

// The daemon sends no error code for these, only the English text.
static const QString kNotAuthorized = QStringLiteral("Not authorized");
static const QString kNoRepositories = QStringLiteral("Cannot load repositories.");

// libdnf5::ProblemRules: removal of a protected package, removal of the running
// kernel, and broken dependencies of a protected package
static const QList<uint> kProtectionRules{26, 27, 55};

// the share of the progress bar for the downloads, when there are any
static constexpr double kDownloadShare = 50.0;

// The daemon always writes the epoch, nobody else does when it is zero.
static QString shown(const QVariant &nevra)
{
    return nevra.toString().replace("-0:", "-");
}

static QString scriptName(uint type)
{
    // libdnf5::rpm::TransactionCallbacks::ScriptType
    static const QStringList kNames{QString(),
                                    "%pre",
                                    "%post",
                                    "%preun",
                                    "%postun",
                                    "%pretrans",
                                    "%posttrans",
                                    "%triggerprein",
                                    "%triggerin",
                                    "%triggerun",
                                    "%triggerpostun",
                                    "sysusers",
                                    "%preuntrans",
                                    "%postuntrans"};
    return kNames.value(int(type));
}

qint64 Dnf5Backend::Plan::downloadSize() const
{
    qint64 total = 0;
    for (const Item &item : items) {
        if (!item.local && Item::Removes != item.change && Item::Replaces != item.change)
            total += item.downloadSize;
    }
    return total;
}

Dnf5Backend::Dnf5Backend(QObject *parent)
    : QObject(parent)
{
    qRegisterMetaType<Dnf5Backend::Plan>();

    m_lockTimer.setInterval(1000);
    connect(&m_lockTimer, &QTimer::timeout, this, &Dnf5Backend::waitForLock);

    auto *watcher = new QDBusServiceWatcher(
        kService, QDBusConnection::systemBus(), QDBusServiceWatcher::WatchForUnregistration, this);
    connect(watcher, &QDBusServiceWatcher::serviceUnregistered, this, [this] {
        m_session.clear();
        if (isBusy())
            fail(ServiceUnavailable, tr("The package service stopped unexpectedly"));
    });
}

Dnf5Backend::~Dnf5Backend()
{
    closeSession();
}

static void sendClose(const QString &session)
{
    QDBusMessage message = QDBusMessage::createMethodCall(kService, kManagerPath, kManager, "close_session");
    message.setArguments({QVariant::fromValue(QDBusObjectPath(session))});
    QDBusConnection::systemBus().send(message);
}

void Dnf5Backend::call(
    const QString &path, const QString &interface, const QString &method, const QVariantList &arguments, const Reply &reply)
{
    QDBusMessage message = QDBusMessage::createMethodCall(kService, path, interface, method);
    message.setArguments(arguments);
    message.setInteractiveAuthorizationAllowed(true);

    // The answer can wait for a password, for metadata or for a whole
    // transaction. A daemon that dies is noticed by the service watcher.
    ++m_pendingCalls;
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(message, INT_MAX), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, path, reply, generation = m_generation](auto *finished) {
        finished->deleteLater();
        const QDBusMessage answer = finished->reply();
        if (generation == m_generation) {
            --m_pendingCalls;
            reply(answer);
            return;
        }
        // The user gave up while the daemon was busy. Leave nothing behind.
        if (path != kManagerPath)
            sendClose(path);
        else if (answer.signature() == "o")
            sendClose(answer.arguments().constFirst().value<QDBusObjectPath>().path());
    });
}

static QVariantMap sessionOptions(bool withRepositories)
{
    return {{"load_system_repo", true},
            {"load_available_repos", withRepositories},
            // the language of the dependency problems
            {"locale", QLocale().name() + ".UTF-8"}};
}

void Dnf5Backend::prepare(const QList<Request> &requests)
{
    if (isBusy()) {
        qCWarning(appLog) << "prepare() called while busy";
        return;
    }
    ++m_generation;
    m_pendingCalls = 0;
    m_state = Preparing;
    m_requests = requests;
    m_plan = {};
    m_downloads.clear();
    m_elementsDone = m_elementsTotal = m_currentElement = 0;
    m_percent = 0;
    m_packagesDone = 0;
    m_failedScript.clear();
    m_rpmStarted = false;
    setCancelable(true);
    openSession(true);
}

void Dnf5Backend::openSession(bool withRepositories)
{
    m_withRepositories = withRepositories;
    m_plan.offline = !withRepositories;
    call(kManagerPath, kManager, "open_session", {sessionOptions(withRepositories)}, [this](const QDBusMessage &reply) {
        if (QDBusMessage::ErrorMessage == reply.type()) {
            failWith(reply);
            return;
        }
        m_session = reply.arguments().constFirst().value<QDBusObjectPath>().path();
        connectSignals(true);
        queueNext(0);
    });
}

void Dnf5Backend::queueNext(int index)
{
    if (index >= m_requests.size()) {
        Q_EMIT output(tr("Resolving dependencies"));
        resolve(false);
        return;
    }

    static const QHash<Action, QString> kMethods{{Install, "install"},
                                                 {Upgrade, "upgrade"},
                                                 {Downgrade, "downgrade"},
                                                 {Reinstall, "reinstall"},
                                                 {Remove, "remove"}};
    const Request &request = m_requests.at(index);
    // The daemon asks for the password here when the package is a file.
    call(m_session,
         kRpm,
         kMethods.value(request.action),
         {QStringList{request.spec}, QVariantMap{{"interactive", true}}},
         [this, index](const QDBusMessage &reply) {
             if (QDBusMessage::ErrorMessage == reply.type())
                 failWith(reply);
             else
                 queueNext(index + 1);
         });
}

void Dnf5Backend::resolve(bool allowErasing)
{
    call(m_session,
         kGoal,
         "resolve",
         {QVariantMap{{"allow_erasing", allowErasing}, {"interactive", true}}},
         [this, allowErasing](const QDBusMessage &reply) {
             if (QDBusMessage::ErrorMessage == reply.type()) {
                 // A file whose dependencies are all installed does not need them.
                 if (m_withRepositories && reply.errorMessage() == kNoRepositories) {
                     Q_EMIT output(tr("The repositories cannot be reached. Trying without them."));
                     closeSession();
                     openSession(false);
                     return;
                 }
                 failWith(reply);
                 return;
             }

             enum { NoProblem, Warning, Failed };
             if (Failed == reply.arguments().at(1).toUInt()) {
                 // Ask again, now allowing it to remove what conflicts. The
                 // user decides when the list of packages is shown.
                 if (allowErasing)
                     explainProblems();
                 else
                     resolve(true);
                 return;
             }

             static const QHash<QString, Item::Change> kChanges{{"Install", Item::Installs},
                                                                {"Upgrade", Item::Upgrades},
                                                                {"Downgrade", Item::Downgrades},
                                                                {"Reinstall", Item::Reinstalls},
                                                                {"Remove", Item::Removes},
                                                                {"Replaced", Item::Replaces}};
             const auto items = reply.arguments().constFirst().value<QDBusArgument>();
             items.beginArray();
             while (!items.atEnd()) {
                 QString type, action, reason;
                 QVariantMap attributes, object;
                 items.beginStructure();
                 items >> type >> action >> reason >> attributes >> object;
                 items.endStructure();
                 if (type != "Package" || !kChanges.contains(action))
                     continue;

                 Item item;
                 item.change = kChanges.value(action);
                 item.unused = "Clean" == reason;
                 item.name = object.value("name").toString();
                 item.version = object.value("evr").toString();
                 item.arch = object.value("arch").toString();
                 item.fullNevra = object.value("full_nevra").toString();
                 item.repository = object.value("repo_id").toString();
                 item.local = "@commandline" == item.repository;
                 item.downloadSize = object.value("download_size").toLongLong();
                 m_plan.items << item;
             }
             items.endArray();
             m_plan.erasing = allowErasing;
             m_state = Prepared;
             Q_EMIT planReady(m_plan);
         });
}

void Dnf5Backend::explainProblems()
{
    call(m_session, kGoal, "get_transaction_problems", {}, [this](const QDBusMessage &reply) {
        bool isProtected = false;
        if (QDBusMessage::ReplyMessage == reply.type()) {
            const auto problems = reply.arguments().constFirst().value<QDBusArgument>();
            problems.beginArray();
            while (!problems.atEnd()) {
                QVariantMap problem;
                problems >> problem;
                if (!problem.contains("solver_problems"))
                    continue;
                // aa(uas): the rules of each problem
                const auto solver = problem.value("solver_problems").value<QDBusArgument>();
                solver.beginArray();
                while (!solver.atEnd()) {
                    solver.beginArray();
                    while (!solver.atEnd()) {
                        uint rule = 0;
                        QStringList parameters;
                        solver.beginStructure();
                        solver >> rule >> parameters;
                        solver.endStructure();
                        isProtected = isProtected || kProtectionRules.contains(rule);
                    }
                    solver.endArray();
                }
                solver.endArray();
            }
            problems.endArray();
        }

        call(m_session, kGoal, "get_transaction_problems_string", {}, [this, isProtected](const QDBusMessage &reply) {
            QString text;
            if (QDBusMessage::ReplyMessage == reply.type())
                text = reply.arguments().constFirst().toStringList().join('\n').trimmed();
            // the name of the repository the files are in, in every language
            text.remove(QRegularExpression(" \\S+ @commandline"));
            fail(isProtected ? ProtectedPackage : Unresolvable, text);
        });
    });
}

void Dnf5Backend::run()
{
    if (Prepared != m_state) {
        qCWarning(appLog) << "run() called without a plan";
        return;
    }
    m_state = WaitingForLock;
    waitForLock();
    if (WaitingForLock == m_state) {
        Q_EMIT output(tr("Another program is installing or removing packages. Waiting for it to finish."));
        m_lockTimer.start();
    }
}

/**
   @return true if another process holds the lock on `path`. The daemon does not
           wait for these locks, it fails at once.
 */
static bool isLocked(const char *path)
{
    const int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0)
        return false;
    struct flock lock = {};
    lock.l_type = F_WRLCK;
    lock.l_whence = SEEK_SET;
    const bool locked = 0 == fcntl(fd, F_GETLK, &lock) && F_UNLCK != lock.l_type;
    close(fd);
    return locked;
}

void Dnf5Backend::waitForLock()
{
    if (isLocked("/usr/lib/sysimage/rpm/.rpm.lock") || isLocked("/run/dnf/rpmtransaction.lock"))
        return;
    m_lockTimer.stop();
    if (m_plan.downloadSize() > 0)
        download();
    else
        startTransaction();
}

/**
   Downloads the packages in a step of its own. The daemon only looks at
   Goal.cancel after do_transaction ends (it holds the same lock), so stopping
   means to forget this step: the system was not touched yet.
 */
void Dnf5Backend::download()
{
    m_state = Downloading;
    call(m_session,
         kGoal,
         "do_transaction",
         {QVariantMap{{"interactive", true}, {"downloadonly", true}}},
         [this](const QDBusMessage &reply) {
             if (QDBusMessage::ErrorMessage == reply.type())
                 failWith(reply);
             else
                 startTransaction();
         });
}

void Dnf5Backend::startTransaction()
{
    m_state = Running;
    // From here on stopping would leave the system half changed.
    setCancelable(false);
    call(m_session,
         kGoal,
         "do_transaction",
         {QVariantMap{{"interactive", true}, {"comment", "dde-rpm-installer"}}},
         [this](const QDBusMessage &reply) {
             // RPM counts a failed %post as an error of the transaction, even
             // though every package is in its place.
             const bool changed = !m_failedScript.isEmpty() && m_packagesDone >= m_plan.items.size();
             if (QDBusMessage::ErrorMessage == reply.type() && !changed) {
                 failWith(reply);
                 return;
             }
             closeSession();
             m_state = Idle;
             Q_EMIT progressChanged(100);
             Q_EMIT finished(m_failedScript);
         });
}

void Dnf5Backend::cancel()
{
    if (!m_cancelable)
        return;
    if (Downloading == m_state)
        call(m_session, kGoal, "cancel", {}, [](const QDBusMessage &) {});  // for a daemon that listens
    fail(Cancelled, QString());
}

void Dnf5Backend::confirmKey(const QString &keyId, bool accepted)
{
    if (m_session.isEmpty())
        return;
    call(m_session, kRepo, "confirm_key_with_options", {keyId, accepted, QVariantMap{{"interactive", true}}}, [](const QDBusMessage &reply) {
        if (QDBusMessage::ErrorMessage == reply.type())
            qCWarning(appLog) << "Cannot confirm the key:" << reply.errorMessage();
    });
}

void Dnf5Backend::findNewest(const QString &name, const QString &arch)
{
    // Independent of the transaction: its own session, and no generation check.
    auto send = [this](const QString &path, const QString &interface, const QString &method, const QVariantList &arguments, const Reply &reply) {
        QDBusMessage message = QDBusMessage::createMethodCall(kService, path, interface, method);
        message.setArguments(arguments);
        auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(message, INT_MAX), this);
        connect(watcher, &QDBusPendingCallWatcher::finished, this, [reply](auto *finished) {
            finished->deleteLater();
            reply(finished->reply());
        });
    };

    send(kManagerPath, kManager, "open_session", {sessionOptions(true)}, [=, this](const QDBusMessage &opened) {
        if (QDBusMessage::ErrorMessage == opened.type()) {
            qCInfo(appLog) << "No session to query the repositories:" << opened.errorMessage();
            return;
        }
        const QString session = opened.arguments().constFirst().value<QDBusObjectPath>().path();
        const QVariantMap options{{"package_attrs", QStringList{"evr", "repo_id", "nevra"}},
                                  {"scope", "available"},
                                  {"patterns", QStringList{name}},
                                  {"arch", QStringList{arch, "noarch"}},
                                  {"with_provides", false},
                                  {"with_filenames", false},
                                  {"with_binaries", false},
                                  {"with_src", false},
                                  {"icase", false},
                                  {"latest-limit", 1}};
        send(session, kRpm, "list", {options}, [=, this](const QDBusMessage &reply) {
            send(kManagerPath, kManager, "close_session", {QVariant::fromValue(QDBusObjectPath(session))}, [](const QDBusMessage &) {});
            if (QDBusMessage::ErrorMessage == reply.type()) {
                qCInfo(appLog) << "Cannot query the repositories:" << reply.errorMessage();
                return;
            }
            const auto packages = reply.arguments().constFirst().value<QDBusArgument>();
            QVariantMap newest;
            packages.beginArray();
            while (!packages.atEnd())
                packages >> newest;
            packages.endArray();
            Q_EMIT newestAvailable(name,
                                   arch,
                                   {newest.value("evr").toString(),
                                    newest.value("nevra").toString(),
                                    newest.value("repo_id").toString()});
        });
    });
}

void Dnf5Backend::connectSignals(bool connectThem)
{
    const struct
    {
        const QString &interface;
        const char *name;
        const char *slot;
    } kSignals[] = {
        {kBase, "download_add_new", SLOT(onDownloadAdded(QDBusMessage))},
        {kBase, "download_progress", SLOT(onDownloadProgress(QDBusMessage))},
        {kBase, "download_end", SLOT(onDownloadEnded(QDBusMessage))},
        {kBase, "repo_key_import_request", SLOT(onKeyImportRequest(QDBusMessage))},
        {kRpm, "transaction_before_begin", SLOT(onBeforeBegin(QDBusMessage))},
        {kRpm, "transaction_elem_progress", SLOT(onElementProgress(QDBusMessage))},
        {kRpm, "transaction_action_start", SLOT(onActionStart(QDBusMessage))},
        {kRpm, "transaction_action_progress", SLOT(onActionProgress(QDBusMessage))},
        {kRpm, "transaction_action_stop", SLOT(onActionStop(QDBusMessage))},
        {kRpm, "transaction_script_start", SLOT(onScriptStart(QDBusMessage))},
        {kRpm, "transaction_script_stop", SLOT(onScriptStop(QDBusMessage))},
        {kRpm, "transaction_unpack_error", SLOT(onUnpackError(QDBusMessage))},
    };
    QDBusConnection bus = QDBusConnection::systemBus();
    for (const auto &entry : kSignals) {
        if (connectThem)
            bus.connect(kService, m_session, entry.interface, entry.name, this, entry.slot);
        else
            bus.disconnect(kService, m_session, entry.interface, entry.name, this, entry.slot);
    }
}

void Dnf5Backend::setCancelable(bool cancelable)
{
    if (m_cancelable == cancelable)
        return;
    m_cancelable = cancelable;
    Q_EMIT cancelableChanged(cancelable);
}

void Dnf5Backend::closeSession()
{
    if (m_session.isEmpty())
        return;
    connectSignals(false);
    // Closing a session that is still working blocks the daemon for everybody
    // until that work ends. In that case call() closes it when the answer comes.
    if (0 == m_pendingCalls)
        sendClose(m_session);
    m_session.clear();
}

void Dnf5Backend::fail(Error error, const QString &message)
{
    qCWarning(appLog) << "Transaction failed:" << error << message;
    m_lockTimer.stop();
    closeSession();
    ++m_generation;  // ignore the answers that are still on their way
    m_pendingCalls = 0;
    m_state = Idle;
    setCancelable(false);
    Q_EMIT failed(error, message);
}

void Dnf5Backend::failWith(const QDBusMessage &message)
{
    if (message.errorMessage() == kNotAuthorized) {
        fail(NotAuthorized, QString());
        return;
    }
    static const QStringList kNoService{"org.freedesktop.DBus.Error.ServiceUnknown",
                                        "org.freedesktop.DBus.Error.NameHasNoOwner",
                                        "org.freedesktop.DBus.Error.Spawn.ChildExited",
                                        "org.freedesktop.DBus.Error.Disconnected"};
    if (kNoService.contains(message.errorName()) || message.errorName().startsWith("org.freedesktop.systemd1.")) {
        fail(ServiceUnavailable, tr("The package service dnf5daemon-server is not available"));
        return;
    }
    if (Running == m_state && !m_failedScript.isEmpty()) {
        fail(TransactionFailed, m_failedScript);
        return;
    }
    fail(Preparing == m_state ? Unresolvable : TransactionFailed, message.errorMessage());
}

// The first argument of every signal is the path of the session.

void Dnf5Backend::onDownloadAdded(const QDBusMessage &message)
{
    const QVariantList arguments = message.arguments();
    const QString id = arguments.value(1).toString();
    const QString description = shown(arguments.value(2));
    if (!m_downloads.contains(id))
        Q_EMIT output(tr("Downloading %1").arg(description));
    m_downloads[id] = {description, qMax<qint64>(0, arguments.value(3).toLongLong()), 0};
}

void Dnf5Backend::onDownloadProgress(const QDBusMessage &message)
{
    const QVariantList arguments = message.arguments();
    Download &download = m_downloads[arguments.value(1).toString()];
    download.total = qMax<qint64>(download.total, arguments.value(2).toLongLong());
    download.done = arguments.value(3).toLongLong();
    updateProgress();
}

void Dnf5Backend::onDownloadEnded(const QDBusMessage &message)
{
    const QVariantList arguments = message.arguments();
    Download &download = m_downloads[arguments.value(1).toString()];
    enum { Successful, AlreadyExists, Error };
    if (Error == arguments.value(2).toUInt()) {
        Q_EMIT output(tr("Failed to download %1: %2").arg(download.description, arguments.value(3).toString()));
        return;
    }
    download.done = download.total;
    updateProgress();
}

void Dnf5Backend::onKeyImportRequest(const QDBusMessage &message)
{
    const QVariantList arguments = message.arguments();
    Q_EMIT keyConfirmationRequested(arguments.value(1).toString(),
                                    arguments.value(2).toStringList(),
                                    arguments.value(3).toString(),
                                    arguments.value(4).toString());
}

void Dnf5Backend::onBeforeBegin(const QDBusMessage &message)
{
    m_rpmStarted = true;
    m_elementsTotal = message.arguments().value(1).toDouble();
}

void Dnf5Backend::onElementProgress(const QDBusMessage &message)
{
    m_elementsDone = message.arguments().value(2).toDouble();
    m_elementsTotal = message.arguments().value(3).toDouble();
    m_currentElement = 0;
    updateProgress();
}

void Dnf5Backend::onActionStart(const QDBusMessage &message)
{
    enum { InstallAction, EraseAction, UpgradeAction, DowngradeAction, ReinstallAction, CleanupAction };
    const QString nevra = message.arguments().value(1).toString();
    QString line;
    switch (message.arguments().value(2).toUInt()) {
        case InstallAction:
            line = tr("Installing %1");
            break;
        case UpgradeAction:
            line = tr("Updating %1");
            break;
        case DowngradeAction:
            line = tr("Downgrading %1");
            break;
        case ReinstallAction:
            line = tr("Reinstalling %1");
            break;
        default:
            line = tr("Removing %1");
            break;
    }
    Q_EMIT output(line.arg(shown(nevra)));
    Q_EMIT packageStarted(nevra);
}

void Dnf5Backend::onActionProgress(const QDBusMessage &message)
{
    const double total = message.arguments().value(3).toDouble();
    m_currentElement = total > 0 ? qMin(1.0, message.arguments().value(2).toDouble() / total) : 0;
    updateProgress();
}

void Dnf5Backend::onActionStop(const QDBusMessage &message)
{
    m_currentElement = 1;
    ++m_packagesDone;
    updateProgress();
    Q_EMIT packageFinished(message.arguments().value(1).toString());
}

void Dnf5Backend::onScriptStart(const QDBusMessage &message)
{
    Q_EMIT output(tr("Running the %1 script of %2")
                      .arg(scriptName(message.arguments().value(2).toUInt()), shown(message.arguments().value(1))));
}

void Dnf5Backend::onScriptStop(const QDBusMessage &message)
{
    if (0 == message.arguments().value(3).toULongLong())
        return;
    // The daemon does not send the output of the script, it is in its journal.
    m_failedScript = tr("The %1 script of %2 failed. Its output is in the system log: journalctl -u dnf5daemon-server")
                         .arg(scriptName(message.arguments().value(2).toUInt()), shown(message.arguments().value(1)));
    Q_EMIT output(m_failedScript);
}

void Dnf5Backend::onUnpackError(const QDBusMessage &message)
{
    Q_EMIT output(tr("Failed to unpack %1").arg(shown(message.arguments().value(1))));
}

void Dnf5Backend::updateProgress()
{
    if (Running != m_state && Downloading != m_state)
        return;  // the metadata of the repositories, while it resolves

    double percent = 0;
    if (!m_rpmStarted) {
        double done = 0;
        double total = 0;
        for (auto it = m_downloads.cbegin(); it != m_downloads.cend(); ++it) {
            if (it.key().startsWith("package:")) {
                done += double(it->done);
                total += double(it->total);
            }
        }
        percent = total > 0 ? kDownloadShare * done / total : 0;
    } else {
        const double start = m_plan.downloadSize() > 0 ? kDownloadShare : 0;
        const double part = m_elementsTotal > 0 ? qMin(1.0, (m_elementsDone + m_currentElement) / m_elementsTotal) : 0;
        percent = start + (100 - start) * part;
    }
    // 100 is for finished()
    const int value = qBound(m_percent, int(percent), 99);
    if (value != m_percent) {
        m_percent = value;
        Q_EMIT progressChanged(value);
    }
}
