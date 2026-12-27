// SPDX-FileCopyrightText: 2026 The dde-rpm-installer contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later

// Prints what the installer reads from RPM files, one line per file, to
// compare with `rpm -qp`. With --pages it also looks for programs that a
// kernel with 16 KB pages cannot load, which unpacks the payload.

#include "rpm/rpm_package.h"

#include <QCoreApplication>
#include <QTextStream>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QStringList paths = app.arguments().mid(1);
    const bool pages = paths.removeOne("--pages");
    QTextStream out(stdout);
    for (const QString &path : paths) {
        const Rpm::Package p = Rpm::readPackage(path);
        out << QStringList{QString::number(p.error), p.nevra, p.arch, p.summary, p.license, p.vendor,
                           p.source ? "source" : "binary", p.archCompatible ? "runs" : "foreign",
                           QString::number(p.signature.status), p.signature.keyId, p.signature.signer, p.origin.name,
                           QString::number(p.installState), p.installed.version, p.repositoryFiles.join(','),
                           QString::fromLatin1(p.digest.toHex())}
                   .join('|')
            << '\n';
        if (pages) {
            for (const QString &file : Rpm::filesBelowPageSize(path, 16384))
                out << "  below 16 KB: " << file << '\n';
        }
        out.flush();
    }
    return 0;
}
