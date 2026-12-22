#!/usr/bin/env bash

#  6502caEd Installer Builder
#  Part of 6502caEd cross compiler suite
#  MJD 2026

# build_Installers.sh — build and package 6502caEd
#
# Options:
#    [1]  GTK editor   — AppImage  (graphical, no install needed)"
#    [2]  TUI editor   — .deb      (terminal, installs system-wide)"
#    [3]  GTK + TUI    — AppImage + .deb"
#    [4]  GTK editor   — .deb      (graphical, installs system-wide)"
#    [5]  GTK + TUI    — .deb + .deb"
#    [6]  CLI assembler — .deb     (command-line only)"
#    [7]  All          — AppImage + .deb (GTK) + .deb (TUI) + .deb (CLI)  [default]"
#    [8]  Quit"
#
# Usage: ./build_Installers.sh [--yes] [--version X.Y.Z] [--list]

set -euo pipefail

SRC_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
INSTALLER_DIR="${SRC_DIR}/installers"
BUILD_DIR="${SRC_DIR}/out/build/linux-gcc-release-installer"
LOG="${INSTALLER_DIR}/installer-build.log"
AUTO_YES=0
CHOICE=""

# ---------------------------------------------------------------------------
# Read versions from versions.txt
# Rules: blank lines ignored, # comments ignored, all whitespace/CR stripped
# ---------------------------------------------------------------------------
read_ver() {
    local key="$1" file="${SRC_DIR}/versions.txt" value="" count=0 line
    [[ -f "$file" ]] || { echo "[!] Missing $file" >&2; return 1; }
    while IFS= read -r line || [[ -n "$line" ]]; do
        line="${line#$'\xEF\xBB\xBF'}"
        line="${line%%#*}"
        line="${line//[$' \t\r']/}"
        [[ "$line" == "${key}="* ]] || continue
        value="${line#*=}"
        count=$((count + 1))
    done < "$file"
    [[ $count -eq 1 && -n "$value" ]] || {
        echo "[!] Expected exactly one nonempty $key entry in $file" >&2; return 1;
    }
    printf '%s\n' "$value"
}

validate_version() {
    local value="$1" part
    [[ "$value" =~ ^[0-9]+(\.[0-9]+){0,3}$ ]] || {
        echo "[!] Invalid version '$value': use 1-4 numeric components." >&2; return 1;
    }
    local parts
    IFS=. read -ra parts <<< "$value"
    for part in "${parts[@]}"; do
        [[ ${#part} -le 5 ]] && (( 10#$part <= 65535 )) || {
            echo "[!] Version components must be 0..65535: $value" >&2; return 1;
        }
    done
}

VERSION_OVERRIDE=""
LIST_ONLY=0
while [[ $# -gt 0 ]]; do
    case "$1" in
        --version)
            [[ $# -ge 2 && -n "$2" ]] || { echo '[!] --version requires a value.' >&2; exit 1; }
            VERSION_OVERRIDE="$2"; shift ;;
        --yes|-y) AUTO_YES=1 ;;
        --choice)
            [[ $# -ge 2 && -n "$2" ]] || { echo '[!] --choice requires a value.' >&2; exit 1; }
            CHOICE="$2"; shift ;;
        --list) LIST_ONLY=1 ;;
        --help|-h)
            echo "Usage: $0 [--version X.Y.Z] [--yes] [--choice 1..8] [--list]"
            echo '--list previews output filenames without building or installing anything.'
            exit 0 ;;
        *) echo "[!] Unknown argument: $1" >&2; exit 1 ;;
    esac
    shift
done
if [[ -n "$VERSION_OVERRIDE" ]]; then
    VER_CLI="$VERSION_OVERRIDE"; VER_TUI="$VERSION_OVERRIDE"; VER_GTK="$VERSION_OVERRIDE"
else
    VER_CLI="$(read_ver cli)"; VER_TUI="$(read_ver tui)"; VER_GTK="$(read_ver gtk)"
fi
for _version in "$VER_CLI" "$VER_TUI" "$VER_GTK"; do validate_version "$_version"; done
[[ "$(uname -s)" == Linux ]] || { echo '[!] This is a native Linux packaging script.' >&2; exit 1; }
command -v dpkg >/dev/null || { echo '[!] dpkg is required for Linux packaging.' >&2; exit 1; }
PKG_ARCH="$(dpkg --print-architecture)"
case "$PKG_ARCH" in
    amd64) APPIMAGE_ARCH=x86_64 ;;
    arm64) APPIMAGE_ARCH=aarch64 ;;
    i386) APPIMAGE_ARCH=i686 ;;
    armhf) APPIMAGE_ARCH=armhf ;;
    *) echo "[!] Unsupported native build architecture: $PKG_ARCH" >&2; exit 1 ;;
