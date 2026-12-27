# DDE RPM Installer

Opens `.rpm` files with a double click on the Deepin desktop (DDE) of Fedora: shows what the package is and who signed it, installs, updates or removes it, and takes several packages at once.

It is a fork of [deepin-deb-installer](https://github.com/linuxdeepin/deepin-deb-installer) 6.5.56. The interface is the one from Deepin; everything that dealt with `.deb` packages was replaced. It was made for the [Aurora Fedora Remix](https://github.com/jhenrique09/aurora-silicon-dde) on Apple Silicon and is not affiliated with Deepin or Fedora.

## What it does

- Reads the files with `librpm`, without privileges: name, version, description, licence, signature and architecture.
- Installs through `dnf5daemon-server`, the package service of Fedora, over D-Bus. Dependencies come from the enabled repositories and the operation is in the history of `dnf`. The password is asked by polkit; the program itself never runs as root.
- Shows the other packages that will be installed, updated or removed, and waits for a confirmation, before changing anything.
- Asks for a confirmation when the package is not signed, or is signed with a key that the system does not know.
- Offers the version of the repositories when they have the same version or a newer one.
- Refuses source packages and packages for another architecture, and says why.

And, for the Remix:

- warns when the file replaces a package built for Aurora or by the DDE Copr;
- warns when a program was not built for the 16 KB memory pages of the Apple Silicon kernel;
- tells when a package adds a repository, and when the computer should be restarted.

## Building

On Fedora:

```shell
sudo dnf install cmake ninja-build gcc-c++ 'pkgconfig(rpm)' qt6-qtbase-devel qt6-qtsvg-devel \
    qt6-qttools-devel dtk6core-devel dtk6gui-devel dtk6widget-devel
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_INSTALL_PREFIX=/usr
cmake --build build
sudo cmake --install build
```

`dnf5daemon-server` has to be installed to run it.

## Tests

`ctest --test-dir build` builds a set of small packages with `rpmbuild` and runs the unit tests on them. It needs `rpm-build`, `rpm-sign`, `gnupg2` and `python3`, but neither root nor the package service.

The installation itself is tested by hand, in a container that can be thrown away. `build/tests/backend-cli` does the same as the interface from a terminal, and `tests/make-fixtures.sh DIR` creates the packages: conflicts, missing dependencies, scripts that fail, damaged files, and so on. **Do not run it on a system you care about.**

## Code

| Directory | What is there |
|---|---|
| `src/deb-installer/rpm` | Reading packages, their origin, and the warnings about them |
| `src/deb-installer/backend` | `Dnf5Backend`, the only class that talks to `dnf5daemon-server` |
| `src/deb-installer/model` | `RpmListModel`: the list of files and the steps of an operation |
| `src/deb-installer/view` | The interface |

The directory `src/deb-installer` and the files of the interface keep the names they have in Deepin, so that changes made there can still be compared and brought here. The branch `master` follows Deepin; the work is in `rpm`.

### Known limits

- The packages that will be installed are shown after the password, not before: the service requires the authorization to add a local file to a transaction.
- With dnf5 5.4, the service only answers a cancel after the transaction ends. So the download is a step of its own, which can be abandoned: the service finishes it in the background and keeps the files in its cache. Once packages start to be installed, there is no cancel.
- `.uab` and `.ddim` files are not supported.

## License

[GPL-3.0-or-later](LICENSE), like the original. The icons and translations come from Deepin and are LGPL-3.0-or-later.
