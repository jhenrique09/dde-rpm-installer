// SPDX-FileCopyrightText: 2022 - 2026 UnionTech Software Technology Co., Ltd.
// SPDX-FileCopyrightText: 2026 The dde-rpm-installer contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "singleinstallpage.h"

#include "model/rpm_list_model.h"
#include "utils/utils.h"
#include "view/widgets/workerprogress.h"

#include <DPaletteHelper>

#include <QApplication>
#include <QEvent>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QVBoxLayout>

SingleInstallPage::SingleInstallPage(RpmListModel *model, QWidget *parent)
    : QWidget(parent)
    , m_model(model)
{
    initUI();
    initConnections();
    showPackage();
}

void SingleInstallPage::initUI()
{
    const QString normalFont = Utils::loadFontFamilyByType(Utils::SourceHanSansNormal);
    const QString mediumFont = Utils::loadFontFamilyByType(Utils::SourceHanSansMedium);

    // icon, name, version and origin
    m_infoFrame = new QWidget(this);
    m_icon = new DLabel(m_infoFrame);
    m_icon->setObjectName("SinglePagePackageIcon");
    m_icon->setFixedSize(64, 64);
    m_icon->setPixmap(Utils::packageIcon().pixmap(m_icon->size()));

    auto *fields = new QGridLayout;
    fields->setContentsMargins(0, 0, 0, 0);
    fields->setHorizontalSpacing(2);
    fields->setVerticalSpacing(4);
    fields->setColumnStretch(1, 1);
    auto addField = [&](const QString &title, const char *objectName) {
        auto *label = new DLabel(title, m_infoFrame);
        Utils::bindFontBySizeAndWeight(label, mediumFont, 14, QFont::DemiBold);
        auto *value = new DebInfoLabel(m_infoFrame);
        value->setObjectName(objectName);
        value->setAccessibleName(objectName);
        value->setCustomQPalette(QPalette::WindowText);
        value->setElideMode(Qt::ElideRight);
        Utils::bindFontBySizeAndWeight(value, normalFont, 14, QFont::ExtraLight);
        const int row = fields->rowCount();
        fields->addWidget(label, row, 0);
        fields->addWidget(value, row, 1);
        return value;
    };
    m_name = addField(tr("Name: "), "SinglePagePackageName");
    m_version = addField(tr("Version: "), "SinglePagePackageVersion");
    m_origin = addField(tr("Origin: "), "SinglePagePackageOrigin");

    auto *header = new QHBoxLayout;
    header->setContentsMargins(62, 0, 0, 0);
    header->setSpacing(10);
    header->addWidget(m_icon);
    header->addLayout(fields, 1);

    m_description = new DLabel(m_infoFrame);
    m_description->setObjectName("PackageDescription");
    m_description->setAccessibleName("PackageDescription");
    m_description->setTextFormat(Qt::PlainText);
    m_description->setFixedSize(320, 58);
    m_description->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    Utils::bindFontBySizeAndWeight(m_description, normalFont, 12, QFont::ExtraLight);

    auto *infoLayout = new QVBoxLayout(m_infoFrame);
    infoLayout->setContentsMargins(0, 14, 0, 4);
    infoLayout->setSpacing(12);
    infoLayout->addLayout(header);
    infoLayout->addWidget(m_description, 0, Qt::AlignHCenter);

    m_detailsButton = new InfoControlButton(
        QApplication::translate("SingleInstallPage_Install", "Show details"), tr("Collapse", "button"), this);
    m_detailsButton->setObjectName("InfoControlButton");
    m_detailsButton->setAccessibleName("InfoControlButton");
    m_detailsView = new InstallProcessInfoView(440, 186, this);
    m_detailsView->setObjectName("WorkerInformation");
    m_detailsView->setAccessibleName("WorkerInformation");
    m_detailsView->setAcceptDrops(false);
    m_detailsView->setFixedHeight(190);
    m_detailsView->setVisible(false);

    m_tips = new DebInfoLabel(this);
    m_tips->setObjectName("SinglePagePackageStatusTips");
    m_tips->setAccessibleName("SinglePagePackageStatusTips");
    m_tips->setWordWrap(true);
    m_tips->setAlignment(Qt::AlignHCenter | Qt::AlignBottom);
    m_tips->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Ignored);
    Utils::bindFontBySizeAndWeight(m_tips, normalFont, 12, QFont::Normal);

    m_newerButton = new DCommandLinkButton("", this);
    m_newerButton->setObjectName("NewerVersionButton");
    m_newerButton->setAccessibleName("NewerVersionButton");
    m_newerButton->setFocusPolicy(Qt::TabFocus);
    m_newerButton->setVisible(false);
    Utils::bindFontBySizeAndWeight(m_newerButton, normalFont, 12, QFont::Normal);

    m_progress = new WorkerProgress(this);
    m_progress->setVisible(false);

    auto *buttons = new QHBoxLayout;
    buttons->setSpacing(20);
    buttons->addStretch();
    m_cancelButton = addButton("SinglePageCancelButton", tr("Cancel", "button"), buttons);
    m_installButton = addButton("SinglePageInstallButton", tr("Install", "button"), buttons);
    m_uninstallButton = addButton("SinglePageUninstallButton", tr("Remove", "button"), buttons);
    m_reinstallButton = addButton("SinglePageReinstallButton", tr("Reinstall"), buttons);
    m_backButton = addButton("SinglePageBackButton", tr("Back", "button"), buttons);
    m_confirmButton = addButton("SinglePageConfirmButton", tr("OK", "button"), buttons);
    m_doneButton = addButton("SinglePageDoneButton", tr("Done", "button"), buttons);
    buttons->addStretch();

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(20, 0, 20, 20);
    layout->setSpacing(0);
    layout->addWidget(m_infoFrame);
    layout->addWidget(m_detailsButton);
    layout->addWidget(m_detailsView);
    layout->addWidget(m_tips, 1);
    layout->addWidget(m_newerButton, 0, Qt::AlignHCenter);
    layout->addWidget(m_progress, 0, Qt::AlignHCenter);
    layout->addSpacing(8);
    layout->addLayout(buttons);
}

