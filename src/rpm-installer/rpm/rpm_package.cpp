// SPDX-FileCopyrightText: 2026 The dde-rpm-installer contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "rpm_package.h"

#include <QCryptographicHash>
#include <QFile>
#include <QRegularExpression>
#include <QScopeGuard>

#include <rpm/header.h>
#include <rpm/rpmarchive.h>
#include <rpm/rpmcli.h>
#include <rpm/rpmdb.h>
#include <rpm/rpmds.h>
#include <rpm/rpmfi.h>
#include <rpm/rpmfiles.h>
#include <rpm/rpmio.h>
#include <rpm/rpmlib.h>
#include <rpm/rpmlog.h>
#include <rpm/rpmtd.h>
#include <rpm/rpmts.h>
#include <rpm/rpmver.h>

#include <elf.h>

#include <mutex>
#include <vector>

#include "utils/ddlog.h"

namespace Rpm {

static int forwardRpmLog(rpmlogRec record, rpmlogCallbackData)
{
    // "Header V4 RSA/SHA256 Signature, key ID ...: NOKEY" and the like, which
    // the interface explains in its own words
    qCInfo(appLog) << "librpm:" << QString::fromUtf8(rpmlogRecMessage(record)).trimmed();
    return 0;
}

static void initRpm()
{
    static std::once_flag kOnce;
    std::call_once(kOnce, [] {
        rpmReadConfigFiles(nullptr, nullptr);
        rpmlogSetCallback(forwardRpmLog, nullptr);
    });
}

static QString text(Header header, rpmTagVal tag)
{
    return QString::fromUtf8(headerGetString(header, tag));
}

static QString format(Header header, const char *query)
{
    char *raw = headerFormat(header, query, nullptr);
    const QString value = QString::fromUtf8(raw);
    free(raw);
    return value;
}

static QStringList textList(Header header, rpmTagVal tag)
{
    QStringList values;
    rpmtd data = rpmtdNew();
    if (headerGet(header, tag, data, HEADERGET_EXT)) {
        while (const char *value = rpmtdNextString(data))
            values << QString::fromUtf8(value);
    }
    rpmtdFreeData(data);
    rpmtdFree(data);
    return values;
}

static QString versionOf(Header header)
{
    return format(header, "%|EPOCH?{%{EPOCH}:}|%{VERSION}-%{RELEASE}");
}

/**
   @return true if the package has a signature by a key of the RPM database that
           matches. rpmReadPackageFile() is not enough: it accepts a package
           with an old signature of header and payload without looking at it.
 */
static bool verifySignature(rpmts ts, const QByteArray &path)
{
    FD_t fd = Fopen(path.constData(), "r.ufdio");
    if (!fd)
        return false;
    const int level = rpmtsSetVfyLevel(ts, RPMSIG_SIGNATURE_TYPE | RPMSIG_DIGEST_TYPE);
    // documented as unused, but without it the function fails
    rpmQVKArguments_s arguments = {};
    const bool verified = !Ferror(fd) && 0 == rpmVerifySignatures(&arguments, ts, fd, path.constData());
    rpmtsSetVfyLevel(ts, level);
    Fclose(fd);
    return verified;
}

/**
   @brief Finds who signed the package. This only looks for the name of the key,
          it says nothing about the signature being right.
 */
static void findSigner(rpmts ts, Header header, Signature &signature)
{
    // RPM 6 keeps any number of signatures in OPENPGP, older packages have one
    // of the others. The text ends with "key fingerprint: ..." or "Key ID ...".
    static const char *kQueries[] = {
        "[%{OPENPGP:pgpsig}\n]", "%|RSAHEADER?{%{RSAHEADER:pgpsig}}|", "%|DSAHEADER?{%{DSAHEADER:pgpsig}}|",
        "%|SIGPGP?{%{SIGPGP:pgpsig}}|", "%|SIGGPG?{%{SIGGPG:pgpsig}}|"};
    static const QRegularExpression kKey("([0-9a-fA-F]{16,64})\\s*$", QRegularExpression::MultilineOption);

    for (const char *query : kQueries) {
        auto matches = kKey.globalMatch(format(header, query));
        while (matches.hasNext()) {
            const QString keyId = matches.next().captured(1).toLower().right(16);
            if (signature.keyId.isEmpty())
                signature.keyId = keyId;

            // An imported key is a package that provides gpg(<key id>) for the
            // key and for each of its subkeys.
            const QByteArray provide = "gpg(" + keyId.toLatin1() + ')';
            rpmdbMatchIterator it = rpmtsInitIterator(ts, RPMDBI_PROVIDENAME, provide.constData(), 0);
            if (Header key = rpmdbNextIterator(it)) {
                signature.keyId = keyId;
                signature.signer = text(key, RPMTAG_PACKAGER);
            }
            rpmdbFreeIterator(it);
            if (!signature.signer.isEmpty())
                return;
        }
    }
}

static bool isInstallOnly(Header header)
{
    // the defaults of the installonlypkgs option of dnf
    static const QStringList kProvides{"installonlypkg(kernel)",
                                       "installonlypkg(kernel-module)",
                                       "installonlypkg(vm)",
                                       "multiversion(kernel)"};
    if (text(header, RPMTAG_NAME) == "kernel")
        return true;
    const QStringList provides = textList(header, RPMTAG_PROVIDENAME);
    return std::any_of(kProvides.cbegin(), kProvides.cend(), [&](const QString &name) { return provides.contains(name); });
}

static void findInstalled(rpmts ts, Header header, Package &package)
{
    rpmdbMatchIterator it = rpmtsInitIterator(ts, RPMDBI_NAME, headerGetString(header, RPMTAG_NAME), 0);
    bool sameArch = false;
    while (Header installed = rpmdbNextIterator(it)) {
        const QString arch = text(installed, RPMTAG_ARCH);
        const bool matches = arch == package.arch;
        // Packages of two architectures can live side by side (i686 and
        // x86_64), but noarch and native builds replace each other.
        if (!matches && (sameArch || (arch != "noarch" && package.arch != "noarch")))
            continue;

        const int order = rpmVersionCompare(installed, header);
        // Another kernel is added next to the installed ones.
        if (package.installOnly && order != 0)
            continue;

        sameArch = matches;
        package.installState = 0 == order ? Package::SameVersion
                                          : (order < 0 ? Package::EarlierInstalled : Package::LaterInstalled);
        package.installed.found = true;
        package.installed.version = versionOf(installed);
        package.installed.arch = arch;
        package.installed.vendor = text(installed, RPMTAG_VENDOR);
        package.installed.nevra = format(installed, "%{NAME}-%|EPOCH?{%{EPOCH}}:{0}|:%{VERSION}-%{RELEASE}.%{ARCH}");
        package.installed.origin = originFromInstalledVendor(package.installed.vendor);
    }
    rpmdbFreeIterator(it);
}

/**
   @brief Reads the file once for the digest of the whole file and, from
          `payloadOffset` on, for the digest of the payload that the (signed)
          header carries.
   @return false when the payload does not match the header.
 */
static bool checkDigests(const QString &path, qint64 payloadOffset, const QString &payloadSha256, QByteArray &digest)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return false;

