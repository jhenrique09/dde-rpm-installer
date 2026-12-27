// SPDX-FileCopyrightText: 2026 The dde-rpm-installer contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later

// Reading packages and what is said about them. Uses the packages of
// make-fixtures.sh and an RPM database of its own, no daemon and no privileges.

#include "model/rpm_list_model.h"
#include "rpm/package_notices.h"
#include "rpm/rpm_package.h"

#include <QDir>
#include <QFile>
#include <QProcess>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace Rpm;

class TestRpm : public QObject
{
    Q_OBJECT

    QTemporaryDir m_home;
    QString m_fixtures = qEnvironmentVariable("RPM_FIXTURES");

    QString file(const QString &name) const { return m_fixtures + '/' + name; }
    static bool rpm(const QString &program, const QStringList &arguments)
    {
        QProcess process;
        process.setProcessChannelMode(QProcess::ForwardedChannels);
        process.start(program, arguments);
        return process.waitForFinished() && 0 == process.exitCode();
    }
    static QList<Notice::Kind> kinds(const QList<Notice> &notices)
    {
        QList<Notice::Kind> all;
        for (const Notice &notice : notices)
            all << notice.kind;
        return all;
    }

private Q_SLOTS:
    void initTestCase()
    {
        QVERIFY2(QFile::exists(file("key.asc")), "RPM_FIXTURES is not the directory of make-fixtures.sh");
        // before the first use of librpm in this process
        qputenv("HOME", m_home.path().toLocal8Bit());
        qunsetenv("XDG_CONFIG_HOME");
        QVERIFY(QDir(m_home.path()).mkpath(".config/rpm"));
        QFile macros(m_home.filePath(".config/rpm/macros"));
        QVERIFY(macros.open(QIODevice::WriteOnly));
        macros.write("%_dbpath " + m_home.path().toLocal8Bit() + "/db\n");
        macros.close();
        QVERIFY(rpm("rpmkeys", {"--import", file("key.asc")}));
        QVERIFY(rpm("rpm", {"-i", "--justdb", "--nosignature", "--nodeps", "--noscripts", file("rit-epoch-1-1.noarch.rpm")}));
        QVERIFY(rpm("rpm", {"-i", "--justdb", "--nosignature", "--nodeps", "--noscripts", file("rit-conflicts-1-1.noarch.rpm")}));
    }

    void metadata()
    {
        const Package package = readPackage(file("rit-epoch-1-1.noarch.rpm"));
        QVERIFY(package.isValid());
        QCOMPARE(package.name, "rit-epoch");
        QCOMPARE(package.version, "3:1-1");
        QCOMPARE(package.fullNevra, "rit-epoch-3:1-1.noarch");
        QCOMPARE(package.summary, "Test package rit-epoch");
        QCOMPARE(package.vendor, "Test");
        QCOMPARE(package.license, "MIT");
        QVERIFY(!package.source);
        QVERIFY(package.archCompatible);
        QCOMPARE(package.installState, Package::SameVersion);
        QCOMPARE(readPackage(file("rit-base-1-1.noarch.rpm")).fullNevra, "rit-base-0:1-1.noarch");
        QCOMPARE(readPackage(file("rit-base-1-1.noarch.rpm")).installState, Package::NotInstalled);
    }

    void signatures()
    {
        const Package unsignedPackage = readPackage(file("rit-base-1-1.noarch.rpm"));
        QCOMPARE(unsignedPackage.signature.status, Signature::Unsigned);
        QCOMPARE(kinds(Notices::of(unsignedPackage, {}, 4096)), {Notice::Unsigned});

        const Package known = readPackage(file("known/rit-base-1-1.noarch.rpm"));
        QCOMPARE(known.signature.status, Signature::Trusted);
        QCOMPARE(known.signature.signer, "rit known <known@example.org>");
        QCOMPARE(known.origin.kind, Origin::ThirdParty);
        QVERIFY(Notices::of(known, {}, 4096).isEmpty());

        const Package unknown = readPackage(file("unknown/rit-base-1-1.noarch.rpm"));
        QCOMPARE(unknown.signature.status, Signature::UnknownKey);
        QCOMPARE(unknown.signature.keyId.size(), 16);
        QCOMPARE(kinds(Notices::of(unknown, {}, 4096)), {Notice::UnknownKey});
    }

    void forgedSignature()
    {
        const Package forged = readPackage(file("forged.rpm"));
        QCOMPARE(forged.name, "rit-base");
        QCOMPARE(forged.signature.status, Signature::UnknownKey);
        QVERIFY(forged.signature.signer.isEmpty());
        QCOMPARE(forged.origin.kind, Origin::Unknown);
        QCOMPARE(kinds(Notices::of(forged, {}, 4096)), {Notice::UnknownKey});
    }