DPushButton *SingleInstallPage::addButton(const char *name, const QString &text, QHBoxLayout *layout)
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

void SingleInstallPage::initConnections()
{
    connect(m_detailsButton, &InfoControlButton::expand, this, [this] {
        m_infoFrame->setVisible(false);
        m_detailsView->setVisible(true);
    });
    connect(m_detailsButton, &InfoControlButton::shrink, this, [this] {
        m_detailsView->setVisible(false);
        m_infoFrame->setVisible(true);
    });

    connect(m_installButton, &DPushButton::clicked, m_model, &RpmListModel::install);
    connect(m_reinstallButton, &DPushButton::clicked, m_model, &RpmListModel::install);
    connect(m_uninstallButton, &DPushButton::clicked, m_model, [this] { m_model->prepareRemoval(0); });
    connect(m_newerButton, &DCommandLinkButton::clicked, m_model, [this] { m_model->installNewer(0); });
    connect(m_cancelButton, &DPushButton::clicked, m_model, &RpmListModel::cancel);
    connect(m_backButton, &DPushButton::clicked, this, &SingleInstallPage::signalBacktoFileChooseWidget);
    connect(m_confirmButton, &DPushButton::clicked, qApp, &QApplication::quit);
    connect(m_doneButton, &DPushButton::clicked, qApp, &QApplication::quit);

    connect(m_model, &RpmListModel::dataChanged, this, [this] {
        if (m_model->isWorkerPrepare())
            showPackage();
    });
    connect(m_model, &RpmListModel::workerStarted, this, &SingleInstallPage::showWorking);
    connect(m_model, &RpmListModel::workerCancelled, this, [this] {
        m_detailsButton->shrinkContent();
        showPackage();
    });
    connect(m_model, &RpmListModel::workerFinished, this, &SingleInstallPage::showResult);
    connect(m_model, &RpmListModel::cancelableChanged, this, [this](bool cancelable) {
        showButtons(cancelable ? QList<DPushButton *>{m_cancelButton} : QList<DPushButton *>());
    });
    connect(m_model, &RpmListModel::progressChanged, m_progress, &WorkerProgress::setValue);
    connect(m_model, &RpmListModel::outputAvailable, this, [this](const QString &line) {
        m_detailsView->appendText(line);
        if (!m_model->isWorkerPrepare())
            showTips(line.section('\n', 0, 0), DPalette::TextLively);
    });
}

void SingleInstallPage::showPackage()
{
    if (m_model->rowCount() != 1)
        return;
    const Rpm::Package &package = m_model->package(0);
    const QString refusal = m_model->refusal(0);
    const bool trusted = Rpm::Signature::Trusted == package.signature.status;

    m_name->setTextAndTips(package.name);
    m_version->setTextAndTips(package.version);
    m_origin->setTextAndTips(Rpm::Notices::originText(package));
    if (trusted)
        m_origin->setCustomQPalette(QPalette::WindowText);
    else
        m_origin->setCustomDPalette(DPalette::TextWarning);
    showDescription();

    m_progress->setVisible(false);
    m_detailsView->clearText();
    m_detailsView->appendText(details());
    m_detailsView->setTextCursor(QTextCursor::Start);
    m_detailsButton->setVisible(true);

    // The confirmation explains the signature, the line above already says it.
    QString notice = refusal;
    for (const Rpm::Notice &one : m_model->notices(0)) {
        if (notice.isEmpty() && (Rpm::Notice::PageSize == one.kind || Rpm::Notice::ReplacesPlatform == one.kind))
            notice = one.text;
    }

    QString state;
    QString action = tr("Reinstall");
    switch (package.installState) {
        case Rpm::Package::NotInstalled:
            break;
        case Rpm::Package::SameVersion:
            state = tr("Same version installed");
            break;
        case Rpm::Package::LaterInstalled:
            state = tr("Later version installed: %1").arg(package.installed.version);
            action = tr("Downgrade");
            break;
        case Rpm::Package::EarlierInstalled:
            state = tr("Earlier version installed: %1").arg(package.installed.version);
            action = tr("Update", "button");
            break;
    }
    showTips(notice.isEmpty() ? state : notice, DPalette::TextWarning);

    const Dnf5Backend::Available newer = m_model->newer(0);
    m_newerButton->setVisible(!newer.version.isEmpty());
    if (!newer.version.isEmpty()) {
        //: %1 is a version, %2 the id of a repository
        m_newerButton->setText(tr("Install version %1 from the repository %2 instead").arg(newer.version, newer.repository));
    }

    if (!refusal.isEmpty()) {
        showButtons({m_backButton, m_confirmButton});
    } else if (package.installed.found) {
        m_reinstallButton->setText(action);
        showButtons({m_uninstallButton, m_reinstallButton});
    } else {
        showButtons({m_installButton});
    }
}