    QCryptographicHash whole(QCryptographicHash::Sha256);
    QCryptographicHash payload(QCryptographicHash::Sha256);
    std::vector<char> buffer(1 << 20);
    qint64 offset = 0;
    qint64 count = 0;
    while ((count = file.read(buffer.data(), static_cast<qint64>(buffer.size()))) > 0) {
        whole.addData(QByteArrayView(buffer.data(), count));
        const qint64 skip = qBound<qint64>(0, payloadOffset - offset, count);
        payload.addData(QByteArrayView(buffer.data() + skip, count - skip));
        offset += count;
    }
    if (count < 0)
        return false;

    digest = whole.result();
    // packages built before RPM 4.14 do not have it; RPM checks their MD5
    // when it installs them
    return payloadSha256.isEmpty() || payloadSha256 == QString::fromLatin1(payload.result().toHex());
}

Package readPackage(const QString &path)
{
    initRpm();

    Package package;
    package.path = path;

    FD_t fd = Fopen(QFile::encodeName(path).constData(), "r.ufdio");
    if (!fd || Ferror(fd)) {
        qCWarning(appLog) << "Cannot open" << path << Fstrerror(fd);
        if (fd)
            Fclose(fd);
        package.error = Package::CannotOpen;
        return package;
    }
    rpmts ts = rpmtsCreate();
    Header header = nullptr;
    const auto cleanup = qScopeGuard([&] {
        headerFree(header);
        rpmtsFree(ts);
        Fclose(fd);
    });

    // checks the digest of the header and its signature against the keys of
    // the RPM database
    const rpmRC result = rpmReadPackageFile(ts, fd, QFile::encodeName(path).constData(), &header);
    if (RPMRC_NOTFOUND == result) {
        package.error = Package::NotAnRpm;
        return package;
    }
    if (!header) {
        // The magic number tells a damaged package from any other file.
        QFile file(path);
        const bool rpm = file.open(QIODevice::ReadOnly) && file.read(4) == QByteArray::fromHex("edabeedb");
        package.error = rpm ? Package::Damaged : Package::NotAnRpm;
        return package;
    }

    package.name = text(header, RPMTAG_NAME);
    package.version = versionOf(header);
    package.arch = text(header, RPMTAG_ARCH);
    // rpmbuild allows nothing else, and these end in dialogs and in requests to
    // the daemon, where "*" has a meaning
    static const QRegularExpression kAllowed("^[A-Za-z0-9._+~^:-]+$");
    for (const QString &value : {package.name, package.version, package.arch}) {
        if (!kAllowed.match(value).hasMatch()) {
            qCWarning(appLog) << "Not a valid name or version:" << path << value;
            package.error = Package::Damaged;
            return package;
        }
    }
    package.nevra = format(header, "%{NAME}-%|EPOCH?{%{EPOCH}:}|%{VERSION}-%{RELEASE}.%{ARCH}");
    package.fullNevra = format(header, "%{NAME}-%|EPOCH?{%{EPOCH}}:{0}|:%{VERSION}-%{RELEASE}.%{ARCH}");
    package.summary = text(header, RPMTAG_SUMMARY);
    package.description = text(header, RPMTAG_DESCRIPTION);
    package.vendor = text(header, RPMTAG_VENDOR);
    package.license = text(header, RPMTAG_LICENSE);
    package.source = headerIsSource(header);
    package.archCompatible = package.source || rpmMachineScore(RPM_MACHTABLE_INSTARCH, package.arch.toLatin1().constData()) > 0;
    package.installOnly = isInstallOnly(header);
    for (const QString &file : textList(header, RPMTAG_FILENAMES)) {
        if (file.startsWith("/etc/yum.repos.d/") && file.endsWith(".repo"))
            package.repositoryFiles << file;
    }

    findSigner(ts, header, package.signature);
    if (RPMRC_FAIL == result) {
        package.signature.status = Signature::Invalid;
        package.error = Package::Damaged;
    } else if (package.signature.keyId.isEmpty()) {
        package.signature.status = Signature::Unsigned;
    } else if (RPMRC_OK == result && !package.signature.signer.isEmpty() &&
               verifySignature(ts, QFile::encodeName(path))) {
        package.signature.status = Signature::Trusted;
        package.origin = originFromSigner(package.signature.signer);
    } else {
        // RPMRC_NOKEY, RPMRC_NOTTRUSTED for an expired or revoked key, or a
        // signature that was copied from another package
        package.signature.status = Signature::UnknownKey;
        package.signature.signer.clear();
    }

    const QStringList payload = textList(header, RPMTAG_PAYLOADSHA256);
    if (!checkDigests(path, Ftell(fd), payload.value(0), package.digest)) {
        qCWarning(appLog) << "The payload does not match its digest:" << path;
        package.error = Package::Damaged;
    }

    if (!package.source)
        findInstalled(ts, header, package);
    return package;
}

