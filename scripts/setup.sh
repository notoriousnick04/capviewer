#!/usr/bin/env bash
# Install or uninstall capviewer for the current user (or system-wide).
#
#   ./scripts/setup.sh install   [--system] [--rebuild]
#   ./scripts/setup.sh uninstall [--system] [--purge-config]
#
# The default install is per-user and needs no sudo: the binary goes to
# ~/.local/bin and a launcher to ~/.local/share/applications.
# --system targets /usr/local and /usr/share instead (run it with sudo).
#
# System build dependencies are never installed by this script; it only
# checks for them and says what is missing.

set -euo pipefail

REPO_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BINARY="$REPO_DIR/build/capviewer"

SYSTEM=0
REBUILD=0
PURGE_CONFIG=0
ACTION=""

usage() {
    sed -n '2,12p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'
    exit "${1:-0}"
}

for arg in "$@"; do
    case "$arg" in
        install|uninstall) ACTION="$arg" ;;
        --system)          SYSTEM=1 ;;
        --rebuild)         REBUILD=1 ;;
        --purge-config)    PURGE_CONFIG=1 ;;
        -h|--help)         usage 0 ;;
        *) echo "setup: unknown argument: $arg" >&2; usage 1 ;;
    esac
done
[ -n "$ACTION" ] || usage 1

if [ "$SYSTEM" -eq 1 ]; then
    if [ "$(id -u)" -ne 0 ]; then
        echo "setup: --system writes to /usr/local and /usr/share; re-run with sudo." >&2
        exit 1
    fi
    BIN_DIR="/usr/local/bin"
    APPS_DIR="/usr/share/applications"
    ICON_ROOT="/usr/share/icons/hicolor"
    CONFIG_DIR="${XDG_CONFIG_HOME:-/root/.config}/capviewer"
else
    BIN_DIR="$HOME/.local/bin"
    APPS_DIR="${XDG_DATA_HOME:-$HOME/.local/share}/applications"
    ICON_ROOT="${XDG_DATA_HOME:-$HOME/.local/share}/icons/hicolor"
    CONFIG_DIR="${XDG_CONFIG_HOME:-$HOME/.config}/capviewer"
fi
INSTALLED_BIN="$BIN_DIR/capviewer"
DESKTOP_FILE="$APPS_DIR/capviewer.desktop"
ICON_FILES=(
    "$ICON_ROOT/scalable/apps/capviewer.svg"
    "$ICON_ROOT/256x256/apps/capviewer.png"
    "$ICON_ROOT/48x48/apps/capviewer.png"
)

missing=()
check_tool()  { command -v "$1" >/dev/null 2>&1 || missing+=("$1"); }
check_pkg()   {
    pkg-config --exists "$1" 2>/dev/null || missing+=("${2:-$1} (pkg-config)")
}

check_build_deps() {
    check_tool cmake
    check_tool c++
    check_tool pkg-config
    check_tool wayland-scanner
    check_pkg wayland-client
    check_pkg wayland-protocols
    check_pkg alsa "alsa (libasound)"
    if ! ldconfig -p 2>/dev/null | grep -q 'libGLESv2'; then
        missing+=("libGLESv2 (EGL/GLESv2)")
    fi
    if [ "${#missing[@]}" -gt 0 ]; then
        echo "setup: missing build dependencies:" >&2
        printf '  - %s\n' "${missing[@]}" >&2
        echo "Install them with your distro's package manager and retry." >&2
        exit 1
    fi
}

build_if_needed() {
    if [ "$REBUILD" -eq 0 ] && [ -x "$BINARY" ]; then
        return
    fi
    check_build_deps
    echo "setup: building capviewer (Release)..."
    cmake -S "$REPO_DIR" -B "$REPO_DIR/build" -DCMAKE_BUILD_TYPE=Release
    cmake --build "$REPO_DIR/build" -j"$(nproc)"
}

write_desktop_entry() {
    mkdir -p "$APPS_DIR"
    cat > "$DESKTOP_FILE" <<EOF
[Desktop Entry]
Type=Application
Name=CapViewer
Comment=Low-latency capture card viewer
Exec=$INSTALLED_BIN
Icon=capviewer
Terminal=false
Categories=AudioVideo;Video;Game;
StartupNotify=false
EOF
}

install_icons() {
    local src="$REPO_DIR/assets/icons"
    mkdir -p "$ICON_ROOT/scalable/apps" "$ICON_ROOT/256x256/apps" \
             "$ICON_ROOT/48x48/apps"
    install -m 644 "$src/capviewer.svg" "$ICON_ROOT/scalable/apps/capviewer.svg"
    install -m 644 "$src/capviewer-256.png" "$ICON_ROOT/256x256/apps/capviewer.png"
    install -m 644 "$src/capviewer-48.png" "$ICON_ROOT/48x48/apps/capviewer.png"
    if command -v gtk-update-icon-cache >/dev/null 2>&1; then
        gtk-update-icon-cache -f -t "$ICON_ROOT" >/dev/null 2>&1 || true
    fi
}

refresh_desktop_db() {
    if command -v update-desktop-database >/dev/null 2>&1; then
        update-desktop-database "$APPS_DIR" >/dev/null 2>&1 || true
    fi
}

do_install() {
    build_if_needed
    mkdir -p "$BIN_DIR"
    install -m 755 "$BINARY" "$INSTALLED_BIN"
    install_icons
    write_desktop_entry
    refresh_desktop_db
    echo "setup: installed $INSTALLED_BIN"
    echo "setup: launcher  $DESKTOP_FILE"
}

do_uninstall() {
    local removed=0
    for f in "$INSTALLED_BIN" "$DESKTOP_FILE" "${ICON_FILES[@]}"; do
        if [ -e "$f" ]; then
            rm -f "$f"
            echo "setup: removed $f"
            removed=1
        fi
    done
    [ "$removed" -eq 1 ] || echo "setup: nothing to remove"
    if command -v gtk-update-icon-cache >/dev/null 2>&1; then
        gtk-update-icon-cache -f -t "$ICON_ROOT" >/dev/null 2>&1 || true
    fi
    refresh_desktop_db
    if [ "$PURGE_CONFIG" -eq 1 ] && [ -d "$CONFIG_DIR" ]; then
        rm -rf "$CONFIG_DIR"
        echo "setup: removed $CONFIG_DIR"
    elif [ -d "$CONFIG_DIR" ]; then
        echo "setup: kept $CONFIG_DIR (use --purge-config to delete it)"
    fi
}

case "$ACTION" in
    install)   do_install ;;
    uninstall) do_uninstall ;;
esac