    void damaged()
    {
        QCOMPARE(readPackage(file("damaged.rpm")).error, Package::Damaged);
        QCOMPARE(readPackage(file("truncated.rpm")).error, Package::Damaged);
        QCOMPARE(readPackage(file("text.rpm")).error, Package::NotAnRpm);
        QCOMPARE(readPackage(file("none.rpm")).error, Package::CannotOpen);
    }

    void refusals()
    {
        const QString foreign = systemArch() == "x86_64" ? "aarch64" : "x86_64";
        QVERIFY(Notices::refusal(readPackage(file("rit-foreign-1-1." + foreign + ".rpm"))).contains(foreign));
        QVERIFY(Notices::refusal(readPackage(file("rit-base-1-1.src.rpm"))).contains("source"));
        QVERIFY(Notices::refusal(readPackage(file("rit-base-1-1.noarch.rpm"))).isEmpty());
    }

    void repositories()
    {
        const Package package = readPackage(file("known/rit-base-1-1.noarch.rpm"));
        QVERIFY(package.repositoryFiles.isEmpty());
        const Package adds = readPackage(file("rit-repository-1-1.noarch.rpm"));
        QCOMPARE(adds.repositoryFiles, {"/etc/yum.repos.d/rit.repo"});
        const QList<Notice> notices = Notices::of(adds, {}, 4096);
        QCOMPARE(kinds(notices), QList({Notice::Unsigned, Notice::AddsRepository}));
        QVERIFY(!notices.last().needsConfirmation);
    }

    void pageSize()
    {
        const QString path = file("rit-pages-1-1." + QSysInfo::buildCpuArchitecture().replace("arm64", "aarch64") + ".rpm");
        if (!QFile::exists(path))
            QSKIP("no native package for this architecture");
        QCOMPARE(filesBelowPageSize(path, 16384), {"/usr/bin/rit-4k"});
        QVERIFY(filesBelowPageSize(path, 4096).isEmpty());
        QCOMPARE(kinds(Notices::of(readPackage(path), {"/usr/bin/rit-4k"}, 16384)), QList({Notice::Unsigned, Notice::PageSize}));
    }

    void conflicts()
    {
        QVERIFY(fileConflicts(file("rit-epoch-1-1.noarch.rpm")).isEmpty());
        QVERIFY(rpm("rpm", {"-i", "--justdb", "--nosignature", "--nodeps", "--noscripts", file("rit-same-file-1-1.noarch.rpm")}));
        QCOMPARE(fileConflicts(file("rit-base-1-1.noarch.rpm")), {"/usr/share/rit/rit-base (rit-same-file)"});
    }

    void origins()
    {
        // user ids and vendors as they are in the real packages
        QCOMPARE(originFromSigner("Fedora (45) <fedora-45-primary@fedoraproject.org>").kind, Origin::Fedora);
        QCOMPARE(originFromSigner("Aurora Silicon <packages@aurorasilicon.org>").kind, Origin::Aurora);
        QCOMPARE(originFromSigner("mozixun_Fedora-DDE-Remix (None) <mozixun#Fedora-DDE-Remix@copr.fedorahosted.org>").kind,
                 Origin::DdeCopr);
        QCOMPARE(originFromSigner("someone_thing (None) <someone#thing@copr.fedorahosted.org>").kind, Origin::Copr);
        QCOMPARE(originFromSigner("Example Inc. <packages@example.com>").kind, Origin::ThirdParty);
        QCOMPARE(originFromInstalledVendor("Fedora Project").kind, Origin::Fedora);
        QCOMPARE(originFromInstalledVendor("Aurora Silicon").kind, Origin::Aurora);
        QCOMPARE(originFromInstalledVendor("Fedora Copr - user mozixun").kind, Origin::DdeCopr);
    }

    void replacesPlatform_data()
    {
        QTest::addColumn<int>("from");
        QTest::addColumn<int>("to");
        QTest::addColumn<bool>("warns");
        QTest::newRow("Aurora to Fedora") << int(Origin::Aurora) << int(Origin::Fedora) << true;
        QTest::newRow("Aurora to unknown") << int(Origin::Aurora) << int(Origin::Unknown) << true;
        QTest::newRow("DDE to Fedora") << int(Origin::DdeCopr) << int(Origin::Fedora) << true;
        QTest::newRow("Aurora to Aurora") << int(Origin::Aurora) << int(Origin::Aurora) << false;
        QTest::newRow("Fedora to other") << int(Origin::Fedora) << int(Origin::ThirdParty) << false;
    }

