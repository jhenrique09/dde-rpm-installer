// SPDX-FileCopyrightText: 2026 The dde-rpm-installer contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef DNF5_BACKEND_H
#define DNF5_BACKEND_H

#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QHash>
#include <QList>
#include <QObject>
#include <QStringList>
#include <QTimer>

#include <functional>

class QDBusPendingCallWatcher;

/**
   @class Dnf5Backend
   @brief Installs and removes packages through dnf5daemon-server.

   Everything that knows the D-Bus interface org.rpm.dnf.v0 is in this class:
   the interface is not stable yet. No program of ours runs as root, the daemon
   asks polkit for the authorization.

   A transaction takes two steps: prepare() resolves the dependencies and ends
   in planReady(), then run() applies that plan. Every method returns at once.
   Each transaction uses its own daemon session, so it sees the system as it is
   at that moment.
 */
class Dnf5Backend : public QObject
{
    Q_OBJECT
public:
    enum Action { Install, Upgrade, Downgrade, Reinstall, Remove };

    struct Request
    {
        Action action{Install};
        QString spec;  // path of an .rpm file, or name-epoch:version-release.arch
    };

    struct Item
    {
        enum Change { Installs, Upgrades, Downgrades, Reinstalls, Removes, Replaces };
        Change change{Installs};
        bool local{false};   // comes from a file
        bool unused{false};  // removed because nothing needs it any more
        QString name;
        QString version;
        QString arch;
        QString fullNevra;  // name-epoch:version-release.arch, always with the epoch
        QString repository;
        qint64 downloadSize{0};
    };

    struct Plan
    {
        QList<Item> items;
        bool erasing{false};  // only possible because it removes other packages
        bool offline{false};  // resolved without the repositories

        [[nodiscard]] qint64 downloadSize() const;
    };

    // A package of the repositories; `version` is empty when there is none.
    struct Available
    {
        QString version;
        QString nevra;
        QString repository;
    };

    enum Error {
        NotAuthorized,       // the password dialog was closed, or the user may not do this
        Cancelled,           // by cancel()
        ServiceUnavailable,  // dnf5daemon-server is not installed or stopped
        Unresolvable,        // missing dependency or conflict
        ProtectedPackage,    // it would remove a package the system cannot do without
        TransactionFailed,
    };

    explicit Dnf5Backend(QObject *parent = nullptr);
    ~Dnf5Backend() override;

    [[nodiscard]] bool isBusy() const { return Idle != m_state; }

    void prepare(const QList<Request> &requests);
    void run();
    // Gives up a transaction and ends in failed(Cancelled). Has no effect once
    // RPM started to change the system, see cancelableChanged().
    void cancel();

    // Answer to keyConfirmationRequested().
    void confirmKey(const QString &keyId, bool accepted);

    // Newest version of a package in the enabled repositories, answered by
    // newestAvailable(). Needs no authorization.
    void findNewest(const QString &name, const QString &arch);

Q_SIGNALS:
    void planReady(const Dnf5Backend::Plan &plan);
    // `warning` is not empty when the packages were changed but a script of
    // one of them failed.
    void finished(const QString &warning);
    void failed(Dnf5Backend::Error error, const QString &message);

    void cancelableChanged(bool cancelable);
    void progressChanged(int percent);
    void output(const QString &line);
    void packageStarted(const QString &fullNevra);
    void packageFinished(const QString &fullNevra);

    // A repository is signed with a key the system does not have yet.
    void
    keyConfirmationRequested(const QString &keyId, const QStringList &userIds, const QString &fingerprint, const QString &url);

    void newestAvailable(const QString &name, const QString &arch, const Dnf5Backend::Available &available);

private Q_SLOTS:
    void onDownloadAdded(const QDBusMessage &message);
    void onDownloadProgress(const QDBusMessage &message);
    void onDownloadEnded(const QDBusMessage &message);
    void onKeyImportRequest(const QDBusMessage &message);
    void onBeforeBegin(const QDBusMessage &message);
    void onElementProgress(const QDBusMessage &message);
    void onActionStart(const QDBusMessage &message);
    void onActionProgress(const QDBusMessage &message);
    void onActionStop(const QDBusMessage &message);
    void onScriptStart(const QDBusMessage &message);
    void onScriptStop(const QDBusMessage &message);
    void onUnpackError(const QDBusMessage &message);

private:
    enum State { Idle, Preparing, Prepared, WaitingForLock, Downloading, Running };

    using Reply = std::function<void(const QDBusMessage &)>;

    // `reply` only runs if the transaction it belongs to is still the current one
    void call(const QString &path, const QString &interface, const QString &method, const QVariantList &arguments, const Reply &reply);
    void openSession(bool withRepositories);
    void queueNext(int index);
    void resolve(bool allowErasing);
    void explainProblems();
    void download();
    void startTransaction();
    void waitForLock();
    void connectSignals(bool connectThem);
    void setCancelable(bool cancelable);
    void closeSession();
    void fail(Error error, const QString &message);
    void failWith(const QDBusMessage &message);
    void updateProgress();

    State m_state{Idle};
    quint64 m_generation{0};  // tells answers to an abandoned transaction apart
    int m_pendingCalls{0};    // of the current transaction
    QString m_session;
    QList<Request> m_requests;
    Plan m_plan;
    bool m_withRepositories{true};
    bool m_cancelable{false};
    bool m_rpmStarted{false};
    QTimer m_lockTimer;

    struct Download
    {
        QString description;
        qint64 total{0};
        qint64 done{0};
    };
    QHash<QString, Download> m_downloads;
    double m_elementsDone{0};
    double m_elementsTotal{0};
    double m_currentElement{0};
    int m_percent{0};
    qsizetype m_packagesDone{0};
    QString m_failedScript;
};

Q_DECLARE_METATYPE(Dnf5Backend::Plan)

#endif  // DNF5_BACKEND_H