esac
DEB_NAME="6502caEd-${VER_TUI}-linux-${PKG_ARCH}-TUI.deb"
GTK_DEB_NAME="6502caEd-${VER_GTK}-linux-${PKG_ARCH}-GTK.deb"
CLI_DEB_NAME="6502caEd-${VER_CLI}-linux-${PKG_ARCH}-CLI.deb"
APPIMAGE_NAME="6502caEd-${VER_GTK}-linux-${APPIMAGE_ARCH}-GTK.AppImage"
if [[ $LIST_ONLY -eq 1 ]]; then
    [[ "$PKG_ARCH" != amd64 ]] || printf '%s\n' "$APPIMAGE_NAME"
    printf '%s\n' "$GTK_DEB_NAME" "$DEB_NAME" "$CLI_DEB_NAME"
    exit 0
fi

# ---------------------------------------------------------------------------
# Banner
# ---------------------------------------------------------------------------
echo ""
echo "╔══════════════════════════════════════════════╗"
echo "║              6502caEd Installer              ║"
echo "╚══════════════════════════════════════════════╝"
echo ""
echo "  What would you like to build/install?"
echo ""
echo "    [1]  GTK editor    — AppImage  (graphical, no install needed)"
echo "    [2]  TUI editor    — .deb      (terminal, installs system-wide)"
echo "    [3]  GTK + TUI     — AppImage + .deb"
echo "    [4]  GTK editor    — .deb      (graphical, installs system-wide)"
echo "    [5]  GTK + TUI     — .deb + .deb"
echo "    [6]  CLI assembler — .deb     (command-line only)"
echo "    [7]  All           — GTK (AppImage + .deb) + TUI (.deb) + CLI (.deb)  [default]"
echo "    [8]  Quit"
echo ""

if [[ -z "${CHOICE}" ]]; then
    read -rp "  Your choice [1-8] (default=7): " CHOICE
    CHOICE="${CHOICE:-7}"
fi

case "${CHOICE}" in
    1) BUILD_GTK=1; BUILD_TUI=0; BUILD_GTK_DEB=0; BUILD_CLI_DEB=0 ;;
    2) BUILD_GTK=0; BUILD_TUI=1; BUILD_GTK_DEB=0; BUILD_CLI_DEB=0 ;;
    3) BUILD_GTK=1; BUILD_TUI=1; BUILD_GTK_DEB=0; BUILD_CLI_DEB=0 ;;
    4) BUILD_GTK=0; BUILD_TUI=0; BUILD_GTK_DEB=1; BUILD_CLI_DEB=0 ;;
    5) BUILD_GTK=0; BUILD_TUI=1; BUILD_GTK_DEB=1; BUILD_CLI_DEB=0 ;;
    6) BUILD_GTK=0; BUILD_TUI=0; BUILD_GTK_DEB=0; BUILD_CLI_DEB=1 ;;
    7) BUILD_GTK=1; BUILD_TUI=1; BUILD_GTK_DEB=1; BUILD_CLI_DEB=1 ;;
    8) echo "  Bye."; exit 0 ;;
    *) echo "[!] Invalid choice."; exit 1 ;;
esac

echo ""
echo "  ┌─────────────────────────────────────────┐"
echo "  │  Build plan                             │"
echo "  ├─────────────────────────────────────────┤"
[[ ${BUILD_GTK} -eq 1 ]] && \
printf  "  │  GTK  : %-31s│\n" "AppImage → installers/"
[[ ${BUILD_GTK_DEB} -eq 1 ]] && \
printf  "  │  GTK  : %-31s│\n" ".deb     → installers/"
[[ ${BUILD_TUI} -eq 1 ]] && \
printf  "  │  TUI: %-31s│\n" ".deb     → installers/"
[[ ${BUILD_CLI_DEB} -eq 1 ]] && \
printf  "  │  CLI  : %-31s│\n" ".deb     → installers/"
printf "  CLI=%s  TUI=%s  GTK=%s\n" "$VER_CLI" "$VER_TUI" "$VER_GTK"
echo "  └─────────────────────────────────────────┘"
echo ""

if [[ ${AUTO_YES} -eq 0 ]]; then
    read -rp "  Proceed? [Y/n]: " _c
    case "${_c}" in [nN]*) echo "  Aborted."; exit 0 ;; esac
fi

echo ""
echo "Calling help builder script"
if [[ ${BUILD_GTK} -eq 1 && "$PKG_ARCH" != amd64 ]]; then
    echo "[!] This script's AppImage toolchain currently supports x86_64 only. Debian packages can use $PKG_ARCH." >&2
    exit 1
fi
(cd "${SRC_DIR}" && ./build_help.sh)

echo ""

# ---------------------------------------------------------------------------
# Setup
# ---------------------------------------------------------------------------
PKG_NAME="6502caed"
# Filenames and package metadata use each component's resolved version.

mkdir -p "${INSTALLER_DIR}"
: > "${LOG}"

log()  { echo -e "[+] $*" | tee -a "${LOG}"; }
warn() { echo -e "[!] $*" | tee -a "${LOG}" >&2; }
die()  { echo -e "[X] $*" | tee -a "${LOG}" >&2; exit 1; }
trap 'die "FAILED — see: ${LOG}"' ERR

log "Versions: CLI=${VER_CLI} TUI=${VER_TUI} GTK=${VER_GTK}; architecture=${PKG_ARCH}"
log "GTK     : $([ ${BUILD_GTK} -eq 1 ] && echo yes || echo no)"
log "TUI     : $([ ${BUILD_TUI} -eq 1 ] && echo yes || echo no)"

