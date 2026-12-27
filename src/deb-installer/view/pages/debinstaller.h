// SPDX-FileCopyrightText: 2022 - 2026 UnionTech Software Technology Co., Ltd.
// SPDX-FileCopyrightText: 2026 The dde-rpm-installer contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef DEBINSTALLER_H
#define DEBINSTALLER_H

#include <DMainWindow>

#include <QPointer>

#include "backend/dnf5_backend.h"
#include "utils/package_defines.h"

DWIDGET_USE_NAMESPACE

class BackendProcessPage;
class ConfirmDialog;
class FileChooseWidget;
class RpmListModel;
class QStackedLayout;

// The main window. It switches between the pages, takes files that are dropped
// on it and asks the questions of the model.
class DebInstaller : public DMainWindow
{
    Q_OBJECT
public:
    explicit DebInstaller(QWidget *parent = nullptr);

    void openPackages(const QStringList &paths);

protected:
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;
    void closeEvent(QCloseEvent *event) override;

private:
    void initUI();
    void initConnections();

    void showPage(QWidget *page);  // takes the place of the current one
    void showPackages(int count);
    void backToStart();
    void setCloseEnabled(bool enabled);
    void showMessage(const QString &message, const QString &icon);
    ConfirmDialog *ask(const QString &title, const QString &text, const QString &acceptText, bool warning);

    void onAppendFailed(Pkg::AppendFailReason reason, const QString &name);
    void onNoticesNeedConfirmation();
    void onPlanNeedsConfirmation(const Dnf5Backend::Plan &plan);
    void onRemovalNeedsConfirmation(const Dnf5Backend::Plan &plan);
    void
    onKeyConfirmationRequested(const QString &keyId, const QStringList &userIds, const QString &fingerprint, const QString &url);

    RpmListModel *m_model;
    QStackedLayout *m_layout;
    FileChooseWidget *m_fileChooseWidget;
    BackendProcessPage *m_loadingPage;
    QPointer<QWidget> m_packagesPage;  // for one or for several packages
    QPointer<QWidget> m_uninstallPage;
    QPointer<ConfirmDialog> m_dialog;
};

#endif  // DEBINSTALLER_H
