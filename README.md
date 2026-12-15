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
powershell -c "irm https://raw.githubusercontent.com/xdainz/Etali/main/install.ps1 | iex"
```

Update later with:

```bash
etali --update
```

### AUR

```bash
# Use yay or your choice of AUR helper
yay -S etali
```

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
`less`, or `more` on Windows). When piped (`etali -s goblin > goblins.txt`),
results are printed as plain text.

## 📦 Releasing

1. Bump the version in `CMakeLists.txt` (`project(etali VERSION x.y.z ...)`) and commit.
2. Tag and push: `git tag -a vx.y.z -m "version x.y.z" && git push origin vx.y.z`

The [release workflow](.github/workflows/release.yml) builds the binaries and
publishes the GitHub release, after which `etali --update` picks it up.