# ---------------------------------------------------------------------------
# Install build dependencies
# ---------------------------------------------------------------------------
MISSING_PKGS=()
need_pkg() { dpkg -s "$1" &>/dev/null || MISSING_PKGS+=("$1"); }

need_pkg build-essential
need_pkg cmake
need_pkg ninja-build
need_pkg pkg-config
if [[ ${BUILD_TUI} -eq 1 || ${BUILD_GTK_DEB} -eq 1 || ${BUILD_CLI_DEB} -eq 1 ]]; then
    need_pkg dpkg-dev
    need_pkg fakeroot
fi
need_pkg libncurses-dev

[[ ${BUILD_TUI} -eq 1 ]] && {
    need_pkg dpkg-dev
    need_pkg fakeroot
    need_pkg pandoc
}

[[ ${BUILD_GTK} -eq 1 || ${BUILD_GTK_DEB} -eq 1 ]] && {
    need_pkg libgtk-4-dev
    need_pkg libgtksourceview-5-dev
    need_pkg curl
    need_pkg patchelf
    need_pkg librsvg2-bin
    need_pkg desktop-file-utils
    need_pkg pandoc
}

if [[ ${#MISSING_PKGS[@]} -gt 0 ]]; then
    mapfile -t MISSING_PKGS < <(printf "%s\n" "${MISSING_PKGS[@]}" | sort -u)
    log "Installing missing deps: ${MISSING_PKGS[*]}"
    sudo apt-get update -q 2>&1 | tee -a "${LOG}"
    sudo apt-get install -y "${MISSING_PKGS[@]}" 2>&1 | tee -a "${LOG}"
fi

# ---------------------------------------------------------------------------
# Compile (both TUI and GTK share one build)
# ---------------------------------------------------------------------------
log "Configuring..."
rm -rf "${BUILD_DIR}" && mkdir -p "${BUILD_DIR}"

VERSION_HOOK="${BUILD_DIR}/installer-versions.cmake"
cat > "$VERSION_HOOK" << CMAKE
set(VER_CLI "${VER_CLI}")
set(VER_TUI "${VER_TUI}")
set(VER_GTK "${VER_GTK}")
message(STATUS "Installer versions: CLI=\${VER_CLI} TUI=\${VER_TUI} GTK=\${VER_GTK}")
CMAKE

cmake -S "${SRC_DIR}" -B "${BUILD_DIR}" -G Ninja \
    "-DCMAKE_PROJECT_INCLUDE=${VERSION_HOOK}" \
    -DCMAKE_EXPORT_COMPILE_COMMANDS=ON \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX=/usr \
    "-DED_BUILD_GTK=$([ ${BUILD_GTK} -eq 1 ] || [ ${BUILD_GTK_DEB} -eq 1 ] && echo ON || echo OFF)" \
    "-DED_BUILD_SIM=$([ ${BUILD_GTK} -eq 1 ] || [ ${BUILD_GTK_DEB} -eq 1 ] && echo ON || echo OFF)" \
    2>&1 | tee -a "${LOG}"

log "Compiling..."
cmake --build "${BUILD_DIR}" 2>&1 | tee -a "${LOG}"

# ---------------------------------------------------------------------------
# Find binaries
# ---------------------------------------------------------------------------
find_exe() {
    find "${BUILD_DIR}" -maxdepth 8 -type f -name "$1" -perm -111 \
        2>/dev/null | head -1 || true
}

TUI_BIN="$(find_exe 6502caEd)"
CLI_BIN="$(find_exe 6502ca-cli)"
GTK_BIN="$(find_exe 6502caEdGtk)"

[[ ${BUILD_TUI} -eq 1 ]] && { [[ -n "${TUI_BIN}" ]] || die "TUI binary not found"; log "TUI: ${TUI_BIN}"; }
[[ ${BUILD_GTK} -eq 1 || ${BUILD_GTK_DEB} -eq 1 ]] && { [[ -n "${GTK_BIN}" ]] || die "GTK binary not found"; log "GTK: ${GTK_BIN}"; }
[[ ${BUILD_CLI_DEB} -eq 1 ]] && { [[ -n "${CLI_BIN}" ]] || die "CLI binary not found"; log "CLI: ${CLI_BIN}"; }
[[ -n "${CLI_BIN}" ]] && log "CLI: ${CLI_BIN}"

verify_binary_arch() {
    local machine
    machine="$(LC_ALL=C readelf -h "$1" | sed -n 's/^[[:space:]]*Machine:[[:space:]]*//p')"
    case "$PKG_ARCH:$machine" in
        amd64:*X86-64*|arm64:*AArch64*|i386:*80386*) ;;
        armhf:ARM*)
            LC_ALL=C readelf -h "$1" | grep -q 'hard-float ABI' || die "ARM binary is not hard-float: $1" ;;
        *) die "Binary architecture mismatch: $1 is '$machine', expected $PKG_ARCH" ;;
    esac
}
[[ ${BUILD_TUI} -eq 0 ]] || verify_binary_arch "$TUI_BIN"
[[ ${BUILD_GTK} -eq 0 && ${BUILD_GTK_DEB} -eq 0 ]] || verify_binary_arch "$GTK_BIN"
[[ ${BUILD_CLI_DEB} -eq 0 ]] || verify_binary_arch "$CLI_BIN"
verify_deb() {
    local path="$1" expected="$2" actual_version actual_arch
    actual_version="$(dpkg-deb -f "$path" Version)"
    actual_arch="$(dpkg-deb -f "$path" Architecture)"
    [[ "$actual_version" == "$expected" && "$actual_arch" == "$PKG_ARCH" ]] ||
        die "Package metadata mismatch: $path (version=$actual_version, arch=$actual_arch)"
}

