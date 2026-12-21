# Building PSARCinator

Everything needs a C11/C++17 compiler, CMake 3.16 or newer, zlib and liblzma (xz). The GUI also needs
Qt 6 (Widgets). Python 3 is only used by the tests. Two CMake options matter:

- `-DPSARC_BUILD_GUI=ON` builds `psarcinator-gui` (off by default, so a plain build is library + CLI + tests).
- `-DPSARC_BUILD_TESTS=ON/OFF` the tests are on by default, but off on Windows: they use POSIX-only calls
  (`mkdtemp`, `setenv`, symlinks) and do not compile there yet.

After any build, run the tests with `ctest --test-dir build --output-on-failure`
(set `QT_QPA_PLATFORM=offscreen` when there is no display).

## Windows

### MSYS2 / MinGW (UCRT64 shell)

To start first install [Scoop](https://scoop.sh) or [Chocolatey](https://chocolatey.org) then install the `msys2` package

`scoop install msys2` or `choco install msys2`

then run the UCRT64 shell and run the following

```sh
pacman -S --needed mingw-w64-ucrt-x86_64-{toolchain,cmake,ninja,zlib,xz,qt6-base,python}
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DPSARC_BUILD_GUI=ON
cmake --build build
./build/cli/psarcinator.exe --help
```

### Visual Studio 2022 + vcpkg + Qt

```powershell
git clone https://github.com/microsoft/vcpkg C:\vcpkg
C:\vcpkg\bootstrap-vcpkg.bat
C:\vcpkg\vcpkg install zlib:x64-windows liblzma:x64-windows
# Qt 6: the online installer from qt.io, or aqtinstall:
py -m pip install aqtinstall
py -m aqt install-qt windows desktop 6.7.2 win64_msvc2019_64 -O C:\Qt
cmake -S . -B build -DCMAKE_TOOLCHAIN_FILE=C:\vcpkg\scripts\buildsystems\vcpkg.cmake `
      -DCMAKE_PREFIX_PATH=C:\Qt\6.7.2\msvc2019_64 -DPSARC_BUILD_GUI=ON
cmake --build build --config Release
build\cli\Release\psarcinator.exe --help
```

To run the GUI on another PC, copy `build\gui\Release\psarcinator-gui.exe` to a folder and run
`C:\Qt\6.7.2\msvc2019_64\bin\windeployqt.exe --release psarcinator-gui.exe` there; it adds the Qt DLLs.
Also copy `zlib1.dll` and `liblzma.dll` from `C:\vcpkg\installed\x64-windows\bin`.

## macOS

```sh
brew install cmake ninja xz qt@6 python
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DPSARC_BUILD_GUI=ON \
      -DCMAKE_PREFIX_PATH="$(brew --prefix qt@6)"
cmake --build build
QT_QPA_PLATFORM=offscreen ctest --test-dir build --output-on-failure
```

## FreeBSD

```sh
pkg install cmake ninja python3 xz qt6-base
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DPSARC_BUILD_GUI=ON
cmake --build build
QT_QPA_PLATFORM=offscreen ctest --test-dir build --output-on-failure
```

zlib is part of the base system. Drop `qt6-base` and `-DPSARC_BUILD_GUI=ON` for a CLI-only build.
OpenBSD and NetBSD: install the same packages from their package managers (the names differ slightly).

## Debian / Ubuntu

```sh
sudo apt install build-essential cmake ninja-build zlib1g-dev liblzma-dev qt6-base-dev python3
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DPSARC_BUILD_GUI=ON
cmake --build build
QT_QPA_PLATFORM=offscreen ctest --test-dir build --output-on-failure
```

## Arch Linux

```sh
sudo pacman -S --needed base-devel cmake ninja zlib xz qt6-base python
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DPSARC_BUILD_GUI=ON
cmake --build build
QT_QPA_PLATFORM=offscreen ctest --test-dir build --output-on-failure
```

## Red Hat family (Fedora, RHEL, Rocky, Alma)

```sh
sudo dnf install gcc gcc-c++ cmake ninja-build zlib-devel xz-devel qt6-qtbase-devel python3
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DPSARC_BUILD_GUI=ON
cmake --build build
QT_QPA_PLATFORM=offscreen ctest --test-dir build --output-on-failure
```

On RHEL and its clones, enable the CodeReady Builder / CRB repository first for `qt6-qtbase-devel`.

## openSUSE

```sh
sudo zypper install gcc gcc-c++ cmake ninja zlib-devel xz-devel qt6-base-devel python3
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DPSARC_BUILD_GUI=ON
cmake --build build
QT_QPA_PLATFORM=offscreen ctest --test-dir build --output-on-failure
```

## Gentoo

```sh
sudo emerge --ask dev-build/cmake dev-build/ninja sys-libs/zlib app-arch/xz-utils dev-qt/qtbase dev-lang/python
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DPSARC_BUILD_GUI=ON
cmake --build build
QT_QPA_PLATFORM=offscreen ctest --test-dir build --output-on-failure
```

`dev-qt/qtbase` needs the `widgets` and `gui` USE flags (add `X` and/or `wayland` for your display server):
`echo "dev-qt/qtbase widgets gui X" | sudo tee /etc/portage/package.use/psarcinator`.
Older trees call the CMake package `dev-util/cmake` and Ninja `dev-util/ninja`.

## Install

`cmake --install build --prefix /usr/local` installs the library, the CLI and, if built, the GUI.
