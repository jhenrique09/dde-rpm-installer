// SPDX-FileCopyrightText: 2026 The dde-rpm-installer contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "rpm_list_model.h"

#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <QStorageInfo>
#include <QtConcurrent>

#include <unistd.h>

#include "utils/ddlog.h"

/**
   @return true if root can read the file and the daemon takes the path for a
           file: it only does when the name ends with ".rpm".
 */
static bool isUsableByDaemon(const QString &path)
{
    static const QStringList kUserOnly{"fuse", "gvfs", "cifs", "smb", "nfs", "9p"};
    if (!path.endsWith(".rpm"))
        return false;
    const QString fileSystem = QString::fromLatin1(QStorageInfo(path).fileSystemType());
    // "fuseblk" is a disk mounted by the system, for all users
    return "fuseblk" == fileSystem || std::none_of(kUserOnly.cbegin(), kUserOnly.cend(), [&](const QString &type) {
        return fileSystem.startsWith(type);
    });
}

static QByteArray digestOf(const QString &path)
{
    QFile file(path);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!file.open(QIODevice::ReadOnly) || !hash.addData(&file))
        return {};
    return hash.result();
}

RpmListModel::RpmListModel(QObject *parent)
    : QAbstractListModel(parent)
{
    m_reader.setMaxThreadCount(1);

    connect(&m_backend, &Dnf5Backend::planReady, this, &RpmListModel::onPlanReady);
    connect(&m_backend, &Dnf5Backend::finished, this, &RpmListModel::onFinished);
    connect(&m_backend, &Dnf5Backend::failed, this, &RpmListModel::onFailed);
    connect(&m_backend, &Dnf5Backend::newestAvailable, this, &RpmListModel::onNewestAvailable);
    connect(&m_backend, &Dnf5Backend::cancelableChanged, this, [this](bool cancelable) {
        // the backend only knows about its part of the operation
        if (Working == m_step)
            Q_EMIT cancelableChanged(cancelable);
    });
    connect(&m_backend, &Dnf5Backend::progressChanged, this, &RpmListModel::progressChanged);
    connect(&m_backend, &Dnf5Backend::output, this, &RpmListModel::outputAvailable);
    connect(&m_backend, &Dnf5Backend::keyConfirmationRequested, this, &RpmListModel::keyConfirmationRequested);
    connect(&m_backend, &Dnf5Backend::packageStarted, this, [this](const QString &nevra) {
        const int row = rowOf(nevra);
        // an update removes the old version at the end, with another version
        if (row >= 0 && Pkg::Waiting == m_rows.at(row).status) {
            setStatus(row, Pkg::Operating);
            Q_EMIT currentRowChanged(row);
        }
    });
    connect(&m_backend, &Dnf5Backend::packageFinished, this, [this](const QString &nevra) {
        const int row = rowOf(nevra);
        if (row >= 0)
            setStatus(row, Pkg::Success);
    });
}

RpmListModel::~RpmListModel()
{
    m_reader.clear();
    m_reader.waitForDone();
}

int RpmListModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_rows.size());
}

QVariant RpmListModel::data(const QModelIndex &index, int role) const
{
    if (!checkIndex(index, CheckIndexOption::IndexIsValid))
        return {};
    const Row &row = m_rows.at(index.row());
    switch (role) {
        case NameRole:
            return row.package.name;
        case VersionRole:
            return row.package.version;
        case SummaryRole:
            return row.package.summary;
        case InstallStateRole:
            return row.package.installState;
        case InstalledVersionRole:
            return row.package.installed.version;
        case OperateStatusRole:
            return row.status;
        case ErrorRole:
            return Pkg::Failed == row.status ? row.failReason : row.refusal;
        case WarningRole:
            for (const Rpm::Notice &notice : notices(index.row())) {
                if (notice.needsConfirmation)
                    return notice.text;
            }
            return {};
        default:
            return {};
    }
}

QList<Rpm::Notice> RpmListModel::notices(int row) const
{
    if (!m_rows.at(row).refusal.isEmpty())
        return {};
    return Rpm::Notices::of(m_rows.at(row).package, m_rows.at(row).misaligned, sysconf(_SC_PAGESIZE));
}

bool RpmListModel::hasInstallable() const
{
    return std::any_of(m_rows.cbegin(), m_rows.cend(), [](const Row &row) { return row.refusal.isEmpty(); });
}

// Opening files

