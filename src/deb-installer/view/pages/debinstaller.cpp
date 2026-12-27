// SPDX-FileCopyrightText: 2022 - 2026 UnionTech Software Technology Co., Ltd.
// SPDX-FileCopyrightText: 2026 The dde-rpm-installer contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "debinstaller.h"

#include "model/rpm_list_model.h"
#include "utils/utils.h"
#include "view/pages/backendprocesspage.h"
#include "view/pages/multipleinstallpage.h"
#include "view/pages/singleinstallpage.h"
#include "view/pages/uninstallconfirmpage.h"
#include "view/widgets/confirm_dialog.h"
#include "view/widgets/filechoosewidget.h"

#include <DFloatingMessage>
#include <DMessageManager>
#include <DTitlebar>

#include <QCloseEvent>
#include <QDir>
#include <QDragEnterEvent>
#include <QFileInfo>
#include <QLocale>
#include <QMimeData>
#include <QStackedLayout>
#include <QUrl>

DebInstaller::DebInstaller(QWidget *parent)
    : DMainWindow(parent)
    , m_model(new RpmListModel(this))
    , m_layout(new QStackedLayout)
    , m_fileChooseWidget(new FileChooseWidget(this))
    , m_loadingPage(new BackendProcessPage(this))
{
    initUI();
    initConnections();
}

void DebInstaller::initUI()
{
    setObjectName("DebInstaller");
    setAccessibleName("DebInstaller");
    setTitlebarShadowEnabled(false);
    setWindowFlag(Qt::WindowMaximizeButtonHint, false);

    m_fileChooseWidget->setObjectName("FileChooseWidget");
    m_fileChooseWidget->setAccessibleName("FileChooseWidget");

    m_layout->setContentsMargins(0, 0, 0, 0);
    m_layout->addWidget(m_fileChooseWidget);
    m_layout->addWidget(m_loadingPage);
    auto *central = new QWidget(this);
    central->setLayout(m_layout);
    setCentralWidget(central);

    titlebar()->setIcon(QIcon::fromTheme("dde-rpm-installer"));
    titlebar()->setTitle("");
    titlebar()->setAutoFillBackground(true);
    titlebar()->setDisableFlags(Qt::CustomizeWindowHint);

    setAcceptDrops(true);
    setFixedSize(480, 380);
    setWindowTitle(tr("Package Installer"));
    setWindowIcon(QIcon::fromTheme("dde-rpm-installer"));
}

void DebInstaller::initConnections()
{
    connect(m_fileChooseWidget, &FileChooseWidget::packagesSelected, this, &DebInstaller::openPackages);

    connect(m_model, &RpmListModel::appendProgress, this, [this](int current, int total) {
        m_loadingPage->setPkgProcessRate(current, total);
        // a few packages take less time than the flash of another page
        if (total > 5)
            m_layout->setCurrentWidget(m_loadingPage);
    });
    connect(m_model, &RpmListModel::appendFinished, this, [this] {
        if (m_layout->currentWidget() == m_loadingPage)
            m_layout->setCurrentWidget(m_packagesPage ? m_packagesPage.data() : m_fileChooseWidget);
    });
    connect(m_model, &RpmListModel::appendFailed, this, &DebInstaller::onAppendFailed);
    connect(m_model, &RpmListModel::packageCountChanged, this, &DebInstaller::showPackages);
    connect(m_model, &RpmListModel::packageChanged, this, [this](const QString &name) {
        showMessage(tr("The file of %1 was changed or removed, please select it again").arg(name), "di_warning");
    });

    // The window can only be closed while that means giving up cleanly.
    connect(m_model, &RpmListModel::cancelableChanged, this, &DebInstaller::setCloseEnabled);
    connect(m_model, &RpmListModel::workerFinished, this, [this] { setCloseEnabled(true); });
    connect(m_model, &RpmListModel::workerCancelled, this, [this] {
        setCloseEnabled(true);
        if (m_dialog)
            m_dialog->close();
        if (m_uninstallPage)
            showPage(m_packagesPage);
    });

    connect(m_model, &RpmListModel::noticesNeedConfirmation, this, &DebInstaller::onNoticesNeedConfirmation);
    connect(m_model, &RpmListModel::planNeedsConfirmation, this, &DebInstaller::onPlanNeedsConfirmation);
    connect(m_model, &RpmListModel::removalNeedsConfirmation, this, &DebInstaller::onRemovalNeedsConfirmation);
    connect(m_model, &RpmListModel::keyConfirmationRequested, this, &DebInstaller::onKeyConfirmationRequested);
}

