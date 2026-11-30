#!/usr/bin/env bash
# ==============================================================================
# Script de Compilación, Instalación Local y Ejecución Multi-Distribución / BSD / macOS
# Compatible con Gentoo, Debian/Ubuntu, Arch, Fedora, openSUSE, Void, Alpine, NixOS, FreeBSD, macOS
# ==============================================================================

set -e

PROJECT_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" >/dev/null 2>&1 && pwd)"
BUILD_DIR="${PROJECT_ROOT}/build"
BINARY="${BUILD_DIR}/wallpaper_finder"

print_distro_deps_hint() {
    echo " [!] Dependencias requeridas según tu sistema operativo:" >&2
    if command -v emerge >/dev/null 2>&1; then
        echo "   Gentoo:        sudo emerge --ask dev-build/cmake net-misc/curl media-libs/glfw dev-cpp/nlohmann_json" >&2
    elif command -v apt-get >/dev/null 2>&1; then
        echo "   Debian/Ubuntu: sudo apt update && sudo apt install build-essential cmake pkg-config libcurl4-openssl-dev libglfw3-dev nlohmann-json3-dev libgl1-mesa-dev" >&2
    elif command -v pacman >/dev/null 2>&1; then
        echo "   Arch Linux:    sudo pacman -S --needed base-devel cmake pkgconf curl glfw nlohmann-json" >&2
    elif command -v dnf >/dev/null 2>&1; then
        echo "   Fedora/RHEL:   sudo dnf install gcc-c++ cmake pkgconf-pkg-config libcurl-devel glfw-devel json-devel mesa-libGL-devel" >&2
    elif command -v zypper >/dev/null 2>&1; then
        echo "   openSUSE:      sudo zypper install gcc-c++ cmake pkg-config libcurl-devel glfw-devel nlohmann_json-devel Mesa-libGL-devel" >&2
    elif command -v xbps-install >/dev/null 2>&1; then
        echo "   Void Linux:    sudo xbps-install -S base-devel cmake pkg-config libcurl-devel glfw-devel nlohmann-json MesaLib-devel" >&2
    elif command -v apk >/dev/null 2>&1; then
        echo "   Alpine Linux:  sudo apk add build-base cmake pkgconf curl-dev glfw-dev nlohmann-json mesa-dev" >&2
    elif command -v pkg >/dev/null 2>&1; then
        echo "   FreeBSD:       sudo pkg install cmake pkgconf curl glfw nlohmann-json mesa-libs" >&2
    elif command -v brew >/dev/null 2>&1; then
        echo "   macOS (Brew):  brew install cmake pkg-config curl glfw nlohmann-json" >&2
    else
        echo "   Instala: C++20 compiler (GCC/Clang), CMake >= 3.20, libcurl, GLFW 3 y nlohmann-json." >&2
    fi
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
    build_project
    PREFIX="${HOME}/.local"
    echo " [*] Instalando WallFinder en ${PREFIX}..."
    cmake --install "${BUILD_DIR}" --prefix "${PREFIX}"
    if command -v update-desktop-database >/dev/null 2>&1; then
        update-desktop-database "${PREFIX}/share/applications" >/dev/null 2>&1 || true
    fi
    if command -v gtk-update-icon-cache >/dev/null 2>&1; then
        gtk-update-icon-cache -f -t "${PREFIX}/share/icons/hicolor" >/dev/null 2>&1 || true
    fi
    echo " [OK] Instalado en ${PREFIX}/bin/wallpaper_finder"
    exit 0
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
