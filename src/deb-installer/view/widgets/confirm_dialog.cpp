// SPDX-FileCopyrightText: 2026 The dde-rpm-installer contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "confirm_dialog.h"

#include <DLabel>

#include <QScrollArea>
#include <QScrollBar>

ConfirmDialog::ConfirmDialog(const QString &title, const QString &text, const QString &acceptText, bool warning, QWidget *parent)
    : DDialog(parent)
{
    constexpr int kWidth = 400;
    constexpr int kMaxHeight = 220;

    setObjectName("ConfirmDialog");
    setAccessibleName("ConfirmDialog");
    setModal(true);
    setIcon(QIcon::fromTheme(warning ? "dialog-warning" : "dde-rpm-installer"));
    setTitle(title);
    setWordWrapTitle(true);

    auto *label = new DLabel(text);
    label->setObjectName("ConfirmDialogText");
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    label->setAlignment(Qt::AlignLeft | Qt::AlignTop);

    auto *area = new QScrollArea(this);
    area->setFrameShape(QFrame::NoFrame);
    area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    area->setWidgetResizable(true);
    area->setWidget(label);
    area->viewport()->setAutoFillBackground(false);
    label->setAutoFillBackground(false);
    const int textWidth = kWidth - area->verticalScrollBar()->sizeHint().width() - 4;
    area->setFixedSize(kWidth, qMin(kMaxHeight, label->heightForWidth(textWidth) + 8));
    addContent(area, Qt::AlignHCenter);

    addButton(tr("Cancel", "button"));
    addButton(acceptText, !warning, warning ? DDialog::ButtonWarning : DDialog::ButtonRecommend);
    // Enter must not install something the user was just warned about
    if (warning)
        setDefaultButton(0);

    // Escape and close() end in finished() without a button
    connect(this, &DDialog::buttonClicked, this, [this](int index, const QString &) { answer(1 == index); });
    connect(this, &QDialog::finished, this, [this] { answer(false); }, Qt::QueuedConnection);
}

void ConfirmDialog::answer(bool accepted)
{
    if (m_answered)
        return;
    m_answered = true;
    Q_EMIT answered(accepted);
    deleteLater();
}