void DebInstaller::openPackages(const QStringList &paths)
{
    showNormal();
    raise();
    activateWindow();
    if (paths.isEmpty())
        return;
    // After a transaction the next package starts a new list.
    if (RpmListModel::WorkerFinished == m_model->workerStatus())
        backToStart();
    if (!m_model->isWorkerPrepare()) {
        showMessage(tr("Installing other packages... Please open it later."), "di_warning");
        return;
    }
    m_model->appendPackages(paths);
}

// Pages

void DebInstaller::showPage(QWidget *page)
{
    if (m_layout->indexOf(page) < 0)
        m_layout->addWidget(page);
    m_layout->setCurrentWidget(page);
    if (m_uninstallPage && m_uninstallPage != page) {
        m_layout->removeWidget(m_uninstallPage);
        m_uninstallPage->deleteLater();
        m_uninstallPage = nullptr;
    }
}

void DebInstaller::showPackages(int count)
{
    const bool several = count > 1;
    const bool reuse = several && qobject_cast<MultipleInstallPage *>(m_packagesPage);
    if (reuse)
        return;

    QWidget *old = m_packagesPage;
    m_packagesPage = nullptr;
    if (several) {
        auto *page = new MultipleInstallPage(m_model, this);
        connect(page, &MultipleInstallPage::signalBackToFileChooseWidget, this, &DebInstaller::backToStart);
        m_packagesPage = page;
    } else if (1 == count) {
        auto *page = new SingleInstallPage(m_model, this);
        connect(page, &SingleInstallPage::signalBacktoFileChooseWidget, this, &DebInstaller::backToStart);
        m_packagesPage = page;
    }
    titlebar()->setTitle(several ? tr("Bulk Install") : QString());
    showPage(m_packagesPage ? m_packagesPage.data() : m_fileChooseWidget);
    if (old) {
        m_layout->removeWidget(old);
        // it must not react to the changes of the model until it is gone
        m_model->disconnect(old);
        old->deleteLater();
    }
}

void DebInstaller::backToStart()
{
    showPackages(0);
    m_model->reset();
    setCloseEnabled(true);
}

void DebInstaller::setCloseEnabled(bool enabled)
{
    titlebar()->setDisableFlags(enabled ? Qt::WindowFlags(Qt::CustomizeWindowHint) : Qt::WindowCloseButtonHint);
    titlebar()->setQuitMenuDisabled(!enabled);
}

void DebInstaller::closeEvent(QCloseEvent *event)
{
    if (titlebar()->quitMenuIsDisabled()) {
        event->ignore();
        return;
    }
    m_model->cancel();
    DMainWindow::closeEvent(event);
}

// Files dropped on the window

static QStringList rpmFiles(const QMimeData *mime)
{
    QStringList files;
    for (const QUrl &url : mime->urls()) {
        const QString path = url.toLocalFile();
        if (path.isEmpty())
            continue;
        if (QFileInfo(path).isDir()) {
            for (const QFileInfo &info : QDir(path).entryInfoList({"*.rpm"}, QDir::Files))
                files << info.absoluteFilePath();
        } else if (Utils::isRpmFile(path)) {
            files << path;
        }
    }
    return files;
}

void DebInstaller::dragEnterEvent(QDragEnterEvent *event)
{
    const auto status = m_model->workerStatus();
    const bool ready = RpmListModel::WorkerPrepare == status || RpmListModel::WorkerFinished == status;
    if (ready && !m_uninstallPage && !rpmFiles(event->mimeData()).isEmpty())
        event->acceptProposedAction();
}

void DebInstaller::dropEvent(QDropEvent *event)
{
    event->acceptProposedAction();
    openPackages(rpmFiles(event->mimeData()));
}

// Messages and questions

void DebInstaller::showMessage(const QString &message, const QString &icon)
{
    auto *floating = new DFloatingMessage;
    floating->setMessage(message);
    floating->setIcon(QIcon::fromTheme(icon));
    DMessageManager::instance()->sendMessage(this, floating);
}

void DebInstaller::onAppendFailed(Pkg::AppendFailReason reason, const QString &name)
{
    switch (reason) {
        case Pkg::PackageInvalid:
            showMessage(tr("%1 is damaged or is not an RPM package").arg(name), "di_warning");
            break;
        case Pkg::PackageNotReadable:
            showMessage(tr("%1 cannot be opened. Check if it exists and if you have permission to read it").arg(name), "di_warning");
            break;
        case Pkg::PackageAlreadyExists:
            showMessage(tr("Already Added"), "di_ok");
            break;
        case Pkg::PackageOtherVersion:
            showMessage(tr("The list already has another version of %1").arg(name), "di_warning");
            break;
    }
}

