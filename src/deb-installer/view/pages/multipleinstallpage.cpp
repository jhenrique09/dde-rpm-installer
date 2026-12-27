// SPDX-FileCopyrightText: 2022 UnionTech Software Technology Co., Ltd.
// SPDX-FileCopyrightText: 2026 The dde-rpm-installer contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "multipleinstallpage.h"

#include "model/packagelistview.h"
#include "model/packageslistdelegate.h"
#include "model/rpm_list_model.h"
#include "utils/utils.h"
#include "view/widgets/droundbgframe.h"
#include "view/widgets/workerprogress.h"

#include <QApplication>
#include <QHBoxLayout>
#include <QVBoxLayout>

MultipleInstallPage::MultipleInstallPage(RpmListModel *model, QWidget *parent)
    : QWidget(parent)
    , m_model(model)
{
    initUI();
    initConnections();
    showPackages();
}

void MultipleInstallPage::initUI()
{
    m_listFrame = new DRoundBgFrame(this, 10, 0);
    m_listFrame->setObjectName("AppListViewBgFrame");
    m_listFrame->setFixedSize(460, 191);

    m_list = new PackagesListView(this);
    m_list->setObjectName("PackagesListView");
    m_list->setAccessibleName("PackagesListView");
    m_list->setModel(m_model);
    m_list->setFocusPolicy(Qt::TabFocus);
    auto *delegate = new PackagesListDelegate(m_model, m_list);
    m_list->setItemDelegate(delegate);
    connect(delegate, &PackagesListDelegate::sigIndexAndRect, m_list, &PackagesListView::slotGetPos);
    connect(m_list, &PackagesListView::signalChangeItemHeight, delegate, &PackagesListDelegate::getItemHeight);

    auto *listLayout = new QVBoxLayout(m_listFrame);
    listLayout->setContentsMargins(0, 10, 0, 10);
    listLayout->addWidget(m_list);

    m_outputButton = new InfoControlButton(tr("Show details"), tr("Collapse", "button"), this);
    m_outputButton->setObjectName("MultipageInfoControlButton");
    m_outputButton->setAccessibleName("MultipageInfoControlButton");
    m_outputView = new InstallProcessInfoView(440, 186, this);
    m_outputView->setObjectName("InstallProcessInfoView");
    m_outputView->setAccessibleName("InstallProcessInfoView");
    m_outputView->setAcceptDrops(false);
    m_outputView->setFixedSize(440, 191);
    m_outputView->setVisible(false);

    m_tips = new DebInfoLabel(this);
    m_tips->setObjectName("MultipagePackageStatusTips");
    m_tips->setAccessibleName("MultipagePackageStatusTips");
    m_tips->setWordWrap(true);
    m_tips->setAlignment(Qt::AlignHCenter | Qt::AlignBottom);
    m_tips->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Ignored);
    Utils::bindFontBySizeAndWeight(m_tips, Utils::loadFontFamilyByType(Utils::SourceHanSansNormal), 12, QFont::Normal);

    m_progress = new WorkerProgress(this);

    auto *buttons = new QHBoxLayout;
    buttons->setSpacing(20);
    buttons->addStretch();
    m_cancelButton = addButton("MultipageCancelButton", tr("Cancel", "button"), buttons);
    m_installButton = addButton("MultipageInstallButton", tr("Install", "button"), buttons);
    m_backButton = addButton("MultipageBackButton", tr("Back", "button"), buttons);
    m_acceptButton = addButton("MultipageAcceptButton", tr("Done", "button"), buttons);
    buttons->addStretch();

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(10, 0, 10, 20);
    layout->setSpacing(0);
    layout->addWidget(m_listFrame, 0, Qt::AlignHCenter);
    layout->addWidget(m_outputView, 0, Qt::AlignHCenter);
    layout->addSpacing(5);
    layout->addWidget(m_outputButton);
    layout->addWidget(m_tips, 1);
    layout->addSpacing(4);
    layout->addWidget(m_progress, 0, Qt::AlignHCenter);
    layout->addSpacing(8);
    layout->addLayout(buttons);
}

DPushButton *MultipleInstallPage::addButton(const char *name, const QString &text, QHBoxLayout *layout)
{
    auto *button = new DPushButton(text, this);
    button->setObjectName(name);
    button->setAccessibleName(name);
    button->setMinimumWidth(120);
    button->setFocusPolicy(Qt::TabFocus);
    button->setAutoDefault(true);
    button->setVisible(false);
    Utils::bindFontBySizeAndWeight(button, Utils::loadFontFamilyByType(Utils::SourceHanSansMedium), 14, QFont::Medium);
    layout->addWidget(button);
    return button;
}

