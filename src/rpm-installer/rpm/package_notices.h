// SPDX-FileCopyrightText: 2026 The dde-rpm-installer contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef PACKAGE_NOTICES_H
#define PACKAGE_NOTICES_H

#include <QCoreApplication>
#include <QList>
#include <QStringList>

#include "rpm_package.h"

namespace Rpm {

// Something the user should know about a package before it is installed.
struct Notice
{
    enum Kind {
        Unsigned,        // nobody vouches for the file
        UnknownKey,      // signed, but by a key this system does not have
        ReplacesPlatform,  // takes the place of a build made for this computer
        PageSize,        // has programs this kernel cannot load
        AddsRepository,
    };
    Kind kind;
    bool needsConfirmation;
    QString text;
};

class Notices
{
    Q_DECLARE_TR_FUNCTIONS(PackageNotices)
public:
    // Why the package cannot be installed here at all, or an empty string.
    [[nodiscard]] static QString refusal(const Package &package);

    // `misaligned` is the answer of filesBelowPageSize().
    [[nodiscard]] static QList<Notice> of(const Package &package, const QStringList &misaligned, long pageSize);

    // "Signed by ...", for the package page.
    [[nodiscard]] static QString originText(const Package &package);

    // If the packages of a transaction are in use until the next start.
    [[nodiscard]] static bool needRestart(const QStringList &names);
};

}  // namespace Rpm

#endif  // PACKAGE_NOTICES_H
