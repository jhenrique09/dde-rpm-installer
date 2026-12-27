// SPDX-FileCopyrightText: 2022 UnionTech Software Technology Co., Ltd.
// SPDX-FileCopyrightText: 2026 The dde-rpm-installer contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef MULTIPLEINSTALLPAGE_H
#define MULTIPLEINSTALLPAGE_H

#include "view/widgets/debinfolabel.h"
#include "view/widgets/infocontrolbutton.h"
#include "view/widgets/installprocessinfoview.h"

#include <DPushButton>

#include <QWidget>

class DRoundBgFrame;
class PackagesListView;
class RpmListModel;
class WorkerProgress;
class QHBoxLayout;

// The page for several packages, which are installed in one transaction.
class MultipleInstallPage : public QWidget
{
    Q_OBJECT
public:
    explicit MultipleInstallPage(RpmListModel *model, QWidget *parent = nullptr);

Q_SIGNALS:
    void signalBackToFileChooseWidget();

private:
    void initUI();
    void initConnections();
    DPushButton *addButton(const char *name, const QString &text, QHBoxLayout *layout);

    void showPackages();
    void showWorking();
    void showResult();
    void showTips(const QString &text, DPalette::ColorType color);

    RpmListModel *m_model;

    DRoundBgFrame *m_listFrame = nullptr;
    PackagesListView *m_list = nullptr;
    InfoControlButton *m_outputButton = nullptr;
    InstallProcessInfoView *m_outputView = nullptr;
    DebInfoLabel *m_tips = nullptr;
    WorkerProgress *m_progress = nullptr;
    DPushButton *m_cancelButton = nullptr;
    DPushButton *m_installButton = nullptr;
    DPushButton *m_backButton = nullptr;
    DPushButton *m_acceptButton = nullptr;
};

#endif  // MULTIPLEINSTALLPAGE_H
