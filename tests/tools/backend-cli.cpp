// SPDX-FileCopyrightText: 2026 The dde-rpm-installer contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later

// Drives Dnf5Backend without the interface:
//   backend-cli [--dry] [--cancel-at=prepared|running] ACTION SPEC [ACTION SPEC]...
//   backend-cli newest NAME ARCH

#include "backend/dnf5_backend.h"

#include <QCoreApplication>
#include <QTimer>

#include <cstdio>

static void print(const QString &line)
{
    puts(qPrintable(line));
    fflush(stdout);
}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QStringList arguments = app.arguments().mid(1);
    const bool dry = arguments.removeAll("--dry") > 0;
    QString cancelAt;
    if (arguments.value(0).startsWith("--cancel-at="))
        cancelAt = arguments.takeFirst().section('=', 1);

    Dnf5Backend backend;
    if (arguments.value(0) == "newest") {
        QObject::connect(&backend, &Dnf5Backend::newestAvailable, &app, [&](auto name, auto, auto available) {
            print("NEWEST " + name + " [" + available.version + "] [" + available.nevra + "] " + available.repository);
            app.quit();
        });
        backend.findNewest(arguments.value(1), arguments.value(2));
        return app.exec();
    }

    static const QStringList kActions{"install", "upgrade", "downgrade", "reinstall", "remove"};
    QList<Dnf5Backend::Request> requests;
    for (int i = 0; i + 1 < arguments.size(); i += 2)
        requests << Dnf5Backend::Request{Dnf5Backend::Action(kActions.indexOf(arguments.at(i))), arguments.at(i + 1)};

    QObject::connect(&backend, &Dnf5Backend::output, &app, [](auto line) { print("| " + line); });
    QObject::connect(&backend, &Dnf5Backend::progressChanged, &app, [](int percent) { print("PROGRESS " + QString::number(percent)); });
    QObject::connect(&backend, &Dnf5Backend::cancelableChanged, &app, [&](bool on) { print(QString("CANCELABLE %1").arg(on)); });
    QObject::connect(&backend, &Dnf5Backend::packageFinished, &app, [](auto nevra) { print("DONE " + nevra); });
    QObject::connect(&backend, &Dnf5Backend::keyConfirmationRequested, &app, [&](auto id, auto users, auto, auto) {
        print("KEY " + id + ' ' + users.join(','));
        backend.confirmKey(id, true);
    });
    QObject::connect(&backend, &Dnf5Backend::planReady, &app, [&](const Dnf5Backend::Plan &plan) {
        static const QStringList kChanges{"install", "upgrade", "downgrade", "reinstall", "remove", "replace"};
        for (const auto &item : plan.items) {
            print(QString("PLAN %1 %2%3%4")
                      .arg(kChanges.at(item.change), item.fullNevra, item.local ? " local" : "", item.unused ? " unused" : ""));
        }
        print(QString("PLAN erasing=%1 offline=%2 download=%3").arg(plan.erasing).arg(plan.offline).arg(plan.downloadSize()));
        if (dry) {
            app.quit();
        } else if (cancelAt == "prepared") {
            backend.cancel();
        } else {
            backend.run();
            if (cancelAt == "running")
                QTimer::singleShot(1500, &backend, &Dnf5Backend::cancel);
        }
    });
    QObject::connect(&backend, &Dnf5Backend::finished, &app, [&](const QString &warning) {
        print("FINISHED " + warning);
        app.quit();
    });
    QObject::connect(&backend, &Dnf5Backend::failed, &app, [&](auto error, const QString &message) {
        static const QStringList kErrors{
            "NotAuthorized", "Cancelled", "ServiceUnavailable", "Unresolvable", "ProtectedPackage", "TransactionFailed"};
        print("FAILED " + kErrors.at(error) + ": " + message);
        app.exit(1);
    });
    backend.prepare(requests);
    return app.exec();
}
