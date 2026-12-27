// SPDX-FileCopyrightText: 2022 - 2026 UnionTech Software Technology Co., Ltd.
// SPDX-FileCopyrightText: 2026 The dde-rpm-installer contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "environments.h"
#include "singleInstallerApplication.h"

#include <DLog>

#include <QIcon>

DCORE_USE_NAMESPACE

int main(int argc, char *argv[])
{
    SingleInstallerApplication app(argc, argv);

    app.setOrganizationName("deepin");
    app.setApplicationName("dde-rpm-installer");
    app.setApplicationVersion(VERSION);
    app.setProductIcon(QIcon::fromTheme("dde-rpm-installer"));
    app.setApplicationHomePage("https://github.com/jhenrique09/dde-rpm-installer");
    app.loadTranslator();
    app.setProductName(QApplication::translate("main", "Package Installer"));
    app.setApplicationDisplayName(QApplication::translate("main", "Package Installer"));
    app.setApplicationDescription(QApplication::translate(
        "main", "Package Installer helps users install and remove local packages, and supports bulk installation."));

    DLogManager::setLogFormat("%{time}{yy-MM-ddTHH:mm:ss.zzz} [%{type:-7}] [%{category}] <%{function}:%{line}> %{message}");
    DLogManager::registerConsoleAppender();
    DLogManager::registerFileAppender();

    return app.start() ? app.exec() : 0;
}