# ===========================================================================
# TUI — build .deb
# ===========================================================================
if [[ ${BUILD_TUI} -eq 1 ]]; then
    log "--- Building TUI .deb ---"

    PKGROOT="${INSTALLER_DIR}/pkgroot"
    rm -rf "${PKGROOT}"

    # Binaries
    mkdir -p "${PKGROOT}/usr/bin"
    cp "${TUI_BIN}" "${PKGROOT}/usr/bin/6502caEd" && chmod 755 "${PKGROOT}/usr/bin/6502caEd"
    # The standalone CLI package owns /usr/bin/6502ca-cli.

    # Config / theme
    mkdir -p "${PKGROOT}/etc/6502caEd"
    for _f in 6502caEd.colours 6502caEd.theme; do
        [[ -f "${SRC_DIR}/${_f}" ]] && cp "${SRC_DIR}/${_f}" "${PKGROOT}/etc/6502caEd/"
    done

    # Docs
    mkdir -p "${PKGROOT}/usr/share/doc/6502caed"
    [[ -f "${SRC_DIR}/ReadMe.txt" ]] && \
        cp "${SRC_DIR}/ReadMe.txt" "${PKGROOT}/usr/share/doc/6502caed/README.txt"

    # License
    mkdir -p "${PKGROOT}/usr/share/doc/6502caed"
    [[ -f "${SRC_DIR}/6502caEd/license-readme.txt" ]] && \
        cp "${SRC_DIR}/6502caEd/license-readme.txt" "${PKGROOT}/usr/share/doc/6502caed/license-readme.txt"
    cp "${SRC_DIR}/THIRD_PARTY_NOTICES.txt" "${PKGROOT}/usr/share/doc/6502caed/THIRD_PARTY_NOTICES.txt"
    mkdir -p "${PKGROOT}/usr/share/doc/6502caed"
    cp "${SRC_DIR}/LICENSE" "${PKGROOT}/usr/share/doc/6502caed/copyright"

    # Help file
    mkdir -p "${PKGROOT}/usr/share/6502caEd/help"
    if [[ -f "${SRC_DIR}/help/help.md" ]]; then
        if command -v pandoc &>/dev/null; then
            pandoc "${SRC_DIR}/help/help.md" \
                --standalone \
                --embed-resources \
                --css "${SRC_DIR}/help/help.css" \
                -o "${PKGROOT}/usr/share/6502caEd/help/help.html" \
                2>&1 | tee -a "${LOG}"
            log "Help HTML generated for .deb"
        else
            warn "pandoc not found — help HTML not included in .deb"
        fi
        cp "${SRC_DIR}/help/help.md" "${PKGROOT}/usr/share/6502caEd/help/"
        [[ -f "${SRC_DIR}/help/help.css" ]] && \
            cp "${SRC_DIR}/help/help.css" "${PKGROOT}/usr/share/6502caEd/help/"
    else
        warn "help/help.md not found — skipping help install in .deb"
    fi

    # Icon
    mkdir -p "${PKGROOT}/usr/share/icons/hicolor/scalable/apps"
    mkdir -p "${PKGROOT}/usr/share/icons/hicolor/256x256/apps"
    _SVG="${PKGROOT}/usr/share/icons/hicolor/scalable/apps/6502caEd.svg"
    cat > "${_SVG}" << 'SVG'
<?xml version="1.0" encoding="UTF-8"?>
<svg xmlns="http://www.w3.org/2000/svg" width="256" height="256" viewBox="0 0 256 256">
  <rect x="16" y="16" width="224" height="224" rx="28" fill="#2e2e2e"/>
  <text x="128" y="108" text-anchor="middle" font-family="monospace" font-size="48" font-weight="700" fill="#4fc3f7">6502ca</text>
  <text x="128" y="162" text-anchor="middle" font-family="monospace" font-size="38" font-weight="500" fill="#ffffff">Editor</text>
</svg>
SVG
    if command -v rsvg-convert &>/dev/null; then
        rsvg-convert -w 256 -h 256 \
            -o "${PKGROOT}/usr/share/icons/hicolor/256x256/apps/6502caEd.png" \
            "${_SVG}" && log "TUI icon PNG generated"
    else
        warn "rsvg-convert not found — SVG icon only"
    fi

    # Desktop entry (application menu only — no desktop shortcut)
    mkdir -p "${PKGROOT}/usr/share/applications"
    cat > "${PKGROOT}/usr/share/applications/6502caEd.desktop" << 'DESK'
