// SPDX-FileCopyrightText: 2022 - 2026 UnionTech Software Technology Co., Ltd.
// SPDX-FileCopyrightText: 2026 The dde-rpm-installer contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "singleInstallerApplication.h"

#include "utils/ddlog.h"
#include "view/pages/rpminstaller.h"

#include <DWidgetUtil>

#include <QCommandLineParser>
#include <QDBusConnection>
#include <QDBusError>
#include <QDBusMessage>
#include <QFileInfo>
#include <QUrl>

static const QString kService = QStringLiteral("io.github.jhenrique09.RpmInstaller");
static const QString kPath = QStringLiteral("/io/github/jhenrique09/RpmInstaller");

SingleInstallerApplication::SingleInstallerApplication(int &argc, char **argv)
    : DApplication(argc, argv)
{
}

SingleInstallerApplication::~SingleInstallerApplication() = default;

bool SingleInstallerApplication::start()
{
    QCommandLineParser parser;
    parser.setApplicationDescription("Installs and removes RPM packages from files.");
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addPositionalArgument("file", "RPM packages to open.", "[file...]");
    parser.process(*this);

    QStringList files;
    for (const QString &argument : parser.positionalArguments()) {
        const QUrl url(argument);
        files << (url.isLocalFile() ? url.toLocalFile() : QFileInfo(argument).absoluteFilePath());
    }

    QDBusConnection bus = QDBusConnection::sessionBus();
    if (bus.isConnected()) {
        bus.registerObject(kPath, this, QDBusConnection::ExportScriptableSlots);
        if (!bus.registerService(kService)) {
            QDBusMessage message = QDBusMessage::createMethodCall(kService, kPath, kService, "OpenPackages");
            message << files;
            const QDBusMessage reply = bus.call(message);
            if (QDBusMessage::ErrorMessage != reply.type())
                return false;
            qCWarning(appLog) << "The other instance does not answer:" << reply.errorMessage();
        }
    }

    m_window.reset(new RpmInstaller);
    Dtk::Widget::moveToCenter(m_window.get());
    m_window->show();
    if (!files.isEmpty())
        m_window->openPackages(files);
    return true;
}

void SingleInstallerApplication::OpenPackages(const QStringList &paths)
{
    if (m_window)
        m_window->openPackages(paths);
}
