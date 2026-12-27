// SPDX-FileCopyrightText: 2026 The dde-rpm-installer contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef PACKAGE_ORIGIN_H
#define PACKAGE_ORIGIN_H

#include <QString>

namespace Rpm {

// Who published a package.
struct Origin
{
    enum Kind {
        Unknown,  // not signed, or signed by a key that is not installed
        Fedora,
        Aurora,   // Aurora Silicon, the Fedora Remix for Apple computers
        DdeCopr,  // the Copr projects DDE is installed from
        Copr,     // any other Copr project
        ThirdParty,
    };
    Kind kind{Unknown};
    QString name;  // to show, empty when unknown

    // The packages this system depends on to work on this computer and with
    // this desktop. Replacing one with a build of someone else needs a warning.
    [[nodiscard]] bool isPlatform() const { return Aurora == kind || DdeCopr == kind; }
};

// `signer` is the user id of a key of the RPM database. Only an administrator
// can add one, so its text can be trusted.
[[nodiscard]] Origin originFromSigner(const QString &signer);

// For installed packages, which do not keep the user id of the key at hand.
// Do not use with the vendor of a file: anyone can write anything there.
[[nodiscard]] Origin originFromInstalledVendor(const QString &vendor);

}  // namespace Rpm

#endif  // PACKAGE_ORIGIN_H