[Desktop Entry]
Version=1.0
Type=Application
Name=6502caEd
Comment=6502 Assembler Editor (TUI)
Exec=bash -c '/usr/bin/6502caEd %F; exec bash'
Terminal=true
Icon=6502caEd
Categories=Development;
MimeType=text/x-asm;text/plain;
StartupNotify=false
DESK

    # DEBIAN/control
    mkdir -p "${PKGROOT}/DEBIAN"
    INSTALLED_KB=$(du -sk "${PKGROOT}" | awk '{print $1}')

    cat > "${PKGROOT}/DEBIAN/control" << CTRL
Package: ${PKG_NAME}
Version: ${VER_TUI}
Architecture: ${PKG_ARCH}
Maintainer: MJD <mjd@example.com>
Installed-Size: ${INSTALLED_KB}
Depends: libc6, libncursesw6 | libncurses6
Suggests: 6502caed-cli
Section: devel
Priority: optional
Description: 6502 Assembler Editor (TUI)
 A 6502/65C02 assembler and editor for the terminal.
CTRL

    cat > "${PKGROOT}/DEBIAN/postinst" << 'POST'
#!/bin/sh
set -e
update-desktop-database -q /usr/share/applications || true
command -v gtk-update-icon-cache >/dev/null 2>&1 && \
    gtk-update-icon-cache -q -t /usr/share/icons/hicolor || true
POST
    chmod 755 "${PKGROOT}/DEBIAN/postinst"

    cat > "${PKGROOT}/DEBIAN/postrm" << 'POST'
#!/bin/sh
set -e
update-desktop-database -q /usr/share/applications || true
command -v gtk-update-icon-cache >/dev/null 2>&1 && \
    gtk-update-icon-cache -q -t /usr/share/icons/hicolor || true
POST
    chmod 755 "${PKGROOT}/DEBIAN/postrm"

    log "Building .deb..."
    fakeroot dpkg-deb --build "${PKGROOT}" "${INSTALLER_DIR}/${DEB_NAME}" \
        2>&1 | tee -a "${LOG}"
    verify_deb "${INSTALLER_DIR}/${DEB_NAME}" "${VER_TUI}"
    rm -rf "${PKGROOT}"

    [[ -f "${INSTALLER_DIR}/${DEB_NAME}" ]] || die ".deb not produced"
    log "TUI .deb ready: installers/${DEB_NAME}"
fi

# ===========================================================================
# GTK — build .deb
# ===========================================================================
if [[ ${BUILD_GTK_DEB} -eq 1 ]]; then
    log "--- Building GTK .deb ---"

    PKGROOT="${INSTALLER_DIR}/pkgroot-gtk"
    rm -rf "${PKGROOT}"

    # Binary
    mkdir -p "${PKGROOT}/usr/bin"
    cp "${GTK_BIN}" "${PKGROOT}/usr/bin/6502caEdGtk" && chmod 755 "${PKGROOT}/usr/bin/6502caEdGtk"

    # Icons
    mkdir -p "${PKGROOT}/usr/share/icons/hicolor/scalable/apps"
    mkdir -p "${PKGROOT}/usr/share/icons/hicolor/256x256/apps"
    # Use 6502caEdGtk as icon name to avoid conflict with TUI .deb
    _SVG="${PKGROOT}/usr/share/icons/hicolor/scalable/apps/6502caEdGtk.svg"
    cat > "${_SVG}" << 'SVG'
<?xml version="1.0" encoding="UTF-8"?>
<svg xmlns="http://www.w3.org/2000/svg" width="256" height="256" viewBox="0 0 256 256">
  <rect x="16" y="16" width="224" height="224" rx="28" fill="#2e2e2e"/>
  <text x="128" y="108" text-anchor="middle" font-family="monospace" font-size="48" font-weight="700" fill="#4fc3f7">6502ca</text>
  <text x="128" y="162" text-anchor="middle" font-family="monospace" font-size="38" font-weight="500" fill="#ffffff">Editor</text>
</svg>
SVG
    if command -v rsvg-convert &>/dev/null; then
        rsvg-convert -w 256 -h 256 \
            -o "${PKGROOT}/usr/share/icons/hicolor/256x256/apps/6502caEdGtk.png" \
            "${_SVG}" && log "GTK .deb icon PNG generated"
    else
        warn "rsvg-convert not found — SVG icon only in GTK .deb"
    fi

    # Desktop entry
    mkdir -p "${PKGROOT}/usr/share/applications"
    cat > "${PKGROOT}/usr/share/applications/6502caEdGtk.desktop" << 'DESK'