void SingleInstallPage::showWorking()
{
    m_removing = RpmListModel::WorkerRemoving == m_model->workerStatus();
    m_detailsButton->shrinkContent();
    m_detailsView->clearText();
    m_newerButton->setVisible(false);
    m_progress->setValue(0);
    m_progress->setVisible(true);
    showTips(QString(), DPalette::TextLively);
    showButtons({});
}

void SingleInstallPage::showResult()
{
    m_progress->setVisible(false);
    if (!m_model->succeeded()) {
        const QString reason = m_model->warning();
        showTips(reason.isEmpty() ? (m_removing ? tr("Uninstall Failed") : tr("Installation failed")) : reason.simplified(),
                 DPalette::TextWarning);
        showButtons({m_backButton, m_confirmButton});
        return;
    }

    if (!m_model->warning().isEmpty()) {
        showTips((m_removing ? tr("Uninstalled successfully") : tr("Installed successfully")) + ". " + m_model->warning(),
                 DPalette::TextWarning);
    } else if (m_removing) {
        showTips(tr("Uninstalled successfully"), DPalette::TextWarning);
    } else if (m_model->needsRestart()) {
        showTips(tr("Installed successfully. Restart the computer to use the new version."), DPalette::DarkLively);
    } else {
        showTips(tr("Installed successfully"), DPalette::DarkLively);
    }
    showButtons({m_backButton, m_doneButton});
}

/**
   Shows only `buttons` and gives the focus to the last one, which is the main one.
 */
void SingleInstallPage::showButtons(const QList<DPushButton *> &buttons)
{
    for (DPushButton *button : {m_installButton,
                                m_uninstallButton,
                                m_reinstallButton,
                                m_confirmButton,
                                m_backButton,
                                m_doneButton,
                                m_cancelButton})
        button->setVisible(buttons.contains(button));
    // Enter should not cancel by accident
    if (!buttons.isEmpty() && buttons.last() != m_cancelButton)
        buttons.last()->setFocus();
}

void SingleInstallPage::showTips(const QString &text, DPalette::ColorType color)
{
    m_tips->setCustomDPalette(color);
    m_tips->setTextAndTips(text);
    m_tips->setText(Utils::holdTextInRect(m_tips->font(), text, QSize(440, 2 * m_tips->fontMetrics().height())));
}

void SingleInstallPage::showDescription()
{
    if (m_model->rowCount() != 1)
        return;
    // The line breaks of RPM descriptions are at 80 columns, only an empty
    // line is a paragraph.
    QStringList paragraphs = m_model->package(0).description.split("\n\n", Qt::SkipEmptyParts);
    for (QString &paragraph : paragraphs)
        paragraph = paragraph.simplified();
    m_description->setText(Utils::holdTextInRect(m_description->font(), paragraphs.join('\n'), m_description->size()));

    DPalette palette = DPaletteHelper::instance()->palette(this);
    palette.setBrush(DPalette::WindowText, palette.color(DPalette::TextTips));
    m_description->setPalette(palette);
}

QString SingleInstallPage::details() const
{
    const Rpm::Package &package = m_model->package(0);
    QStringList lines;
    for (const Rpm::Notice &notice : m_model->notices(0))
        lines << notice.text << QString();
    if (Rpm::Signature::Trusted == package.signature.status)
        lines << tr("Signed by: %1").arg(package.signature.signer);
    if (!package.signature.keyId.isEmpty())
        lines << tr("Key: %1").arg(package.signature.keyId);
    if (!package.vendor.isEmpty())
        lines << tr("Vendor: %1").arg(package.vendor);
    lines << tr("Architecture: %1").arg(package.arch) << tr("License: %1").arg(package.license) << QString()
          << package.description;
    return lines.join('\n');
}

void SingleInstallPage::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    showDescription();
}

void SingleInstallPage::changeEvent(QEvent *event)
{
    if (m_description && (QEvent::PaletteChange == event->type() || QEvent::FontChange == event->type()))
        showDescription();
    QWidget::changeEvent(event);
}
