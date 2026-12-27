// SPDX-FileCopyrightText: 2026 The dde-rpm-installer contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef CONFIRM_DIALOG_H
#define CONFIRM_DIALOG_H

#include <DDialog>

DWIDGET_USE_NAMESPACE

// A question with a text that may be long. Deletes itself when it is answered.
class ConfirmDialog : public DDialog
{
    Q_OBJECT
public:
    ConfirmDialog(const QString &title, const QString &text, const QString &acceptText, bool warning, QWidget *parent);

Q_SIGNALS:
    void answered(bool accepted);

private:
    void answer(bool accepted);

    bool m_answered{false};
};

#endif  // CONFIRM_DIALOG_H