[Desktop Entry]
Version=1.0
Type=Application
Name=6502caEd (GTK)
Comment=6502 Assembler Editor (GTK)
Exec=6502caEdGtk %F
Terminal=false
Icon=6502caEdGtk
Categories=Development;
MimeType=text/x-asm;text/plain;
StartupNotify=true
DESK

    # License
    mkdir -p "${PKGROOT}/usr/share/doc/6502caed-gtk"
    [[ -f "${SRC_DIR}/6502caEd/license-readme.txt" ]] && \
        cp "${SRC_DIR}/6502caEd/license-readme.txt" "${PKGROOT}/usr/share/doc/6502caed-gtk/license-readme.txt"
    cp "${SRC_DIR}/THIRD_PARTY_NOTICES.txt" "${PKGROOT}/usr/share/doc/6502caed-gtk/THIRD_PARTY_NOTICES.txt"
    mkdir -p "${PKGROOT}/usr/share/doc/6502caed-gtk"
    cp "${SRC_DIR}/LICENSE" "${PKGROOT}/usr/share/doc/6502caed-gtk/copyright"

    # Docs
    mkdir -p "${PKGROOT}/usr/share/doc/6502caed-gtk"
    [[ -f "${SRC_DIR}/ReadMe.txt" ]] && \
        cp "${SRC_DIR}/ReadMe.txt" "${PKGROOT}/usr/share/doc/6502caed-gtk/README.txt"

    # DEBIAN/control
    mkdir -p "${PKGROOT}/DEBIAN"
    INSTALLED_KB=$(du -sk "${PKGROOT}" | awk '{print $1}')
    cat > "${PKGROOT}/DEBIAN/control" << CTRL
Package: ${PKG_NAME}-gtk
Version: ${VER_GTK}
Architecture: ${PKG_ARCH}
Maintainer: MJD <mjd@example.com>
Installed-Size: ${INSTALLED_KB}
Depends: libc6, libgtk-4-1, libgtksourceview-5-0
Recommends: 6502caed
Section: devel
Priority: optional
Description: 6502 Assembler Editor (GTK)
 A 6502/65C02 assembler and editor with a graphical GTK4 interface.
CTRL

    cat > "${PKGROOT}/DEBIAN/postinst" << 'POST'
#!/bin/sh
set -e
update-desktop-database -q /usr/share/applications || true
command -v gtk-update-icon-cache >/dev/null 2>&1 && \
    gtk-update-icon-cache -q -t /usr/share/icons/hicolor || true
POST
    chmod 755 "${PKGROOT}/DEBIAN/postinst"

    cat > "${PKGROOT}/DEBIAN/postrm" << 'POST'
#!/bin/sh
set -e
update-desktop-database -q /usr/share/applications || true
command -v gtk-update-icon-cache >/dev/null 2>&1 && \
    gtk-update-icon-cache -q -t /usr/share/icons/hicolor || true
POST
    chmod 755 "${PKGROOT}/DEBIAN/postrm"

    log "Building GTK .deb..."
    fakeroot dpkg-deb --build "${PKGROOT}" "${INSTALLER_DIR}/${GTK_DEB_NAME}" \
        2>&1 | tee -a "${LOG}"
    verify_deb "${INSTALLER_DIR}/${GTK_DEB_NAME}" "${VER_GTK}"
    rm -rf "${PKGROOT}"

    [[ -f "${INSTALLER_DIR}/${GTK_DEB_NAME}" ]] || die "GTK .deb not produced"
    log "GTK .deb ready: installers/${GTK_DEB_NAME}"
fi

# ===========================================================================
# CLI — build .deb
# ===========================================================================
if [[ ${BUILD_CLI_DEB} -eq 1 ]]; then
    log "--- Building CLI .deb ---"

    PKGROOT="${INSTALLER_DIR}/pkgroot-cli"
    rm -rf "${PKGROOT}"

    # Binary
    mkdir -p "${PKGROOT}/usr/bin"
    cp "${CLI_BIN}" "${PKGROOT}/usr/bin/6502ca-cli" && chmod 755 "${PKGROOT}/usr/bin/6502ca-cli"

    # License
    mkdir -p "${PKGROOT}/usr/share/doc/6502caed-cli"
    [[ -f "${SRC_DIR}/6502caEd/license-readme.txt" ]] && \
        cp "${SRC_DIR}/6502caEd/license-readme.txt" "${PKGROOT}/usr/share/doc/6502caed-cli/license-readme.txt"
    cp "${SRC_DIR}/THIRD_PARTY_NOTICES.txt" "${PKGROOT}/usr/share/doc/6502caed-cli/THIRD_PARTY_NOTICES.txt"
    mkdir -p "${PKGROOT}/usr/share/doc/6502caed-cli"
    cp "${SRC_DIR}/LICENSE" "${PKGROOT}/usr/share/doc/6502caed-cli/copyright"

    # Docs
    mkdir -p "${PKGROOT}/usr/share/doc/6502caed-cli"
    [[ -f "${SRC_DIR}/ReadMe.txt" ]] && \
        cp "${SRC_DIR}/ReadMe.txt" "${PKGROOT}/usr/share/doc/6502caed-cli/README.txt"

    # Man page stub
    mkdir -p "${PKGROOT}/usr/share/man/man1"
    gzip -c - > "${PKGROOT}/usr/share/man/man1/6502ca-cli.1.gz" << 'MAN'
.TH 6502CA-CLI 1 "" "6502caEd" "User Commands"
.SH NAME
6502ca-cli \- 6502/65C02/65816 command-line assembler
.SH SYNOPSIS
.B 6502ca-cli
[IOPTIONSR] Isource.asmR
.SH DESCRIPTION
Command-line assembler for 6502, 65C02 and 65816 processors.
.SH OPTIONS
Run B6502ca-cli --helpR for full option list.
MAN

    # DEBIAN/control
    mkdir -p "${PKGROOT}/DEBIAN"
    INSTALLED_KB=$(du -sk "${PKGROOT}" | awk '{print $1}')
    cat > "${PKGROOT}/DEBIAN/control" << CTRL
