// SPDX-FileCopyrightText: 2023 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "backendprocesspage.h"
#include "utils/utils.h"
#include "view/widgets/processwidget.h"

#include <QVBoxLayout>

BackendProcessPage::BackendProcessPage(QWidget *parent)
    : QWidget(parent)
    , m_processWidget(new ProcessWidget(this))
{
    m_processWidget->setIcon(Utils::packageIcon());
    m_processWidget->setMainText(tr("Loading packages..."));
    m_processWidget->setProcessText(tr("%1/%2 loaded"));

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(m_processWidget);
}

void BackendProcessPage::setPkgProcessRate(int currentRate, int pkgCount)
{
    m_processWidget->setProgress(currentRate, pkgCount);
}