void RpmListModel::appendPackages(const QStringList &paths)
{
    if (!isWorkerPrepare()) {
        qCInfo(appLog) << "Busy, not opening" << paths;
        return;
    }
    m_queue += paths;
    if (m_reading || m_queue.isEmpty())
        return;

    m_reading = true;
    Q_EMIT appendStarted();
    const QStringList files = std::exchange(m_queue, {});
    QtConcurrent::run(&m_reader, [this, files] {
        QList<Rpm::Package> packages;
        for (const QString &file : files) {
            QMetaObject::invokeMethod(
                this, [=, this, total = files.size()] { Q_EMIT appendProgress(int(packages.size()), int(total)); }, Qt::QueuedConnection);
            const QString path = QFileInfo(file).canonicalFilePath();
            packages << Rpm::readPackage(path.isEmpty() ? file : path);
        }
        return packages;
    }).then(this, [this](const QList<Rpm::Package> &packages) { onPackagesRead(packages); });
}

void RpmListModel::onPackagesRead(const QList<Rpm::Package> &packages)
{
    m_reading = false;
    QList<Row> added;
    for (const Rpm::Package &package : packages) {
        const QString file = QFileInfo(package.path).fileName();
        if (Rpm::Package::CannotOpen == package.error) {
            Q_EMIT appendFailed(Pkg::PackageNotReadable, file);
            continue;
        }
        if (!package.isValid()) {
            Q_EMIT appendFailed(Pkg::PackageInvalid, file);
            continue;
        }

        const QList<Row> all = m_rows + added;
        const auto same = std::find_if(all.cbegin(), all.cend(), [&](const Row &row) {
            return row.package.name == package.name && row.package.arch == package.arch &&
                   row.package.source == package.source &&
                   (!package.installOnly || row.package.version == package.version);
        });
        if (same != all.cend()) {
            const bool equal = same->package.version == package.version;
            Q_EMIT appendFailed(equal ? Pkg::PackageAlreadyExists : Pkg::PackageOtherVersion, package.name);
            continue;
        }
        Row row;
        row.package = package;
        row.refusal = Rpm::Notices::refusal(package);
        added << row;
    }

    if (!added.isEmpty()) {
        const int first = int(m_rows.size());
        beginInsertRows({}, first, first + int(added.size()) - 1);
        m_rows += added;
        endInsertRows();
        for (int row = first; row < m_rows.size(); ++row)
            checkPageSize(row);
        if (1 == m_rows.size() && m_rows.first().refusal.isEmpty())
            m_backend.findNewest(m_rows.first().package.name, m_rows.first().package.arch);
    }
    Q_EMIT appendFinished();
    if (!added.isEmpty())
        Q_EMIT packageCountChanged(int(m_rows.size()));
    if (!m_queue.isEmpty())
        appendPackages({});
}

/**
   Reading every program of a package takes a while, so this comes after the
   package is on the screen.
 */
void RpmListModel::checkPageSize(int row)
{
    const Rpm::Package &package = m_rows.at(row).package;
    const long pageSize = sysconf(_SC_PAGESIZE);
    // Fedora, Aurora and the Copr of the desktop build for all page sizes.
    if (pageSize <= 4096 || "noarch" == package.arch || !m_rows.at(row).refusal.isEmpty() ||
        Rpm::Origin::Fedora == package.origin.kind || package.origin.isPlatform())
        return;

    QtConcurrent::run(&m_reader, [path = package.path, pageSize] {
        return Rpm::filesBelowPageSize(path, pageSize);
    }).then(this, [this, digest = package.digest](const QStringList &files) {
        for (int row = 0; row < m_rows.size() && !files.isEmpty(); ++row) {
            if (m_rows.at(row).package.digest == digest) {
                m_rows[row].misaligned = files;
                Q_EMIT dataChanged(index(row), index(row));
            }
        }
    });
}

void RpmListModel::onNewestAvailable(const QString &name, const QString &arch, const Dnf5Backend::Available &available)
{
    if (m_rows.size() != 1 || available.version.isEmpty())
        return;
    const Rpm::Package &package = m_rows.first().package;
    if (package.name != name || package.arch != arch)
        return;
    const int order = Rpm::compareVersions(available.version, package.version);
    const bool trusted = Rpm::Signature::Trusted == package.signature.status;
    const bool installed =
        package.installed.found && Rpm::compareVersions(available.version, package.installed.version) <= 0;
    // The same version is only better when it comes with the signature this file lacks.
    if (installed || order < 0 || (0 == order && trusted))
        return;
    m_rows.first().newer = available;
    Q_EMIT dataChanged(index(0), index(0));
}

void RpmListModel::removePackage(int row)
{
    if (!isWorkerPrepare() || row < 0 || row >= m_rows.size())
        return;
    beginRemoveRows({}, row, row);
    m_rows.removeAt(row);
    endRemoveRows();
    Q_EMIT packageCountChanged(int(m_rows.size()));
}

void RpmListModel::reset()
{
    ++m_generation;
    m_queue.clear();
    beginResetModel();
    m_rows.clear();
    endResetModel();
    m_status = WorkerPrepare;
    m_copies.reset();
}

