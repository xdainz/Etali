# Etali

A simple CLI tool for the Scryfall API.

## 🚀 Install

### Linux / macOS

```bash
curl -fsSL https://raw.githubusercontent.com/xdainz/Etali/main/install.sh | sh
```

Installs the latest release to `~/.local/bin` (set `INSTALL_DIR` to change it).
Prebuilt binaries are available for Linux x86_64 and macOS Apple Silicon.

### Windows

```powershell
irm https://raw.githubusercontent.com/xdainz/Etali/main/install.ps1 | iex
```

Update later with:

```bash
etali --update
```

Releases are signed with [minisign](https://jedisct1.github.io/minisign/)
([`minisign.pub`](minisign.pub)). `etali --update` only installs signed
releases; the install scripts also check the signature when `minisign` is
installed.

## 🪛 Build

Requires a C++17 compiler, CMake ≥ 3.16, libcurl and jsoncpp.

### Linux / macOS

```bash
# Clone repository
git clone https://github.com/xdainz/Etali.git
cd Etali

# Install dependencies (dnf, apt, pacman, zypper or brew)
make prepare

# Build
make

# Run
./etali

# Help
./etali --help

# Install to ~/.local/bin (or omit PREFIX and use sudo for /usr/local/bin)
make install PREFIX=~/.local
```

### Windows

With [vcpkg](https://vcpkg.io) installed (it builds curl and jsoncpp from `vcpkg.json`):

```powershell
cmake -S . -B build -DCMAKE_TOOLCHAIN_FILE=<vcpkg-root>/scripts/buildsystems/vcpkg.cmake
cmake --build build --config Release
.\build\Release\etali.exe
```

## 📖 Usage

```bash
etali                        # random commander
etali -s "t:goblin c:r"      # search using Scryfall syntax
etali --no-images -s goblin  # text only
```

Cards are drawn as colored boxes. In terminals that support the
[kitty graphics protocol](https://sw.kovidgoyal.net/kitty/graphics-protocol/)
(kitty, Ghostty, WezTerm) the card image is shown next to it. Images are
skipped inside tmux/screen.

Searches with more than 10 results open in `$PAGER` as text (defaults to
`less`; on Windows only when `$PAGER` is set), up to 1750 results. When piped
(`etali -s goblin > goblins.txt`), results are printed as plain text.
