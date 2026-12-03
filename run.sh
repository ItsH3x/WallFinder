#!/usr/bin/env bash
# ==============================================================================
# Script de Compilación, Instalación Local y Ejecución Multi-Distribución Linux
# Compatible con Gentoo, Debian/Ubuntu/Mint/Pop!_OS, Arch/Manjaro/CachyOS,
# Fedora/RHEL/Silverblue, openSUSE/MicroOS, Void, Alpine, Chimera, Solus,
# Mageia, NixOS, GNU Guix, Clear Linux, Slackware y FreeBSD.
# ==============================================================================

set -euo pipefail

PROJECT_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" >/dev/null 2>&1 && pwd)"
BUILD_DIR="${PROJECT_ROOT}/build"
BINARY="${BUILD_DIR}/wallpaper_finder"

print_distro_deps_hint() {
    echo " [!] Dependencias requeridas según tu distribución (o ejecuta './install.sh --print-deps'):" >&2
    if [ -f /run/ostree-booted ]; then
        echo "   Fedora Atomic: toolbox enter && sudo dnf install -y gcc-c++ cmake pkgconf-pkg-config libcurl-devel glfw-devel json-devel mesa-libGL-devel" >&2
    elif command -v emerge >/dev/null 2>&1; then
        echo "   Gentoo:        sudo emerge --ask --noreplace dev-build/cmake virtual/pkgconfig net-misc/curl media-libs/glfw dev-cpp/nlohmann_json x11-misc/xdg-utils" >&2
    elif command -v apt-get >/dev/null 2>&1; then
        echo "   Debian/Ubuntu: sudo apt update && sudo apt install -y build-essential cmake pkg-config libcurl4-openssl-dev libglfw3-dev nlohmann-json3-dev libgl-dev xdg-utils" >&2
    elif command -v pacman >/dev/null 2>&1; then
        echo "   Arch Linux:    sudo pacman -S --needed base-devel cmake pkgconf curl glfw nlohmann-json xdg-utils" >&2
    elif command -v dnf >/dev/null 2>&1; then
        echo "   Fedora/RHEL:   sudo dnf install -y gcc-c++ cmake pkgconf-pkg-config libcurl-devel glfw-devel json-devel mesa-libGL-devel xdg-utils" >&2
    elif command -v zypper >/dev/null 2>&1; then
        echo "   openSUSE:      sudo zypper install -y gcc-c++ cmake pkg-config libcurl-devel glfw-devel nlohmann_json-devel Mesa-libGL-devel xdg-utils" >&2
    elif command -v xbps-install >/dev/null 2>&1; then
        echo "   Void Linux:    sudo xbps-install -Sy base-devel cmake pkg-config libcurl-devel glfw-devel nlohmann-json MesaLib-devel xdg-utils" >&2
    elif command -v apk >/dev/null 2>&1; then
        if [ -r /etc/os-release ] && grep -q '^ID=chimera$' /etc/os-release; then
            echo "   Chimera Linux: doas apk add clang cmake pkgconf curl-devel glfw-devel nlohmann-json mesa-devel xdg-utils" >&2
        else
            echo "   Alpine Linux:  sudo apk add build-base cmake pkgconf curl-dev glfw-dev nlohmann-json mesa-dev xdg-utils" >&2
        fi
    elif command -v eopkg >/dev/null 2>&1; then
        echo "   Solus:         sudo eopkg it -c system.devel && sudo eopkg it cmake pkg-config curl-devel glfw-devel nlohmann-json mesalib-devel xdg-utils" >&2
    elif command -v urpmi >/dev/null 2>&1; then
        echo "   Mageia:        sudo urpmi gcc-c++ cmake pkgconfig lib64curl-devel lib64glfw-devel nlohmann-json-devel lib64mesa-devel xdg-utils" >&2
    elif command -v nix-shell >/dev/null 2>&1; then
        echo "   NixOS:         nix-shell -p gcc cmake pkg-config curl glfw nlohmann_json libGL xdg-utils --run './run.sh'" >&2
    elif command -v guix >/dev/null 2>&1; then
        echo "   GNU Guix:      guix shell gcc-toolchain cmake pkg-config curl glfw nlohmann-json mesa xdg-utils -- ./run.sh" >&2
    elif command -v pkg >/dev/null 2>&1; then
        echo "   FreeBSD:       sudo pkg install -y cmake pkgconf curl glfw nlohmann-json mesa-libs xdg-utils" >&2
    else
        echo "   Instala: C++20 compiler (GCC >= 10 / Clang >= 13), CMake >= 3.20, libcurl, GLFW 3 y nlohmann-json." >&2
    fi
    echo "   O ejecuta: ./install.sh --deps --user" >&2
}

detect_cpu_cores() {
    nproc 2>/dev/null \
        || getconf _NPROCESSORS_ONLN 2>/dev/null \
        || sysctl -n hw.ncpu 2>/dev/null \
        || echo 2
}

build_project() {
    if ! command -v cmake >/dev/null 2>&1; then
        echo " [ERROR] 'cmake' no está instalado o no se encuentra en el PATH." >&2
        print_distro_deps_hint
        exit 1
    fi

    mkdir -p "${BUILD_DIR}"
    if ! cmake -B "${BUILD_DIR}" -S "${PROJECT_ROOT}" -DCMAKE_BUILD_TYPE=Release; then
        echo " [ERROR] Falló la configuración de CMake." >&2
        print_distro_deps_hint
        exit 1
    fi

    NPROCS="$(detect_cpu_cores)"
    cmake --build "${BUILD_DIR}" --target wallpaper_finder -j"${NPROCS}"
}

if [ "${1:-}" = "--install-local" ]; then
    exec "${PROJECT_ROOT}/install.sh" --user
fi

if [ "${1:-}" = "--doctor" ]; then
    exec "${PROJECT_ROOT}/install.sh" --doctor
fi

if [ "${1:-}" = "--print-deps" ]; then
    exec "${PROJECT_ROOT}/install.sh" --print-deps
fi

if [ "${1:-}" = "--rebuild" ]; then
    shift
    rm -rf "${BUILD_DIR}"
fi

if [ ! -x "${BINARY}" ]; then
    echo "============================================================"
    echo " [*] Compilando WallFinder en modo Release..."
    echo "============================================================"
    build_project
    echo "============================================================"
    echo " [OK] Compilación exitosa. Iniciando aplicación..."
    echo "============================================================"
fi

exec "${BINARY}" "$@"
