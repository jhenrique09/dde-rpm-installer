#!/bin/bash
# SPDX-FileCopyrightText: 2026 The dde-rpm-installer contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Builds the packages the tests install or read:  make-fixtures.sh DIRECTORY
# Needs rpm-build, rpm-sign, gnupg2, python3 and a C compiler.

set -eu
out=$(mkdir -p "$1" && cd "$1" && pwd)
top=$(mktemp -d)
trap 'gpgconf --homedir "$top/gnupg" --kill all 2>/dev/null || true; rm -rf "$top"' EXIT
mkdir -p "$top/specs"

# package NAME VERSION ARCH [HEADER LINES] [SECTIONS] [EXTRA INSTALL COMMANDS] [EXTRA FILES]
package() {
    cat > "$top/specs/$1-$2.spec" <<SPEC
%global debug_package %{nil}
Name: $1
Version: $2
Release: 1
Summary: Test package $1
License: MIT
Vendor: Test
BuildArch: $3
AutoReqProv: no
${4:-}
%description
A package for the tests of dde-rpm-installer.
It does nothing.
%install
mkdir -p %{buildroot}/usr/share/rit
echo "$1 $2" > %{buildroot}/usr/share/rit/$1
${6:-}
${5:-}
%files
/usr/share/rit/$1
${7:-}
SPEC
}

native=$(uname -m)
[ "$native" = aarch64 ] && foreign=x86_64 || foreign=aarch64

package rit-base 1 noarch "" $'%post\necho "text of the script"'
package rit-base 2 noarch
package rit-epoch 1 noarch "Epoch: 3"
package rit-needs-base 1 noarch "Requires: rit-base >= 2"
package rit-needs-repo 1 noarch "Requires: cowsay"
package rit-needs-big 1 noarch "Requires: libreoffice-core"
package rit-needs-missing 1 noarch "Requires: rit-does-not-exist"
package rit-conflicts 1 noarch "Conflicts: rit-base"
package rit-obsoletes 1 noarch "Obsoletes: rit-base < 9"
package rit-against-sudo 1 noarch "Conflicts: sudo"
package rit-same-file 1 noarch "" "" "echo other > %{buildroot}/usr/share/rit/rit-base" "/usr/share/rit/rit-base"
package rit-pre-fails 1 noarch "" $'%pre\nexit 1'
package rit-post-fails 1 noarch "" $'%post\nexit 1'
package rit-slow 1 noarch "" $'%post\nsleep 5'
package rit-repository 1 noarch "" "" \
    'mkdir -p %{buildroot}/etc/yum.repos.d; printf "[rit]\nname=rit\nbaseurl=file:///nowhere\nenabled=0\n" > %{buildroot}/etc/yum.repos.d/rit.repo' \
    "/etc/yum.repos.d/rit.repo"
package rit-foreign 1 "$foreign"
package rit-pages 1 "$native" "" "" \
    'echo "int main(void){return 0;}" > m.c
mkdir -p %{buildroot}/usr/bin
cc -Wl,-z,max-page-size=4096 -Wl,-z,common-page-size=4096 -o %{buildroot}/usr/bin/rit-4k m.c
cc -Wl,-z,max-page-size=65536 -o %{buildroot}/usr/bin/rit-64k m.c' \
    $'/usr/bin/rit-4k\n/usr/bin/rit-64k'

build() {
    local spec=$1 target
    target=$(sed -n 's/^BuildArch: //p' "$spec")
    sed -i '/^BuildArch: [^n]/d' "$spec"
    rpmbuild -bb --quiet --target "$target" --define "_topdir $top/$(basename "$spec")" \
        --define "_rpmdir $out" --define '_rpmfilename %{NAME}-%{VERSION}-%{RELEASE}.%{ARCH}.rpm' \
        --define '__strip /bin/true' --define '__brp_mangle_shebangs %{nil}' "$spec" > "$spec.log" 2>&1 \
        || { cat "$spec.log" >&2; return 1; }
}
export -f build; export top out
printf '%s\0' "$top"/specs/*.spec | xargs -0 -P6 -I{} bash -c 'build {}'
rpmbuild -bs --quiet --define "_topdir $top/src" --define "_srcrpmdir $out" "$top/specs/rit-base-1.spec"

# signed twice: by the key in key.asc, for the tests to import, and by one that is never imported
export GNUPGHOME=$top/gnupg
mkdir -m 700 "$GNUPGHOME"
for user in known unknown; do
    gpg --batch --quiet --passphrase '' --quick-gen-key "rit $user <$user@example.org>" rsa2048 sign never 2>/dev/null
    mkdir -p "$out/$user"
    cp "$out/rit-base-1-1.noarch.rpm" "$out/$user/"
    rpmsign --define "_gpg_name <$user@example.org>" --define '_openpgp_sign gpg' --addsign "$out/$user/rit-base-1-1.noarch.rpm" >/dev/null
done
# in angle brackets: without them "unknown" matches too
gpg --armor --export "<known@example.org>" > "$out/key.asc"

# the signature of another package
python3 -I "$(dirname "$0")/forge-signature.py" "$out/rit-base-2-1.noarch.rpm" "$out/known/rit-base-1-1.noarch.rpm" "$out/forged.rpm"

# one byte of the payload changed, half a file, and something else with the name of a package
cp "$out/rit-base-1-1.noarch.rpm" "$out/damaged.rpm"
size=$(stat -c %s "$out/damaged.rpm")
printf '\xff\x00\xff' | dd of="$out/damaged.rpm" bs=1 seek=$((size - 20)) conv=notrunc status=none
head -c $((size / 2)) "$out/rit-base-1-1.noarch.rpm" > "$out/truncated.rpm"
echo "not a package" > "$out/text.rpm"
