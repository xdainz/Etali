#!/bin/sh
# Installs the latest etali release:
#   curl -fsSL https://raw.githubusercontent.com/xdainz/Etali/main/install.sh | sh
# Installs to ~/.local/bin, or to $INSTALL_DIR if set.
set -eu

REPO="xdainz/Etali"
# minisign key the release binaries are signed with (checked if minisign is installed)
PUBKEY="RWSxOeW8+qSen2qjsMZ0NXdG0tIvzPWy5BsNyoY14RyJBY/T86fAa+n2"

error() {
    echo "error: $*" >&2
    exit 1
}

download() { # url, output file, [quiet]
    if command -v curl >/dev/null 2>&1; then
        progress=--progress-bar
        [ -n "${3:-}" ] && progress=-s
        curl --proto '=https' --tlsv1.2 -fL "$progress" -o "$2" "$1"
    elif command -v wget >/dev/null 2>&1; then
        # BusyBox and old GNU wget lack these flags (the URLs are https anyway)
        help=$(wget --help 2>&1 || true)
        flags=-q
        case "$help" in *--https-only*) flags="$flags --https-only" ;; esac
        case "$help" in *--show-progress*) [ -n "${3:-}" ] || flags="$flags --show-progress" ;; esac
        # shellcheck disable=SC2086 # $flags is split on purpose
        wget $flags -O "$2" "$1"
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
    sums="$tmp.sums"
    sig="$tmp.minisig"
    trap 'rm -f "$tmp" "$sums" "$sig"' EXIT INT TERM

    echo "Downloading $asset..."
    download "https://github.com/$REPO/releases/latest/download/$asset" "$tmp" || error "download failed"

    # older releases have no SHA256SUMS
    if download "https://github.com/$REPO/releases/latest/download/SHA256SUMS" "$sums" quiet 2>/dev/null; then
        if command -v sha256sum >/dev/null 2>&1; then
            actual=$(sha256sum "$tmp")
        else
            actual=$(shasum -a 256 "$tmp")
        fi
        expected=$(awk -v f="$asset" '$2 == f || $2 == "*" f { print $1 }' "$sums")
        [ -n "$expected" ] && [ "${actual%% *}" = "$expected" ] || error "checksum mismatch for $asset"
    else
        echo "note: this release has no SHA256SUMS, skipping checksum verification"
    fi

    # older releases have no signatures
    if command -v minisign >/dev/null 2>&1; then
        if download "https://github.com/$REPO/releases/latest/download/$asset.minisig" "$sig" quiet 2>/dev/null; then
            minisign -Vm "$tmp" -x "$sig" -P "$PUBKEY" -q || error "invalid signature for $asset"
        else
            echo "note: this release has no signature, skipping signature verification"
        fi
    fi
    chmod 755 "$tmp"

    version=$("$tmp" --version 2>/dev/null) || error "the downloaded binary doesn't run on this system"
    case "$version" in
        "Etali v"*) ;;
        *) error "the downloaded file isn't etali" ;;
    esac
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
