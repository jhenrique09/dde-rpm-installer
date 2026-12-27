// SPDX-FileCopyrightText: 2022 - 2026 UnionTech Software Technology Co., Ltd.
// SPDX-FileCopyrightText: 2026 The dde-rpm-installer contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SINGLEINSTALLPAGE_H
#define SINGLEINSTALLPAGE_H

#include "view/widgets/debinfolabel.h"
#include "view/widgets/infocontrolbutton.h"
#include "view/widgets/installprocessinfoview.h"

#include <DCommandLinkButton>
#include <DPushButton>

#include <QWidget>

class RpmListModel;
class WorkerProgress;
class QHBoxLayout;
class QVBoxLayout;

// The page for one package: what it is, and the buttons to install or remove it.
class SingleInstallPage : public QWidget
{
    Q_OBJECT
public:
    explicit SingleInstallPage(RpmListModel *model, QWidget *parent = nullptr);

Q_SIGNALS:
    void signalBacktoFileChooseWidget();

protected:
    void showEvent(QShowEvent *event) override;
    void changeEvent(QEvent *event) override;

private:
    void initUI();
    void initConnections();
    DPushButton *addButton(const char *name, const QString &text, QHBoxLayout *layout);

    // One function for each thing the page can show.
    void showPackage();
    void showWorking();
    void showResult();

    void showButtons(const QList<DPushButton *> &buttons);
    void showTips(const QString &text, DPalette::ColorType color);
    void showDescription();
    [[nodiscard]] QString details() const;

    RpmListModel *m_model;
    bool m_removing{false};

    QWidget *m_infoFrame = nullptr;  // everything above the details button
    DLabel *m_icon = nullptr;
    DebInfoLabel *m_name = nullptr;
    DebInfoLabel *m_version = nullptr;
    DebInfoLabel *m_origin = nullptr;
    DLabel *m_description = nullptr;

    // The details of the package, and later what is being done with it.
    InfoControlButton *m_detailsButton = nullptr;
    InstallProcessInfoView *m_detailsView = nullptr;

    DebInfoLabel *m_tips = nullptr;
    DCommandLinkButton *m_newerButton = nullptr;  // offers the version of the repositories
    WorkerProgress *m_progress = nullptr;

    DPushButton *m_installButton = nullptr;
    DPushButton *m_uninstallButton = nullptr;
    DPushButton *m_reinstallButton = nullptr;
    DPushButton *m_confirmButton = nullptr;
    DPushButton *m_backButton = nullptr;
    DPushButton *m_doneButton = nullptr;
    DPushButton *m_cancelButton = nullptr;
};

#endif  // SINGLEINSTALLPAGE_H
