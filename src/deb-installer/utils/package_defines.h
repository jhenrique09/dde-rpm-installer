// SPDX-FileCopyrightText: 2022 - 2026 UnionTech Software Technology Co., Ltd.
// SPDX-FileCopyrightText: 2026 The dde-rpm-installer contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef PACKAGE_DEFINES_H
#define PACKAGE_DEFINES_H

#include <QMetaType>

namespace Pkg {

enum AppendFailReason {
    PackageInvalid,       // damaged, or not an RPM package
    PackageNotReadable,   // missing, or no permission
    PackageAlreadyExists,  // the same file is in the list
    PackageOtherVersion,   // the list has another version of the package
};

enum PackageOperationStatus {
    Prepare,    // not started
    Operating,  // installing / removing
    Success,
    Failed,
    Waiting,  // for its turn
};

}  // namespace Pkg

Q_DECLARE_METATYPE(Pkg::AppendFailReason)

#endif  // PACKAGE_DEFINES_H