Package: ${PKG_NAME}-cli
Version: ${VER_CLI}
Architecture: ${PKG_ARCH}
Maintainer: MJD <mjd@example.com>
Installed-Size: ${INSTALLED_KB}
Depends: libc6
Replaces: 6502caed
Section: devel
Priority: optional
Description: 6502 Assembler CLI
 Command-line assembler for 6502, 65C02 and 65816 processors.
CTRL

    log "Building CLI .deb..."
    fakeroot dpkg-deb --build "${PKGROOT}" "${INSTALLER_DIR}/${CLI_DEB_NAME}" \
        2>&1 | tee -a "${LOG}"
    verify_deb "${INSTALLER_DIR}/${CLI_DEB_NAME}" "${VER_CLI}"
    rm -rf "${PKGROOT}"

    [[ -f "${INSTALLER_DIR}/${CLI_DEB_NAME}" ]] || die "CLI .deb not produced"
    log "CLI .deb ready: installers/${CLI_DEB_NAME}"
fi

# ===========================================================================
# GTK — build AppImage (delegate to AppBuilder.sh logic)
# ===========================================================================
if [[ ${BUILD_GTK} -eq 1 ]]; then
    log "--- Building GTK AppImage ---"

    APPIMAGE_DIR="${SRC_DIR}/AppImage"
    APPDIR="${APPIMAGE_DIR}/6502caEdGtk.AppDir"
    APPIMAGE_OUT="${APPIMAGE_DIR}/${APPIMAGE_NAME}"
    rm -f "${APPIMAGE_OUT}"

    mkdir -p "${APPIMAGE_DIR}"

    # Stage AppDir
    rm -rf "${APPDIR}"
    mkdir -p "${APPDIR}/usr/bin"
    cp "${GTK_BIN}" "${APPDIR}/usr/bin/6502caEdGtk"
    chmod 755 "${APPDIR}/usr/bin/6502caEdGtk"

    mkdir -p "${APPDIR}/usr/share/applications"
    cat > "${APPDIR}/usr/share/applications/6502caEd.desktop" << 'DESK'
[Desktop Entry]
Type=Application
Name=6502ca Editor
Comment=6502/65C02 assembler editor (GTK)
Exec=6502caEdGtk
Icon=6502caEd
Categories=Development;
Terminal=false
StartupNotify=true
DESK

    mkdir -p "${APPDIR}/usr/share/icons/hicolor/scalable/apps"
    mkdir -p "${APPDIR}/usr/share/icons/hicolor/256x256/apps"

    SVG_ICON="${APPDIR}/usr/share/icons/hicolor/scalable/apps/6502caEd.svg"
    cat > "${SVG_ICON}" << 'SVG'
<?xml version="1.0" encoding="UTF-8"?>
<svg xmlns="http://www.w3.org/2000/svg" width="256" height="256" viewBox="0 0 256 256">
  <rect x="16" y="16" width="224" height="224" rx="28" fill="#2e2e2e"/>
  <text x="128" y="108" text-anchor="middle" font-family="monospace" font-size="48" font-weight="700" fill="#4fc3f7">6502ca</text>
  <text x="128" y="162" text-anchor="middle" font-family="monospace" font-size="38" font-weight="500" fill="#ffffff">Editor</text>