QString systemArch()
{
    initRpm();
    const char *arch = nullptr;
    rpmGetArchInfo(&arch, nullptr);
    return QString::fromLatin1(arch);
}

int compareVersions(const QString &left, const QString &right)
{
    rpmver l = rpmverParse(left.toUtf8().constData());
    rpmver r = rpmverParse(right.toUtf8().constData());
    const int order = l && r ? rpmverCmp(l, r) : left.compare(right);
    rpmverFree(l);
    rpmverFree(r);
    return order;
}

/**
   @return true if `head`, the first bytes of a file, is a program or library of
           this architecture with a segment that is aligned to less than a page.
 */
static bool isBelowPageSize(const QByteArray &head, long pageSize)
{
    if (head.size() < int(sizeof(Elf64_Ehdr)) || !head.startsWith(ELFMAG))
        return false;
    Elf64_Ehdr elf;
    memcpy(&elf, head.constData(), sizeof(elf));
#if defined(__aarch64__)
    constexpr Elf64_Half kMachine = EM_AARCH64;
#elif defined(__x86_64__)
    constexpr Elf64_Half kMachine = EM_X86_64;
#else
    constexpr Elf64_Half kMachine = EM_NONE;
#endif
    // emulators ship programs of other architectures on purpose
    if (elf.e_ident[EI_CLASS] != ELFCLASS64 || elf.e_machine != kMachine || (elf.e_type != ET_EXEC && elf.e_type != ET_DYN))
        return false;

    for (int i = 0; i < elf.e_phnum; ++i) {
        const quint64 offset = elf.e_phoff + quint64(i) * elf.e_phentsize;
        if (offset + sizeof(Elf64_Phdr) > quint64(head.size()))
            break;
        Elf64_Phdr segment;
        memcpy(&segment, head.constData() + offset, sizeof(segment));
        // the condition the dynamic loader of glibc refuses a file on
        if (PT_LOAD == segment.p_type && (segment.p_align & quint64(pageSize - 1)) != 0)
            return true;
    }
    return false;
}