// Installing and removing

void RpmListModel::start(WorkerStatus status)
{
    ++m_generation;
    m_status = status;
    m_step = Checking;
    m_plan = {};
    m_warning.clear();
    m_succeeded = m_needsRestart = false;
    m_repositoryRow = -1;
    for (int row = 0; row < m_rows.size(); ++row) {
        if (m_rows.at(row).refusal.isEmpty())
            setStatus(row, Pkg::Waiting);
        else
            setStatus(row, Pkg::Failed, m_rows.at(row).refusal);
    }
    Q_EMIT workerStarted();
    Q_EMIT cancelableChanged(true);
}

void RpmListModel::install()
{
    if (!isWorkerPrepare() || !hasInstallable())
        return;
    start(WorkerInstalling);
    checkFiles();
}

void RpmListModel::installNewer(int row)
{
    if (!isWorkerPrepare() || newer(row).nevra.isEmpty())
        return;
    start(WorkerInstalling);
    m_repositoryRow = row;
    m_step = Resolving;
    const bool installed = m_rows.at(row).package.installed.found && !m_rows.at(row).package.installOnly;
    m_backend.prepare({{installed ? Dnf5Backend::Upgrade : Dnf5Backend::Install, newer(row).nevra}});
}

/**
   What gets installed has to be what the user saw: the file may have changed
   since then. It runs after the checks of the page size, in the same thread.
 */
void RpmListModel::checkFiles()
{
    Q_EMIT outputAvailable(tr("Checking the packages"));
    if (!m_copies)
        m_copies = std::make_unique<QTemporaryDir>("/var/tmp/dde-rpm-installer-XXXXXX");

    QList<Rpm::Package> packages;
    for (const Row &row : std::as_const(m_rows)) {
        if (row.refusal.isEmpty())
            packages << row.package;
    }
    QtConcurrent::run(&m_reader, [packages, copies = m_copies->path()] {
        CheckedFiles result;
        for (const Rpm::Package &package : packages) {
            QString path = package.path;
            if (!isUsableByDaemon(path)) {
                path = copies + '/' + QString::fromLatin1(package.digest.toHex()) + ".rpm";
                if (!QFile::exists(path) && !QFile::copy(package.path, path) && QFile::exists(package.path)) {
                    result.error = tr("Cannot copy %1 to a place the package service can read").arg(package.path);
                    return result;
                }
            }
            if (digestOf(path) != package.digest)
                result.changed << package.name;
            result.paths << path;
        }
        return result;
    }).then(this, [this, generation = m_generation](const CheckedFiles &files) {
        if (generation == m_generation)
            onFilesChecked(files);
    });
}

void RpmListModel::onFilesChecked(const CheckedFiles &files)
{
    if (!files.error.isEmpty()) {
        finish(false, files.error);
        return;
    }
    if (!files.changed.isEmpty()) {
        giveUp();
        for (const QString &name : files.changed) {
            Q_EMIT packageChanged(name);
            for (int row = int(m_rows.size()) - 1; row >= 0; --row) {
                if (m_rows.at(row).package.name == name)
                    removePackage(row);
            }
        }
        return;
    }
    m_paths = files.paths;

    for (int row = 0; row < m_rows.size(); ++row) {
        const QList<Rpm::Notice> all = notices(row);
        if (std::any_of(all.cbegin(), all.cend(), [](const Rpm::Notice &notice) { return notice.needsConfirmation; })) {
            m_step = ConfirmingNotices;
            Q_EMIT noticesNeedConfirmation();
            return;
        }
    }
    prepareInstallation();
}

void RpmListModel::prepareInstallation()
{
    static const QHash<Rpm::Package::InstallState, Dnf5Backend::Action> kActions{
        {Rpm::Package::NotInstalled, Dnf5Backend::Install},
        {Rpm::Package::SameVersion, Dnf5Backend::Reinstall},
        {Rpm::Package::EarlierInstalled, Dnf5Backend::Upgrade},
        {Rpm::Package::LaterInstalled, Dnf5Backend::Downgrade}};

    m_step = Resolving;
    QList<Dnf5Backend::Request> requests;
    for (const Row &row : std::as_const(m_rows)) {
        if (row.refusal.isEmpty())
            requests << Dnf5Backend::Request{kActions.value(row.package.installState), m_paths.value(requests.size())};
    }
    Q_EMIT outputAvailable(tr("Waiting for the authorization"));
    m_backend.prepare(requests);
}

void RpmListModel::prepareRemoval(int row)
{
    if (!isWorkerPrepare() || !m_rows.at(row).package.installed.found)
        return;
    start(WorkerRemoving);
    m_step = Resolving;
    m_backend.prepare({{Dnf5Backend::Remove, m_rows.at(row).package.installed.nevra}});
}

