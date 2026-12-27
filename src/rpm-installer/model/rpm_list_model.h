// SPDX-FileCopyrightText: 2026 The dde-rpm-installer contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef RPM_LIST_MODEL_H
#define RPM_LIST_MODEL_H

#include <QAbstractListModel>
#include <QTemporaryDir>
#include <QThreadPool>

#include <memory>

#include "backend/dnf5_backend.h"
#include "rpm/package_notices.h"
#include "rpm/rpm_package.h"
#include "utils/package_defines.h"

/**
   @class RpmListModel
   @brief The packages the user opened, and what is being done with them.

   install() and prepareRemoval() lock the list and end in workerFinished() or,
   when the user gives up, in workerCancelled(). On the way they stop at
   noticesNeedConfirmation(), planNeedsConfirmation() and removalNeedsConfirmation()
   until proceed() or cancel() is called.
 */
class RpmListModel : public QAbstractListModel
{
    Q_OBJECT
public:
    enum Role {
        NameRole = Qt::DisplayRole,
        VersionRole = Qt::UserRole + 1,
        SummaryRole,
        InstallStateRole,  // sa Rpm::Package::InstallState
        InstalledVersionRole,
        OperateStatusRole,  // sa Pkg::PackageOperationStatus
        ErrorRole,          // why it cannot be installed, or why it failed
        WarningRole,        // the first notice about it that needs a confirmation
    };

    enum WorkerStatus {
        WorkerPrepare,  // ready
        WorkerInstalling,
        WorkerRemoving,
        WorkerFinished,
    };

    explicit RpmListModel(QObject *parent = nullptr);
    ~RpmListModel() override;

    [[nodiscard]] int rowCount(const QModelIndex &parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex &index, int role) const override;

    [[nodiscard]] WorkerStatus workerStatus() const { return m_status; }
    [[nodiscard]] bool isWorkerPrepare() const { return WorkerPrepare == m_status; }

    [[nodiscard]] const Rpm::Package &package(int row) const { return m_rows.at(row).package; }
    [[nodiscard]] QList<Rpm::Notice> notices(int row) const;
    [[nodiscard]] QString refusal(int row) const { return m_rows.at(row).refusal; }
    [[nodiscard]] bool hasInstallable() const;
    // The version of the repositories, when it is the better choice.
    [[nodiscard]] Dnf5Backend::Available newer(int row) const { return m_rows.at(row).newer; }

    // After workerFinished(): what went wrong, or what the user should do.
    [[nodiscard]] bool succeeded() const { return m_succeeded; }
    [[nodiscard]] QString warning() const { return m_warning; }
    [[nodiscard]] bool needsRestart() const { return m_needsRestart; }

    void appendPackages(const QStringList &paths);
    void removePackage(int row);
    void reset();

    void install();
    void installNewer(int row);  // the package of newer()
    void prepareRemoval(int row);
    void proceed();
    void cancel();
    void confirmKey(const QString &keyId, bool accepted) { m_backend.confirmKey(keyId, accepted); }

    // The packages a transaction changes besides the ones in the list.
    [[nodiscard]] QList<Dnf5Backend::Item> extraItems(const Dnf5Backend::Plan &plan) const;

Q_SIGNALS:
    void appendStarted();
    void appendProgress(int current, int total);
    void appendFinished();
    void appendFailed(Pkg::AppendFailReason reason, const QString &name);
    void packageCountChanged(int count);

    void workerStarted();
    void workerFinished();
    void workerCancelled();
    void cancelableChanged(bool cancelable);
    void progressChanged(int percent);
    void outputAvailable(const QString &line);
    void currentRowChanged(int row);

    // A file is gone or is not the one the user saw any more.
    void packageChanged(const QString &name);

    void noticesNeedConfirmation();
    void planNeedsConfirmation(const Dnf5Backend::Plan &plan);
    void removalNeedsConfirmation(const Dnf5Backend::Plan &plan);
    void
    keyConfirmationRequested(const QString &keyId, const QStringList &userIds, const QString &fingerprint, const QString &url);

private:
    struct Row
    {
        Rpm::Package package;
        QString refusal;
        QStringList misaligned;  // sa Rpm::filesBelowPageSize
        Dnf5Backend::Available newer;
        Pkg::PackageOperationStatus status{Pkg::Prepare};
        QString failReason;
    };

    enum Step { Checking, ConfirmingNotices, Resolving, ConfirmingPlan, Working };

    struct CheckedFiles
    {
        QStringList changed;  // names of the packages whose file is not the same any more
        QStringList paths;    // the files to give to the daemon
        QString error;
    };

    void onPackagesRead(const QList<Rpm::Package> &packages);
    void onNewestAvailable(const QString &name, const QString &arch, const Dnf5Backend::Available &available);
    void checkPageSize(int row);
    void checkFiles();
    void onFilesChecked(const CheckedFiles &files);
    void prepareInstallation();
    void onPlanReady(const Dnf5Backend::Plan &plan);
    void onFinished(const QString &warning);
    void onFailed(Dnf5Backend::Error error, const QString &message);
    void start(WorkerStatus status);
    void giveUp();
    void finish(bool succeeded, const QString &message);
    void setStatus(int row, Pkg::PackageOperationStatus status, const QString &reason = {});
    [[nodiscard]] int rowOf(const QString &fullNevra) const;

    QList<Row> m_rows;
    WorkerStatus m_status{WorkerPrepare};
    Step m_step{Checking};
    int m_repositoryRow{-1};  // installNewer() was used on this row
    quint64 m_generation{0};  // tells answers to an abandoned operation apart

    Dnf5Backend m_backend;
    Dnf5Backend::Plan m_plan;
    bool m_succeeded{false};
    bool m_needsRestart{false};
    QString m_warning;

    // librpm is not thread safe, everything that uses it runs in this one thread
    QThreadPool m_reader;
    bool m_reading{false};
    QStringList m_queue;  // files opened while others were being read
    std::unique_ptr<QTemporaryDir> m_copies;  // of files the daemon cannot read
    QStringList m_paths;
};

#endif  // RPM_LIST_MODEL_H