QStringList filesBelowPageSize(const QString &path, long pageSize, int limit)
{
    initRpm();

    QStringList names;
    const QByteArray encoded = QFile::encodeName(path);
    FD_t fd = Fopen(encoded.constData(), "r.ufdio");
    if (!fd || Ferror(fd)) {
        if (fd)
            Fclose(fd);
        return names;
    }
    rpmts ts = rpmtsCreate();
    // readPackage() checked everything already
    rpmtsSetVSFlags(ts, rpmVSFlags(RPMVSF_MASK_NODIGESTS | RPMVSF_MASK_NOSIGNATURES | RPMVSF_NOHDRCHK));
    Header header = nullptr;
    rpmReadPackageFile(ts, fd, encoded.constData(), &header);
    if (header && text(header, RPMTAG_ARCH) != "noarch") {
        const QString compressor = text(header, RPMTAG_PAYLOADCOMPRESSOR);
        const QByteArray mode = "r." + (compressor.isEmpty() ? QByteArray("gzip") : compressor.toLatin1());
        rpmfiles files = rpmfilesNew(nullptr, header, 0, RPMFI_KEEPHEADER);
        FD_t payload = Fdopen(fdDup(Fileno(fd)), mode.constData());
        rpmfi iterator = payload ? rpmfiNewArchiveReader(payload, files, RPMFI_ITER_READ_ARCHIVE) : nullptr;
        // The program headers follow the ELF header.
        QByteArray head(4096, Qt::Uninitialized);
        while (iterator && rpmfiNext(iterator) >= 0 && names.size() < limit) {
            if (!S_ISREG(rpmfiFMode(iterator)) || !rpmfiArchiveHasContent(iterator))
                continue;
            const QString name = QString::fromUtf8(rpmfiFN(iterator));
            const ssize_t count = rpmfiArchiveRead(iterator, head.data(), size_t(head.size()));
            if (count > 0 && !name.startsWith("/usr/lib/debug/") && isBelowPageSize(head.first(count), pageSize))
                names << name;
        }
        if (iterator) {
            rpmfiArchiveClose(iterator);
            rpmfiFree(iterator);
        }
        if (payload)
            Fclose(payload);
        rpmfilesFree(files);
    }
    headerFree(header);
    rpmtsFree(ts);
    Fclose(fd);
    return names;
}

QStringList fileConflicts(const QString &path, int limit)
{
    initRpm();

    QStringList conflicts;
    const QByteArray encoded = QFile::encodeName(path);
    FD_t fd = Fopen(encoded.constData(), "r.ufdio");
    if (!fd || Ferror(fd)) {
        if (fd)
            Fclose(fd);
        return conflicts;
    }
    rpmts ts = rpmtsCreate();
    rpmtsSetVSFlags(ts, rpmVSFlags(RPMVSF_MASK_NODIGESTS | RPMVSF_MASK_NOSIGNATURES | RPMVSF_NOHDRCHK));
    Header header = nullptr;
    rpmReadPackageFile(ts, fd, encoded.constData(), &header);
    if (header) {
        const QString name = text(header, RPMTAG_NAME);
        rpmfiles files = rpmfilesNew(nullptr, header, 0, RPMFI_KEEPHEADER);
        rpmfi file = rpmfilesIter(files, RPMFI_ITER_FWD);
        while (file && rpmfiNext(file) >= 0 && conflicts.size() < limit) {
            if (S_ISDIR(rpmfiFMode(file)) || (rpmfiFFlags(file) & RPMFILE_GHOST))
                continue;
            rpmdbMatchIterator it = rpmtsInitIterator(ts, RPMDBI_INSTFILENAMES, rpmfiFN(file), 0);
            while (Header owner = rpmdbNextIterator(it)) {
                if (text(owner, RPMTAG_NAME) == name)
                    continue;  // the version that would be replaced
                rpmfiles ownerFiles = rpmfilesNew(nullptr, owner, 0, RPMFI_KEEPHEADER);
                const int index = rpmfilesFindFN(ownerFiles, rpmfiFN(file));
                if (index >= 0 && 0 != rpmfilesCompare(files, rpmfiFX(file), ownerFiles, index))
                    conflicts << QString("%1 (%2)").arg(QString::fromUtf8(rpmfiFN(file)), text(owner, RPMTAG_NAME));
                rpmfilesFree(ownerFiles);
            }
            rpmdbFreeIterator(it);
        }
        rpmfiFree(file);
        rpmfilesFree(files);
    }
    headerFree(header);
    rpmtsFree(ts);
    Fclose(fd);
    return conflicts;
}

}  // namespace Rpm