    void replacesPlatform()
    {
        QFETCH(int, from);
        QFETCH(int, to);
        QFETCH(bool, warns);
        Package package;
        package.signature.status = Signature::Trusted;
        package.origin.kind = Origin::Kind(to);
        package.installed.found = true;
        package.installed.origin.kind = Origin::Kind(from);
        QCOMPARE(kinds(Notices::of(package, {}, 4096)).contains(Notice::ReplacesPlatform), warns);
    }

    void versions()
    {
        QVERIFY(compareVersions("1.9-1", "1.10-1") < 0);
        QVERIFY(compareVersions("1:1-1", "2-1") > 0);
        QVERIFY(compareVersions("1.0~rc1-1", "1.0-1") < 0);
        QCOMPARE(compareVersions("0:1-1", "1-1"), 0);
    }

    void restart()
    {
        for (const char *name : {"kernel-aurora-core", "kernel-core", "mesa-aurora-dri-drivers", "mesa-libGL", "glibc", "treeland", "ddm"})
            QVERIFY2(Notices::needRestart({"zstd", name}), name);
        for (const char *name : {"zstd", "kernel-tools", "glibc-langpack-pt", "treeland-devel"})
            QVERIFY2(!Notices::needRestart({name}), name);
    }

    void listModel()
    {
        RpmListModel model;
        QSignalSpy count(&model, &RpmListModel::packageCountChanged);
        QSignalSpy failed(&model, &RpmListModel::appendFailed);
        model.appendPackages({file("rit-base-1-1.noarch.rpm"),
                              file("rit-base-1-1.noarch.rpm"),
                              file("rit-base-2-1.noarch.rpm"),
                              file("rit-base-1-1.src.rpm"),
                              file("text.rpm"),
                              file("none.rpm")});
        model.appendPackages({file("rit-epoch-1-1.noarch.rpm")});  // while the others are read
        QTRY_COMPARE(count.size(), 2);
        QCOMPARE(count.at(0).at(0).toInt(), 2);
        QCOMPARE(count.at(1).at(0).toInt(), 3);
        QList<Pkg::AppendFailReason> reasons;
        for (const auto &arguments : failed)
            reasons << arguments.at(0).value<Pkg::AppendFailReason>();
        QCOMPARE(reasons,
                 QList({Pkg::PackageAlreadyExists, Pkg::PackageOtherVersion, Pkg::PackageInvalid, Pkg::PackageNotReadable}));
        QVERIFY(model.refusal(0).isEmpty());
        QVERIFY(!model.refusal(1).isEmpty());

        model.removePackage(0);
        model.removePackage(1);
        QCOMPARE(model.rowCount(), 1);
        QVERIFY(!model.hasInstallable());
        model.install();
        QVERIFY(model.isWorkerPrepare());
    }

    void changedFile()
    {
        const QString path = m_home.filePath("package.rpm");
        QVERIFY(QFile::copy(file("rit-base-1-1.noarch.rpm"), path));
        RpmListModel model;
        QSignalSpy count(&model, &RpmListModel::packageCountChanged);
        QSignalSpy changed(&model, &RpmListModel::packageChanged);
        model.appendPackages({path});
        QTRY_COMPARE(count.size(), 1);
        QVERIFY(QFile::remove(path));
        QVERIFY(QFile::copy(file("rit-base-2-1.noarch.rpm"), path));
        model.install();
        QTRY_COMPARE(changed.size(), 1);
        QVERIFY(model.isWorkerPrepare());
        QCOMPARE(model.rowCount(), 0);
    }

    void noticesStopTheInstallation()
    {
        RpmListModel model;
        QSignalSpy count(&model, &RpmListModel::packageCountChanged);
        QSignalSpy confirm(&model, &RpmListModel::noticesNeedConfirmation);
        QSignalSpy cancelled(&model, &RpmListModel::workerCancelled);
        // a name the daemon does not take: it has to be copied
        const QString path = m_home.filePath("download");
        QVERIFY(QFile::copy(file("rit-base-1-1.noarch.rpm"), path));
        model.appendPackages({path});
        QTRY_COMPARE(count.size(), 1);
        model.install();
        QTRY_COMPARE(confirm.size(), 1);
        QVERIFY(!model.isWorkerPrepare());
        model.cancel();
        QCOMPARE(cancelled.size(), 1);
        QVERIFY(model.isWorkerPrepare());
    }
};

QTEST_GUILESS_MAIN(TestRpm)
#include "test_rpm.moc"