</svg>
SVG

    PNG_ICON="${APPDIR}/usr/share/icons/hicolor/256x256/apps/6502caEd.png"
    rsvg-convert -w 256 -h 256 -o "${PNG_ICON}" "${SVG_ICON}"

    cp "${PNG_ICON}" "${APPDIR}/.DirIcon"
    ln -sf "usr/bin/6502caEdGtk"                          "${APPDIR}/AppRun"
    ln -sf "usr/share/applications/6502caEd.desktop"      "${APPDIR}/6502caEd.desktop"
    ln -sf "usr/share/icons/hicolor/256x256/apps/6502caEd.png" "${APPDIR}/6502caEd.png"

    desktop-file-validate "${APPDIR}/usr/share/applications/6502caEd.desktop" || true

    # License
    mkdir -p "${APPDIR}/usr/share/6502caEd"
    printf '%s\n' "${VER_GTK}" > "${APPDIR}/usr/share/6502caEd/VERSION"
    [[ -f "${SRC_DIR}/6502caEd/license-readme.txt" ]] && \
        cp "${SRC_DIR}/6502caEd/license-readme.txt" "${APPDIR}/usr/share/6502caEd/license-readme.txt"
    cp "${SRC_DIR}/THIRD_PARTY_NOTICES.txt" "${APPDIR}/usr/share/6502caEd/THIRD_PARTY_NOTICES.txt"

    # Help file
    mkdir -p "${APPDIR}/usr/share/6502caEd/help"
    if [[ -f "${SRC_DIR}/help/help.md" ]]; then
        if command -v pandoc &>/dev/null; then
            pandoc "${SRC_DIR}/help/help.md" \
                --standalone \
                --embed-resources \
                --css "${SRC_DIR}/help/help.css" \
                -o "${APPDIR}/usr/share/6502caEd/help/help.html" \
                2>&1 | tee -a "${LOG}"
            log "Help HTML generated for AppImage"
        else
            warn "pandoc not found — help not included"
        fi
        cp "${SRC_DIR}/help/help.md" "${APPDIR}/usr/share/6502caEd/help/"
        [[ -f "${SRC_DIR}/help/help.css" ]] && \
            cp "${SRC_DIR}/help/help.css" "${APPDIR}/usr/share/6502caEd/help/"
    fi

    # Download + extract linuxdeploy
    LINUXDEPLOY="${APPIMAGE_DIR}/linuxdeploy-x86_64.AppImage"
    LINUXDEPLOY_EXTRACT="${APPIMAGE_DIR}/linuxdeploy-extract"

    if [[ ! -f "${LINUXDEPLOY}" ]] || \
       [[ $(stat -c%s "${LINUXDEPLOY}" 2>/dev/null || echo 0) -lt 1048576 ]]; then
        log "Downloading linuxdeploy..."
        curl -fL --retry 3 -o "${LINUXDEPLOY}" \
            https://github.com/linuxdeploy/linuxdeploy/releases/download/continuous/linuxdeploy-x86_64.AppImage \
            2>&1 | tee -a "${LOG}"
        chmod +x "${LINUXDEPLOY}"
    fi

    log "Extracting linuxdeploy..."
    cd "${APPIMAGE_DIR}"
    rm -rf "${LINUXDEPLOY_EXTRACT}" squashfs-root
    APPIMAGE_EXTRACT_AND_RUN=1 "${LINUXDEPLOY}" --appimage-extract \
        2>&1 | tee -a "${LOG}"
    mv squashfs-root "${LINUXDEPLOY_EXTRACT}"

    log "Running linuxdeploy..."
    export OUTPUT="${APPIMAGE_OUT}"
    export VERSION="${VER_GTK}"
    export ARCH="${APPIMAGE_ARCH}"
    export APPIMAGE_EXTRACT_AND_RUN=1
    "${LINUXDEPLOY_EXTRACT}/AppRun" \
        --appdir "${APPDIR}" \
        --desktop-file "${APPDIR}/usr/share/applications/6502caEd.desktop" \
        --icon-file "${PNG_ICON}" \
        --output appimage \
        2>&1 | tee -a "${LOG}"
    cd "${SRC_DIR}"

    # Use only this build's exact output; never pick a stale *.AppImage.
    [[ -f "${APPIMAGE_OUT}" ]] || die "Expected AppImage not produced: ${APPIMAGE_OUT}"
    cp "${APPIMAGE_OUT}" "${INSTALLER_DIR}/${APPIMAGE_NAME}"
    log "GTK AppImage ready: installers/${APPIMAGE_NAME}"
fi

# ---------------------------------------------------------------------------
# Summary
# ---------------------------------------------------------------------------
log ""
log "━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━"
log " Build complete"
log "━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━"
[[ ${BUILD_TUI} -eq 1 ]] && {
    log " TUI .deb    : installers/${DEB_NAME}"
    log "   Install   : sudo dpkg -i installers/${DEB_NAME}"
    log "   Uninstall : sudo apt remove ${PKG_NAME}"
}
[[ ${BUILD_GTK_DEB} -eq 1 ]] && {
    log " GTK .deb    : installers/${GTK_DEB_NAME}"
    log "   Install   : sudo dpkg -i installers/${GTK_DEB_NAME}"
    log "   Uninstall : sudo apt remove ${PKG_NAME}-gtk"
}
[[ ${BUILD_CLI_DEB} -eq 1 ]] && {
    log " CLI .deb    : installers/${CLI_DEB_NAME}"
    log "   Install   : sudo dpkg -i installers/${CLI_DEB_NAME}"
    log "   Uninstall : sudo apt remove ${PKG_NAME}-cli"
}
[[ ${BUILD_GTK} -eq 1 ]] && {
    log " GTK AppImage: installers/${APPIMAGE_NAME}"
    log "   Run       : ./installers/${APPIMAGE_NAME}"
}
log "━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━"
log ""

# ---------------------------------------------------------------------------
# Cleanup — remove build artefacts, keep only installers/ and its contents
# ---------------------------------------------------------------------------
log "Cleaning up build artefacts..."

# Remove the cmake build tree
rm -rf "${BUILD_DIR}"
log "  Removed: out/build/linux-gcc-release-installer/"

# Remove the entire AppImage working directory (AppDir, linuxdeploy, staging)
if [[ ${BUILD_GTK} -eq 1 ]]; then
    rm -rf "${APPIMAGE_DIR}"
    log "  Removed: AppImage/"
fi

# Remove the cmake out/ tree entirely if it is now empty
find "${SRC_DIR}/out" -maxdepth 0 -empty -exec rm -rf {} + 2>/dev/null || true

log "Cleanup complete — installers/ contains all deliverables."
log ""

if command -v xdg-open &>/dev/null; then xdg-open "${INSTALLER_DIR}" >/dev/null 2>&1 || true; fi
