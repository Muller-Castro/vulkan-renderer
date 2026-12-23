#!/usr/bin/env bash
# Downloads and installs a prebuilt vulkan-renderer release for Linux (x86_64).
#
# Usage (choose one):
#
#   # Download and run directly
#   curl -fsSL https://raw.githubusercontent.com/Muller-Castro/vulkan-renderer/main/scripts/install.sh | bash
#
#   # Or from a clone of this repository
#   ./scripts/install.sh
#
# Environment variables:
#   VULKAN_RENDERER_REPO         GitHub repository (default: Muller-Castro/vulkan-renderer)
#   VULKAN_RENDERER_VERSION      Release tag to install, e.g. v0.1.0 (default: latest)
#   VULKAN_RENDERER_INSTALL_DIR  Where the binary and its data are installed
#                                (default: ~/.local/share/vulkan-renderer)
#   VULKAN_RENDERER_BIN_DIR      Where the launcher is created (default: ~/.local/bin)
set -euo pipefail

REPO="${VULKAN_RENDERER_REPO:-Muller-Castro/vulkan-renderer}"
VERSION="${VULKAN_RENDERER_VERSION:-latest}"
BIN_DIR="${VULKAN_RENDERER_BIN_DIR:-$HOME/.local/bin}"
INSTALL_DIR="${VULKAN_RENDERER_INSTALL_DIR:-$HOME/.local/share/vulkan-renderer}"
ASSET="vulkan-renderer-linux-x86_64.tar.gz"

for cmd in curl tar sha256sum; do
    if ! command -v "$cmd" >/dev/null 2>&1; then
        echo "error: '$cmd' is required to download and install vulkan-renderer" >&2
        exit 1
    fi
done

if [ "$(uname -s)" != "Linux" ]; then
    echo "error: prebuilt packages are only available for Linux x86_64 (detected $(uname -s))" >&2
    echo "       build from source instead: https://github.com/$REPO#build" >&2
    exit 1
fi
if [ "$(uname -m)" != "x86_64" ]; then
    echo "error: prebuilt packages are only available for Linux x86_64 (detected $(uname -m))" >&2
    echo "       build from source instead: https://github.com/$REPO#build" >&2
    exit 1
fi
if [ "$VERSION" != "latest" ]; then
    case "$VERSION" in
        *[!A-Za-z0-9._-]*)
            echo "error: invalid VULKAN_RENDERER_VERSION '$VERSION'" >&2
            exit 1
            ;;
    esac
    BASE_URL="https://github.com/$REPO/releases/download/$VERSION"
else
    BASE_URL="https://github.com/$REPO/releases/latest/download"
fi

TMP_DIR="$(mktemp -d)"
trap 'rm -rf "$TMP_DIR"' EXIT

echo "Downloading vulkan-renderer ($VERSION) from $REPO ..."
if ! curl -fsSL "$BASE_URL/$ASSET" -o "$TMP_DIR/$ASSET" ||
    ! curl -fsSL "$BASE_URL/SHA256SUMS" -o "$TMP_DIR/SHA256SUMS"; then
    echo "error: failed to download the release from $BASE_URL" >&2
    echo "       check that the repository name is correct and a release exists" >&2
    exit 1
fi

echo "Verifying checksum ..."
if ! grep -F "  $ASSET" "$TMP_DIR/SHA256SUMS" > "$TMP_DIR/$ASSET.sha256"; then
    echo "error: no checksum entry for $ASSET in SHA256SUMS" >&2
    exit 1
fi
(cd "$TMP_DIR" && sha256sum -c "$ASSET.sha256")

mkdir -p "$INSTALL_DIR" "$BIN_DIR"
tar -xzf "$TMP_DIR/$ASSET" -C "$INSTALL_DIR"
chmod +x "$INSTALL_DIR/vulkan_renderer"
ln -sf "$INSTALL_DIR/vulkan_renderer" "$BIN_DIR/vulkan-renderer"

echo
echo "Installed vulkan-renderer to $INSTALL_DIR"
echo "Launcher: $BIN_DIR/vulkan-renderer"
if [ "$BIN_DIR" = "$INSTALL_DIR" ]; then
    echo "Run: $INSTALL_DIR/vulkan-renderer --help"
else
    case ":$PATH:" in
        *":$BIN_DIR:"*) ;;
        *) echo "Note: add $BIN_DIR to your PATH to run 'vulkan-renderer' directly." ;;
    esac
    echo "Run: vulkan-renderer --help"
fi