QList<Dnf5Backend::Item> RpmListModel::extraItems(const Dnf5Backend::Plan &plan) const
{
    QSet<QString> own;
    for (const Row &row : m_rows) {
        if (row.refusal.isEmpty())
            own << row.package.name;
    }
    QList<Dnf5Backend::Item> extra;
    // The old version of a package that is updated is not worth a mention.
    QSet<QString> updated;
    for (const auto &item : plan.items) {
        if (Dnf5Backend::Item::Removes != item.change && Dnf5Backend::Item::Replaces != item.change)
            updated << item.name;
    }
    for (const auto &item : plan.items) {
        if (own.contains(item.name) || (Dnf5Backend::Item::Replaces == item.change && updated.contains(item.name)))
            continue;
        extra << item;
    }
    return extra;
}

void RpmListModel::onPlanReady(const Dnf5Backend::Plan &plan)
{
    m_plan = plan;
    m_step = ConfirmingPlan;
    if (WorkerRemoving == m_status)
        Q_EMIT removalNeedsConfirmation(plan);
    else if (!extraItems(plan).isEmpty())
        Q_EMIT planNeedsConfirmation(plan);
    else
        proceed();
}

void RpmListModel::proceed()
{
    if (ConfirmingNotices == m_step) {
        prepareInstallation();
    } else if (ConfirmingPlan == m_step) {
        m_step = Working;
        m_backend.run();
    }
}

void RpmListModel::cancel()
{
    if (WorkerInstalling != m_status && WorkerRemoving != m_status)
        return;
    if (m_backend.isBusy())
        m_backend.cancel();  // answers with failed(Cancelled)
    else
        giveUp();
}

void RpmListModel::giveUp()
{
    ++m_generation;
    m_status = WorkerPrepare;
    for (int row = 0; row < m_rows.size(); ++row)
        setStatus(row, Pkg::Prepare);
    Q_EMIT workerCancelled();
}

void RpmListModel::onFinished(const QString &warning)
{
    QStringList changed;
    for (const auto &item : std::as_const(m_plan.items)) {
        if (Dnf5Backend::Item::Removes != item.change && Dnf5Backend::Item::Replaces != item.change)
            changed << item.name;
    }
    m_needsRestart = Rpm::Notices::needRestart(changed);
    finish(true, warning);
}

void RpmListModel::onFailed(Dnf5Backend::Error error, const QString &message)
{
    if (Dnf5Backend::NotAuthorized == error || Dnf5Backend::Cancelled == error) {
        giveUp();
        return;
    }
    if (Dnf5Backend::ProtectedPackage == error) {
        finish(false, tr("The system does not work without a package that this would remove.") + '\n' + message);
        return;
    }
    if (Dnf5Backend::TransactionFailed != error || WorkerInstalling != m_status || m_repositoryRow >= 0) {
        finish(false, message);
        return;
    }

    // The daemon only says that it failed. The usual reason is a file that
    // belongs to two packages, which can be found out here.
    QtConcurrent::run(&m_reader, [paths = m_paths] {
        QStringList conflicts;
        for (const QString &path : paths)
            conflicts += Rpm::fileConflicts(path);
        return conflicts;
    }).then(this, [this, message](const QStringList &conflicts) {
        finish(false,
               conflicts.isEmpty() ? message
                                   : tr("It has files that already belong to other packages: %1").arg(conflicts.join(", ")));
    });
}

void RpmListModel::finish(bool succeeded, const QString &message)
{
    m_succeeded = succeeded;
    m_warning = message;
    if (!message.isEmpty())
        Q_EMIT outputAvailable(message);
    for (int row = 0; row < m_rows.size(); ++row) {
        // One package that fails while it is installed does not stop the others.
        if (!m_rows.at(row).refusal.isEmpty() || (!succeeded && Pkg::Success == m_rows.at(row).status))
            continue;
        setStatus(row, succeeded ? Pkg::Success : Pkg::Failed, succeeded ? QString() : message);
    }
    m_copies.reset();
    m_status = WorkerFinished;
    Q_EMIT workerFinished();
}

void RpmListModel::setStatus(int row, Pkg::PackageOperationStatus status, const QString &reason)
{
    m_rows[row].status = status;
    m_rows[row].failReason = reason;
    Q_EMIT dataChanged(index(row), index(row));
}

int RpmListModel::rowOf(const QString &fullNevra) const
{
    for (int row = 0; row < m_rows.size(); ++row) {
        const Rpm::Package &package = m_rows.at(row).package;
        if (package.fullNevra == fullNevra || (WorkerRemoving == m_status && package.installed.nevra == fullNevra))
            return row;
    }
    return -1;
}
