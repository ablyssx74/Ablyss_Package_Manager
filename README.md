# Ablyss Package Manager

Installs and updates ablyssx74's own apps on Haiku, Renku, Arch Linux / CachyOS and Vitruvian, and shows what changed before an update. Installed apps can be opened and uninstalled from it. On Haiku, when old package copies left in the system make an
installation fail, it says so and offers to move them out of the way.

It lists the apps in `catalog.json` that run on the system it is on. For each one it looks at the releases of the app's
GitHub repository for a package for that system, compares it with the installed version, and installs it after checking
the download against the SHA-256 that GitHub gives.

Linux has a Qt 6 window, Haiku a window made with its own kits; both use the same code underneath (`src/core`).
Releases carry a package for each: `ablyss_package_manager` for Haiku (64 and 32 bit), `ablyss_package_manager-git` for Arch Linux / CachyOS.

## Linux

    cmake -B build && cmake --build build
    build/ablyss_package_manager           # the window
    build/ablyss_package_manager --list    # the same, as text

Needs Qt 6, libcurl and OpenSSL. As a package: `cd linux && makepkg -si`.

## Haiku

    make -f Makefile.haiku            # build/Ablyss_Package_Manager
    make -f Makefile.haiku package    # build/ablyss_package_manager-<version>-1-<arch>.hpkg

Needs `curl_devel` and `openssl3_devel`.

## Vitruvian

    make -f Makefile.vitruvian            # build-vitruvian/Ablyss_Package_Manager
    make -f Makefile.vitruvian package    # build-vitruvian/ablyss-package-manager_<version>-1_amd64.deb

It is the Haiku window on Vitruvian's kits, installing with `pkexec apt-get`. The package depends on the exact `vos`
version it was built on. Needs `libcurl4-openssl-dev` and `libssl-dev`.

## What a release needs to show up

A file named like a package, attached to a release that is not a draft or pre-release:

| System | File name |
|---|---|
| Arch / CachyOS | `<package>-<version>-<release>-x86_64.pkg.tar.zst` |
| Haiku | `<package>-<version>-<release>-x86_64.hpkg` or `-x86_gcc2.hpkg` |
| Vitruvian | `<package>_<version>-<release>_amd64.deb` or `<package>_<version>_all.deb` |

On Vitruvian a package built for one Debian release is told from the others by the release's codename before the suffix: `<package>_<version>-<release>_amd64.forky.deb`. Such a file is only offered on that release, and goes before the untagged one there. `"releases": ["trixie"]` in a target says which releases the untagged file is built for (without it, any).

Linux packages should be built for any x86-64 processor (not with `-march=native`).

## The icon

`art/makeicon.py art/Person.hvif art` draws it: `ablyss_package_manager.hvif` for Haiku, and `ablyss_package_manager.svg` made from that. The person is
Haiku's Person icon; the box and the penguin are drawn by the script.

## The catalog

Each entry names the app, gives one line (`description`) and a few sentences (`about`, which a target may replace with its
own) on what it is and does, its repository (one of ablyssx74's; others are ignored) and its package name per system:

    {"id": "cricket", "name": "Cricket", "description": "Multi-server IRC client", "repo": "ablyssx74/cricket",
     "targets": {"arch": {"package": "cricket-irc-git"}, "haiku": {"package": "cricket"}}}

`"arches": ["x86_64"]` in a target keeps an app off 32 bit systems, and `"noopen": true` leaves its Open button off. `"unversioned": true` says that the installed version is not the release's (the NVIDIA driver is named by NVIDIA's number, the release is the setup program): the two are not compared, so it is never "newer than released" or offered as an update. A `"renku"` target is
used on RenkuOS instead of `"haiku"`, and `"renku_builtin": <revision>` keeps a `"haiku"` target off RenkuOS of that revision or newer.

## License

MIT. See [LICENSE](LICENSE).
