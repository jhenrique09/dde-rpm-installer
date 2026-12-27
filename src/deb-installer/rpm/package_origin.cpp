// SPDX-FileCopyrightText: 2026 The dde-rpm-installer contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "package_origin.h"

#include <QRegularExpression>
#include <QStringList>

namespace Rpm {

// owner/project of the Copr projects with the packages of DDE
static const QStringList kDdeCoprProjects{"mozixun/Fedora-DDE-Remix", "jhenrique09/aurora-silicon-dde"};

Origin originFromSigner(const QString &signer)
{
    if (signer.isEmpty())
        return {};

    // "name (comment) <address>"
    static const QRegularExpression kUserId("^\\s*(.*?)\\s*(?:\\([^)]*\\))?\\s*(?:<([^>]*)>)?\\s*$");
    const auto match = kUserId.match(signer);
    const QString address = match.captured(2);
    const QString name = match.captured(1).isEmpty() ? signer : match.captured(1);

    if (address.endsWith("@fedoraproject.org"))
        return {Origin::Fedora, "Fedora"};
    if (address.endsWith("@aurorasilicon.org"))
        return {Origin::Aurora, "Aurora Silicon"};

    // owner#project@copr.fedorahosted.org
    static const QRegularExpression kCopr("^([^#]+)#(.+)@copr\\.fedorahosted\\.org$");
    const auto copr = kCopr.match(address);
    if (copr.hasMatch()) {
        const QString project = copr.captured(1) + '/' + copr.captured(2);
        const auto kind = kDdeCoprProjects.contains(project) ? Origin::DdeCopr : Origin::Copr;
        return {kind, "Copr " + project};
    }

    return {Origin::ThirdParty, name};
}

Origin originFromInstalledVendor(const QString &vendor)
{
    if (vendor.isEmpty())
        return {};
    if (vendor == "Fedora Project")
        return {Origin::Fedora, "Fedora"};
    if (vendor == "Aurora Silicon")
        return {Origin::Aurora, vendor};

    // Copr writes the owner only, not the project
    static const QRegularExpression kCopr("^Fedora Copr - (?:user|group) (.+)$");
    const auto copr = kCopr.match(vendor);
    if (copr.hasMatch()) {
        const QString owner = copr.captured(1);
        bool dde = false;
        for (const QString &project : kDdeCoprProjects)
            dde = dde || project.section('/', 0, 0) == owner;
        return {dde ? Origin::DdeCopr : Origin::Copr, "Copr " + owner};
    }

    return {Origin::ThirdParty, vendor};
}

}  // namespace Rpm
