// SPDX-FileCopyrightText: 2026 The dde-rpm-installer contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef RPM_PACKAGE_H
#define RPM_PACKAGE_H

#include <QByteArray>
#include <QList>
#include <QMetaType>
#include <QString>
#include <QStringList>

#include "package_origin.h"

namespace Rpm {

struct Signature
{
    enum Status {
        Unsigned,    // the package has no signature
        Trusted,     // signed by a key of the RPM database, and the signature matches
        UnknownKey,  // signed by a key that is not in the RPM database
        Invalid,     // the signature does not match the content
    };
    Status status{Unsigned};
    QString keyId;   // 16 lower case hexadecimal digits
    QString signer;  // user id of the key, only when the key is known
};

// The installed package that an RPM file would replace.
struct InstalledPackage
{
    bool found{false};
    QString version;  // [epoch:]version-release
    QString arch;
    QString vendor;
    QString nevra;  // name-epoch:version-release.arch, to name it to the package manager
    Origin origin;
};

// Everything that is read from an RPM file and from the RPM database. A plain
// value, so that a worker thread can fill it in and hand it over.
struct Package
{
    enum Error {
        NoError,
        CannotOpen,  // missing, or no permission
        NotAnRpm,
        Damaged,  // header or payload do not match their digests or signature
    };
    // sorted like Pkg::PackageInstallStatus
    enum InstallState { NotInstalled, SameVersion, EarlierInstalled, LaterInstalled };

    Error error{NoError};
    QString path;

    QString name;
    QString version;  // [epoch:]version-release
    QString arch;
    QString nevra;      // name-epoch:version-release.arch
    QString fullNevra;  // the same, always with an epoch, as the daemon reports it
    QString summary;
    QString description;
    QString vendor;
    QString license;

    bool source{false};          // a .src.rpm
    bool archCompatible{true};   // this machine can run it
    bool installOnly{false};     // kernels: several versions stay installed side by side
    QStringList repositoryFiles;  // files the package puts in /etc/yum.repos.d

    Signature signature;
    Origin origin;

    InstallState installState{NotInstalled};
    InstalledPackage installed;

    QByteArray digest;  // SHA-256 of the whole file, tells if the file was replaced

    [[nodiscard]] bool isValid() const { return NoError == error; }
};

// Reads `path` and looks its name up in the RPM database. Blocks while it reads
// the whole file. librpm is not thread safe: call the functions of this header
// from one thread at a time.
[[nodiscard]] Package readPackage(const QString &path);

// Architecture of this system, as RPM names it.
[[nodiscard]] QString systemArch();

// Compares [epoch:]version-release strings: < 0, 0 or > 0.
[[nodiscard]] int compareVersions(const QString &left, const QString &right);

// Names of the programs and libraries in the package that are aligned to less
// than `pageSize`, so that this kernel cannot map them. Unpacks the whole
// payload in memory, at most `limit` names are returned.
[[nodiscard]] QStringList filesBelowPageSize(const QString &path, long pageSize, int limit = 5);

// Files of the package that belong to other installed packages with a different
// content, as "file (package)". RPM refuses the installation because of them,
// but the daemon does not tell which files they are.
[[nodiscard]] QStringList fileConflicts(const QString &path, int limit = 5);

}  // namespace Rpm

Q_DECLARE_METATYPE(Rpm::Package)

#endif  // RPM_PACKAGE_H
