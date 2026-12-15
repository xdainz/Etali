#!/bin/sh
# Installs the latest etali release:
#   curl -fsSL https://raw.githubusercontent.com/xdainz/Etali/main/install.sh | sh
# Installs to ~/.local/bin, or to $INSTALL_DIR if set.
set -eu

REPO="xdainz/Etali"

error() {
    echo "error: $*" >&2
    exit 1
}

download() { # url, output file
    if command -v curl >/dev/null 2>&1; then
        curl -fL --progress-bar -o "$2" "$1"
    elif command -v wget >/dev/null 2>&1; then
        wget -q --show-progress -O "$2" "$1"
    else
        error "curl or wget is required"
    fi
}

# Everything runs from main, so a partially downloaded script does nothing
main() {
    os=$(uname -s)
    arch=$(uname -m)
    case "$os/$arch" in
        Linux/x86_64 | Linux/amd64) asset=etali-linux-x86_64 ;;
        Darwin/arm64 | Darwin/aarch64) asset=etali-macos-arm64 ;;
        *) error "there is no prebuilt etali for $os $arch, build it from source: https://github.com/$REPO" ;;
    esac

    dir="${INSTALL_DIR:-$HOME/.local/bin}"
    mkdir -p "$dir" || error "can't create $dir"
    [ -w "$dir" ] || error "can't write to $dir (try: curl -fsSL https://raw.githubusercontent.com/$REPO/main/install.sh | sudo INSTALL_DIR=$dir sh)"

    tmp="$dir/.etali.download.$$"
    trap 'rm -f "$tmp"' EXIT INT TERM

    echo "Downloading $asset..."
    download "https://github.com/$REPO/releases/latest/download/$asset" "$tmp" || error "download failed"
    chmod 755 "$tmp"

    version=$("$tmp" --version 2>/dev/null) || error "the downloaded binary doesn't run on this system"
    mv -f "$tmp" "$dir/etali"
    echo "Installed $version to $dir/etali"

    case ":$PATH:" in
        *":$dir:"*)
            found=$(command -v etali || true)
            if [ "$found" != "$dir/etali" ]; then
                echo "note: $found comes first in your PATH, remove it to use this one"
            fi
            ;;
        *)
            echo
            echo "$dir is not in your PATH. Add this line to your shell config (~/.bashrc, ~/.zshrc, ...):"
            echo "  export PATH=\"$dir:\$PATH\""
            ;;
    esac
    echo "Run 'etali --help' to get started, and 'etali --update' to update."
}

main "$@"
