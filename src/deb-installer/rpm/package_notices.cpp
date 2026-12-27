// SPDX-FileCopyrightText: 2026 The dde-rpm-installer contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "package_notices.h"

#include <QFileInfo>
#include <QRegularExpression>

namespace Rpm {

QString Notices::refusal(const Package &package)
{
    if (package.source)
        return tr("This is a source package. It has the source code to build the program, not the program itself.");
    if (!package.archCompatible) {
        const QString system = systemArch();
        QString reason = tr("This package is for %1 computers, and this one is %2.").arg(package.arch, system);
        if ("aarch64" == system)
            reason += ' ' + tr("Look for a version for aarch64, also called ARM64.");
        return reason;
    }
    return {};
}

QList<Notice> Notices::of(const Package &package, const QStringList &misaligned, long pageSize)
{
    QList<Notice> notices;
    if (Signature::Unsigned == package.signature.status) {
        notices << Notice{Notice::Unsigned,
                          true,
                          tr("It is not signed: there is no way to know who made it, or if it was changed.")};
    } else if (Signature::Trusted != package.signature.status) {
        notices << Notice{Notice::UnknownKey,
                          true,
                          tr("It is signed with a key that this system does not know (%1), so its origin cannot be verified.")
                              .arg(package.signature.keyId)};
    }

    const Origin &installed = package.installed.origin;
    // Copr does not tell the project of an installed package, only the owner,
    // so two projects of the desktop count as the same origin.
    if (package.installed.found && installed.isPlatform() && installed.kind != package.origin.kind) {
        notices << Notice{Notice::ReplacesPlatform,
                          true,
                          tr("It replaces the build of %1 (%2), which was made for this system. Something may stop working.")
                              .arg(installed.name, package.installed.version)};
    }

    if (!misaligned.isEmpty()) {
        QStringList names;
        for (const QString &file : misaligned)
            names << QFileInfo(file).fileName();
        notices << Notice{Notice::PageSize,
                          true,
                          tr("It was not built for memory pages of %1 KB, which this computer uses, and may not open: %2")
                              .arg(pageSize / 1024)
                              .arg(names.join(", "))};
    }

    if (!package.repositoryFiles.isEmpty()) {
        QStringList names;
        for (const QString &file : package.repositoryFiles)
            names << QFileInfo(file).fileName();
        notices << Notice{Notice::AddsRepository,
                          false,
                          tr("It adds a software repository to the system: %1").arg(names.join(", "))};
    }
    return notices;
}

QString Notices::originText(const Package &package)
{
    switch (package.signature.status) {
        case Signature::Trusted:
            return package.origin.name;
        case Signature::Unsigned:
            return tr("Not signed");
        default:
            return tr("Unknown key");
    }
}

bool Notices::needRestart(const QStringList &names)
{
    static const QRegularExpression kInUse(
        "^(kernel(-aurora|-16k)?(-core|-modules|-modules-core)?|mesa-.*|glibc|systemd|dbus-broker|treeland|dde-wlroots|ddm)$");
    return std::any_of(names.cbegin(), names.cend(), [](const QString &name) { return kInUse.match(name).hasMatch(); });
}

}  // namespace Rpm
