// SPDX-FileCopyrightText: 2023 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef BACKENDPROCESSPAGE_H
#define BACKENDPROCESSPAGE_H

#include <QWidget>

class ProcessWidget;

// Shown while many packages are being read.
class BackendProcessPage : public QWidget
{
    Q_OBJECT
public:
    explicit BackendProcessPage(QWidget *parent = nullptr);

    void setPkgProcessRate(int currentRate, int pkgCount);

private:
    ProcessWidget *m_processWidget;
};

#endif  // BACKENDPROCESSPAGE_H