ConfirmDialog *DebInstaller::ask(const QString &title, const QString &text, const QString &acceptText, bool warning)
{
    if (m_dialog)
        m_dialog->close();
    m_dialog = new ConfirmDialog(title, text, acceptText, warning, this);
    m_dialog->show();
    return m_dialog;
}

void DebInstaller::onNoticesNeedConfirmation()
{
    QStringList packages;
    QStringList paragraphs;
    for (int row = 0; row < m_model->rowCount(); ++row) {
        QStringList texts;
        bool needed = false;
        for (const Rpm::Notice &notice : m_model->notices(row)) {
            texts << notice.text;
            needed = needed || notice.needsConfirmation;
        }
        if (!needed)
            continue;
        packages << m_model->package(row).name;
        paragraphs << (m_model->rowCount() > 1 ? packages.last() + ":\n" : QString()) + texts.join("\n\n");
    }
    const QString title = 1 == packages.size() ? tr("Install %1 anyway?").arg(packages.first())
                                               : tr("Install these packages anyway?");
    connect(ask(title, paragraphs.join("\n\n"), tr("Install Anyway", "button"), true),
            &ConfirmDialog::answered,
            m_model,
            [this](bool accepted) { accepted ? m_model->proceed() : m_model->cancel(); });
}

static QString nameAndVersion(const Dnf5Backend::Item &item)
{
    return item.name + ' ' + item.version;
}

void DebInstaller::onPlanNeedsConfirmation(const Dnf5Backend::Plan &plan)
{
    using Item = Dnf5Backend::Item;
    QStringList lists[4];
    enum { Removed, Downgraded, Updated, Installed };
    for (const Item &item : m_model->extraItems(plan)) {
        switch (item.change) {
            case Item::Removes:
            case Item::Replaces:
                lists[Removed] << nameAndVersion(item);
                break;
            case Item::Downgrades:
                lists[Downgraded] << nameAndVersion(item);
                break;
            case Item::Upgrades:
            case Item::Reinstalls:
                lists[Updated] << nameAndVersion(item);
                break;
            case Item::Installs:
                lists[Installed] << nameAndVersion(item);
                break;
        }
    }
    const QString titles[4] = {
        tr("Will be removed:"), tr("Will be downgraded:"), tr("Will be updated:"), tr("Will be installed:")};

    QStringList paragraphs;
    for (int i = 0; i < 4; ++i) {
        if (!lists[i].isEmpty())
            paragraphs << titles[i] + '\n' + lists[i].join('\n');
    }
    if (plan.downloadSize() > 0)
        paragraphs << tr("Download size: %1").arg(QLocale().formattedDataSize(plan.downloadSize(), 1, QLocale::DataSizeSIFormat));

    const bool removes = !lists[Removed].isEmpty();
    connect(ask(removes ? tr("This removes other packages") : tr("Other packages are needed"),
                paragraphs.join("\n\n"),
                tr("Continue", "button"),
                removes),
            &ConfirmDialog::answered,
            m_model,
            [this](bool accepted) { accepted ? m_model->proceed() : m_model->cancel(); });
}

void DebInstaller::onRemovalNeedsConfirmation(const Dnf5Backend::Plan &plan)
{
    const QString name = m_model->package(0).name;
    QStringList others;
    bool needed = false;
    for (const Dnf5Backend::Item &item : plan.items) {
        if (item.name == name)
            continue;
        // the ones that need it come first
        if (item.unused)
            others << nameAndVersion(item);
        else
            others.prepend(nameAndVersion(item));
        needed = needed || !item.unused;
    }

    auto *page = new UninstallConfirmPage(this);
    page->setRequiredList(others, needed);
    page->setPackage(name);
    connect(page, &UninstallConfirmPage::signalUninstallAccepted, this, [this] {
        showPage(m_packagesPage);
        m_model->proceed();
    });
    connect(page, &UninstallConfirmPage::signalUninstallCanceled, m_model, &RpmListModel::cancel);
    m_uninstallPage = page;
    showPage(page);
}

void DebInstaller::onKeyConfirmationRequested(const QString &keyId,
                                              const QStringList &userIds,
                                              const QString &fingerprint,
                                              const QString &url)
{
    const QString text = tr("A repository is signed with a key that this system does not have yet. Accept it only if you trust "
                            "its owner.\n\nOwner: %1\nFingerprint: %2\nFrom: %3")
                             .arg(userIds.join(", "), fingerprint, url);
    connect(ask(tr("Import this key?"), text, tr("Import", "button"), true),
            &ConfirmDialog::answered,
            m_model,
            [this, keyId](bool accepted) { m_model->confirmKey(keyId, accepted); });
}