void MultipleInstallPage::initConnections()
{
    connect(m_outputButton, &InfoControlButton::expand, this, [this] {
        m_listFrame->setVisible(false);
        m_outputView->setVisible(true);
    });
    connect(m_outputButton, &InfoControlButton::shrink, this, [this] {
        m_outputView->setVisible(false);
        m_listFrame->setVisible(true);
    });

    connect(m_installButton, &DPushButton::clicked, m_model, &RpmListModel::install);
    connect(m_cancelButton, &DPushButton::clicked, m_model, &RpmListModel::cancel);
    connect(m_backButton, &DPushButton::clicked, this, &MultipleInstallPage::signalBackToFileChooseWidget);
    connect(m_acceptButton, &DPushButton::clicked, qApp, &QApplication::quit);
    connect(m_list, &PackagesListView::signalRemoveItemClicked, m_model, [this](const QModelIndex &index) {
        m_model->removePackage(index.row());
    });

    connect(m_model, &RpmListModel::rowsInserted, this, &MultipleInstallPage::showPackages);
    connect(m_model, &RpmListModel::rowsRemoved, this, &MultipleInstallPage::showPackages);
    connect(m_model, &RpmListModel::workerStarted, this, &MultipleInstallPage::showWorking);
    connect(m_model, &RpmListModel::workerCancelled, this, [this] {
        m_outputButton->shrinkContent();
        showPackages();
    });
    connect(m_model, &RpmListModel::workerFinished, this, &MultipleInstallPage::showResult);
    connect(m_model, &RpmListModel::cancelableChanged, m_cancelButton, &QWidget::setVisible);
    connect(m_model, &RpmListModel::progressChanged, m_progress, &WorkerProgress::setValue);
    connect(m_model, &RpmListModel::outputAvailable, this, [this](const QString &line) {
        m_outputView->appendText(line);
        showTips(line.section('\n', 0, 0), DPalette::TextLively);
    });
    connect(m_model, &RpmListModel::currentRowChanged, this, [this](int row) { m_list->scrollTo(m_model->index(row)); });
}

void MultipleInstallPage::showPackages()
{
    if (!m_model->isWorkerPrepare())
        return;
    m_list->setRightMenuShowStatus(true);
    m_outputButton->setVisible(false);
    m_progress->setVisible(false);
    m_cancelButton->setVisible(false);
    m_backButton->setVisible(false);
    m_acceptButton->setVisible(false);
    m_installButton->setVisible(true);
    m_installButton->setEnabled(m_model->hasInstallable());
    m_installButton->setFocus();

    int refused = 0;
    for (int row = 0; row < m_model->rowCount(); ++row)
        refused += m_model->refusal(row).isEmpty() ? 0 : 1;
    showTips(refused > 0 ? tr("%n package(s) cannot be installed and will be left out", nullptr, refused) : QString(),
             DPalette::TextWarning);
}

void MultipleInstallPage::showWorking()
{
    m_list->setRightMenuShowStatus(false);
    m_outputView->clearText();
    m_outputButton->setVisible(true);
    m_installButton->setVisible(false);
    m_progress->setValue(0);
    m_progress->setVisible(true);
    showTips(QString(), DPalette::TextLively);
}

void MultipleInstallPage::showResult()
{
    m_progress->setVisible(false);
    m_cancelButton->setVisible(false);
    m_backButton->setVisible(true);
    m_acceptButton->setVisible(true);
    m_acceptButton->setFocus();

    if (!m_model->warning().isEmpty())
        showTips(m_model->warning().simplified(), DPalette::TextWarning);
    else if (m_model->needsRestart())
        showTips(tr("Installed successfully. Restart the computer to use the new version."), DPalette::DarkLively);
    else
        showTips(tr("Installed successfully"), DPalette::DarkLively);
}

void MultipleInstallPage::showTips(const QString &text, DPalette::ColorType color)
{
    m_tips->setCustomDPalette(color);
    m_tips->setTextAndTips(text);
    m_tips->setText(Utils::holdTextInRect(m_tips->font(), text, QSize(440, 2 * m_tips->fontMetrics().height())));
}
