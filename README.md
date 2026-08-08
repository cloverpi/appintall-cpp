# appinstall C++/Qt

GUI installer for portable Linux applications distributed as tarballs or ZIP archives.

## Features

- Extracts `.tar.gz`, `.tgz`, `.tar.xz`, `.txz`, `.tar.zst`, `.tar.bz2`, `.tar`, and `.zip`.
- Detects executable candidates and shows scored list.
- Detects icon candidates, shows thumbnails, and displays large preview.
- User can override name, app ID, executable, icon, and categories before installation.
- Current-user install without root:
  - `~/.local/opt/<app-id>`
  - `~/.local/bin/<app-id>`
  - `~/.local/share/applications/<app-id>.desktop`
- Optional system-wide install through `pkexec`:
  - `/opt/<app-id>`
  - `/usr/local/bin/<app-id>`
  - `/usr/local/share/applications/<app-id>.desktop`

## CachyOS build

```fish
sudo pacman -S --needed base-devel cmake qt6-base unzip polkit
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j(nproc)
```

Run:

```fish
./build/appinstall ~/Downloads/android-studio-quail3-linux.tar.gz
```

Install utility:

```fish
sudo cmake --install build --prefix /usr/local
```

Then:

```fish
appinstall ~/Downloads/android-studio-quail3-linux.tar.gz
```
