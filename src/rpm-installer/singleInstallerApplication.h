// SPDX-FileCopyrightText: 2022 - 2026 UnionTech Software Technology Co., Ltd.
// SPDX-FileCopyrightText: 2026 The dde-rpm-installer contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SINGLEINSTALLERAPPLICATION_H
#define SINGLEINSTALLERAPPLICATION_H

#include <DApplication>

DWIDGET_USE_NAMESPACE

class RpmInstaller;

// The application. Only one runs in each session: the next ones hand their
// files over to it on D-Bus and quit.
class SingleInstallerApplication : public DApplication
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "io.github.jhenrique09.RpmInstaller")
public:
    explicit SingleInstallerApplication(int &argc, char **argv);
    ~SingleInstallerApplication() override;

    // @return false if another one is running already, and has the files now
    bool start();

public Q_SLOTS:
    Q_SCRIPTABLE void OpenPackages(const QStringList &paths);

private:
    QScopedPointer<RpmInstaller> m_window;
};

#endif  // SINGLEINSTALLERAPPLICATION_H
