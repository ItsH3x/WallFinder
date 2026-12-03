#!/usr/bin/env bash
# ==============================================================================
# Instalador Universal de WallFinder (Máxima Compatibilidad Linux & BSD)
#
# Distribuciones soportadas:
#   Gentoo/Funtoo, Debian/Ubuntu/Mint/Pop!_OS/Devuan/RPi OS, Arch/Manjaro/
#   EndeavourOS/CachyOS/Artix, Fedora/Nobara, Fedora Silverblue/Kinoite/Bazzite,
#   RHEL/Rocky/Alma/CentOS, openSUSE Tumbleweed/Leap/MicroOS, Void Linux,
#   Alpine/postmarketOS, Chimera Linux, Solus, Mageia, NixOS, GNU Guix,
#   Clear Linux, Slackware y FreeBSD.
# ==============================================================================

set -euo pipefail

PROJECT_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" >/dev/null 2>&1 && pwd)"
BUILD_DIR="${PROJECT_ROOT}/build"

MODE="user"        # user (~/.local) | system (/usr/local) | custom | deb | rpm | uninstall | doctor | print-deps
INSTALL_DEPS=0
CUSTOM_PREFIX=""

elevate_cmd() {
    if [ "$(id -u)" -eq 0 ]; then
        "$@"
    elif command -v sudo >/dev/null 2>&1; then
        sudo "$@"
    elif command -v doas >/dev/null 2>&1; then
        doas "$@"
    elif command -v pkexec >/dev/null 2>&1; then
        pkexec "$@"
    else
        echo " [ERROR] Se requieren permisos de superusuario (instala sudo/doas o ejecuta como root)." >&2
        exit 1
    fi
}

detect_os_id() {
    if [ -r /etc/os-release ]; then
        # shellcheck disable=SC1091
        . /etc/os-release
        printf '%s' "${ID:-unknown}"
    else
        uname -s | tr '[:upper:]' '[:lower:]'
    fi
}

is_ostree_system() {
    [ -f /run/ostree-booted ]
}

is_transactional_system() {
    command -v transactional-update >/dev/null 2>&1 && [ ! -w /usr ]
}

show_help() {
    cat <<'EOF'
WallFinder - Instalador Multi-Distribución Linux

Uso: ./install.sh [opciones]

Modos de instalación:
  --user            Instala para tu usuario actual en ~/.local (por defecto, sin root)
  --system          Instala para todo el sistema en /usr/local (usa sudo/doas/pkexec)
  --prefix <ruta>   Instala en un prefijo personalizado
  --deb             Genera un paquete instalable .deb (Debian / Ubuntu / Mint / Pop!_OS)
  --rpm             Genera un paquete instalable .rpm (Fedora / RHEL / openSUSE / Mageia)
  --uninstall       Desinstala WallFinder limpiando todos sus archivos (usuario y sistema)

Dependencias y diagnóstico:
  --deps            Instala automáticamente las dependencias del sistema antes de compilar
  --print-deps      Muestra los comandos de instalación para todas las distros Linux y BSD
  --doctor          Verifica compilador C++20, librerías dev y backend de fondos de tu escritorio
  -h, --help        Muestra esta ayuda

Ejemplos rápidos:
  ./install.sh --deps --user      # Instala dependencias de tu distro + compila + instala en ~/.local
  ./install.sh --doctor           # Revisa si falta alguna librería o herramienta de tu escritorio
  ./install.sh --print-deps       # Muestra los comandos exactos para cualquier distribución Linux
EOF
}

print_all_distro_commands() {
    cat <<'EOF'
================================================================================
 WallFinder — Comandos de dependencias por distribución (Linux & BSD)
================================================================================

[Debian / Ubuntu / Linux Mint / Pop!_OS / Elementary / Devuan / RPi OS / MX]
  sudo apt update && sudo apt install -y \
    build-essential cmake pkg-config libcurl4-openssl-dev libglfw3-dev \
    nlohmann-json3-dev libgl-dev xdg-utils
  # (En versiones antiguas de Debian/Ubuntu, usa libgl1-mesa-dev en lugar de libgl-dev)

[Arch Linux / Manjaro / EndeavourOS / CachyOS / Garuda / Artix]
  sudo pacman -S --needed base-devel cmake pkgconf curl glfw nlohmann-json xdg-utils

[Fedora Workstation / KDE Spin / Nobara / Ultramarine]
  sudo dnf install -y \
    gcc-c++ cmake pkgconf-pkg-config libcurl-devel glfw-devel json-devel \
    mesa-libGL-devel xdg-utils

[Fedora Silverblue / Kinoite / Sericea / Bazzite / Aurora (Inmutable)]
  # Opción recomendada (sin ensuciar la imagen base):
  toolbox enter   # o: distrobox enter
  sudo dnf install -y gcc-c++ cmake pkgconf-pkg-config libcurl-devel glfw-devel json-devel mesa-libGL-devel
  ./install.sh --user
  # Opción directa en el host (requiere reinicio):
  rpm-ostree install gcc-c++ cmake pkgconf-pkg-config libcurl-devel glfw-devel json-devel mesa-libGL-devel

[RHEL / Rocky Linux / AlmaLinux / CentOS Stream / Oracle Linux]
  sudo dnf install -y epel-release
  sudo dnf config-manager --set-enabled crb 2>/dev/null || true
  sudo dnf install -y \
    gcc-c++ cmake pkgconf-pkg-config libcurl-devel glfw-devel json-devel \
    mesa-libGL-devel xdg-utils

[openSUSE Tumbleweed / Leap / Slowroll]
  sudo zypper install -y \
    gcc-c++ cmake pkg-config libcurl-devel glfw-devel nlohmann_json-devel \
    Mesa-libGL-devel xdg-utils

[openSUSE MicroOS / Aeon / Kalpa (Inmutable)]
  # Recomendado dentro de distrobox, o en el host (requiere reinicio):
  sudo transactional-update pkg install \
    gcc-c++ cmake pkg-config libcurl-devel glfw-devel nlohmann_json-devel Mesa-libGL-devel

[Gentoo / Funtoo / Calculate Linux]
  sudo emerge --ask --noreplace \
    dev-build/cmake virtual/pkgconfig net-misc/curl media-libs/glfw \
    dev-cpp/nlohmann_json x11-misc/xdg-utils
  # Consejo Wayland en Gentoo: asegúrate de tener USE="wayland" en media-libs/glfw

[Void Linux (glibc / musl)]
  sudo xbps-install -Sy \
    base-devel cmake pkg-config libcurl-devel glfw-devel nlohmann-json \
    MesaLib-devel xdg-utils

[Alpine Linux / postmarketOS]
  sudo apk add build-base cmake pkgconf curl-dev glfw-dev nlohmann-json mesa-dev xdg-utils

[Chimera Linux]
  doas apk add clang cmake pkgconf curl-devel glfw-devel nlohmann-json mesa-devel xdg-utils

[Solus]
  sudo eopkg it -c system.devel
  sudo eopkg it cmake pkg-config curl-devel glfw-devel nlohmann-json mesalib-devel xdg-utils

[Mageia]
  sudo urpmi gcc-c++ cmake pkgconfig lib64curl-devel lib64glfw-devel nlohmann-json-devel lib64mesa-devel xdg-utils

[NixOS]
  nix-shell -p gcc cmake pkg-config curl glfw nlohmann_json libGL xdg-utils --run "./install.sh --user"

[GNU Guix]
  guix shell gcc-toolchain cmake pkg-config curl glfw nlohmann-json mesa xdg-utils -- ./install.sh --user

[Clear Linux]
  sudo swupd bundle-add c-basic devpkg-curl devpkg-glfw devpkg-mesa

[Slackware]
  # gcc, cmake, curl y mesa vienen incluidos; instala desde SlackBuilds (sbopkg/sboinstall):
  sbopkg -i "glfw nlohmann_json"

[FreeBSD / GhostBSD]
  sudo pkg install -y cmake pkgconf curl glfw nlohmann-json mesa-libs xdg-utils

--------------------------------------------------------------------------------
 Herramientas opcionales de fondo de pantalla según entorno/WM en Linux:
   * KDE Plasma / GNOME / Cinnamon / MATE / XFCE / LXQt / LXDE / COSMIC:
     Incluidas de serie con el escritorio (no requieren paquetes extra).
   * Hyprland / Niri / River / Labwc / Wayfire: swww (o awww), hyprpaper o swaybg
     + wlr-randr (para multi-monitor preciso en compositores wlroots).
   * Sway: swaymsg (incluido) o swaybg.
   * i3 / bspwm / dwm / Openbox / Awesome / Xmonad (X11): feh, xwallpaper o nitrogen.
================================================================================
EOF
}

install_system_dependencies() {
    local os_id
    os_id="$(detect_os_id)"
    echo " [*] Detectando gestor de paquetes del sistema (OS: ${os_id})..."

    # Sistemas inmutables Linux (Fedora Atomic / openSUSE MicroOS)
    if is_ostree_system && command -v rpm-ostree >/dev/null 2>&1; then
        echo " [!] Sistema inmutable rpm-ostree detectado (${os_id})."
        echo "     Instalando dependencias con rpm-ostree (o usa 'toolbox enter' para evitar reiniciar):"
        rpm-ostree install --idempotent --apply-live \
            gcc-c++ cmake pkgconf-pkg-config libcurl-devel glfw-devel json-devel mesa-libGL-devel \
            || rpm-ostree install --idempotent \
               gcc-c++ cmake pkgconf-pkg-config libcurl-devel glfw-devel json-devel mesa-libGL-devel
        return 0
    fi

    if is_transactional_system; then
        echo " [!] Sistema transaccional openSUSE MicroOS/Aeon detectado."
        echo "     Para compilar sin reiniciar, ejecuta dentro de 'distrobox enter'."
        echo "     Si deseas instalarlas en el host, ejecuta:"
        echo "       sudo transactional-update pkg install gcc-c++ cmake pkg-config libcurl-devel glfw-devel nlohmann_json-devel Mesa-libGL-devel"
        exit 1
    fi

    if command -v emerge >/dev/null 2>&1; then
        local cmake_atom="dev-build/cmake"
        if ! equery which dev-build/cmake >/dev/null 2>&1 && [ -d /var/db/repos/gentoo/dev-util/cmake ]; then
            cmake_atom="dev-util/cmake"
        fi
        elevate_cmd emerge --ask=n --noreplace \
            "${cmake_atom}" virtual/pkgconfig net-misc/curl media-libs/glfw dev-cpp/nlohmann_json x11-misc/xdg-utils
    elif command -v apt-get >/dev/null 2>&1; then
        elevate_cmd apt-get update
        local gl_pkg="libgl-dev"
        if ! apt-cache show libgl-dev >/dev/null 2>&1; then
            gl_pkg="libgl1-mesa-dev"
        fi
        elevate_cmd apt-get install -y \
            build-essential cmake pkg-config libcurl4-openssl-dev libglfw3-dev nlohmann-json3-dev "${gl_pkg}" xdg-utils
    elif command -v pacman >/dev/null 2>&1; then
        elevate_cmd pacman -S --needed --noconfirm \
            base-devel cmake pkgconf curl glfw nlohmann-json xdg-utils
    elif command -v dnf >/dev/null 2>&1; then
        case "${os_id}" in
            rhel|rocky|almalinux|centos|ol)
                elevate_cmd dnf install -y epel-release || true
                elevate_cmd dnf config-manager --set-enabled crb >/dev/null 2>&1 || true
                ;;
        esac
        elevate_cmd dnf install -y \
            gcc-c++ cmake pkgconf-pkg-config libcurl-devel glfw-devel json-devel mesa-libGL-devel xdg-utils
    elif command -v yum >/dev/null 2>&1; then
        elevate_cmd yum install -y epel-release || true
        elevate_cmd yum install -y \
            gcc-c++ cmake pkgconfig libcurl-devel glfw-devel json-devel mesa-libGL-devel xdg-utils
    elif command -v zypper >/dev/null 2>&1; then
        elevate_cmd zypper install -y \
            gcc-c++ cmake pkg-config libcurl-devel glfw-devel nlohmann_json-devel Mesa-libGL-devel xdg-utils
    elif command -v xbps-install >/dev/null 2>&1; then
        elevate_cmd xbps-install -Sy \
            base-devel cmake pkg-config libcurl-devel glfw-devel nlohmann-json MesaLib-devel xdg-utils
    elif command -v apk >/dev/null 2>&1; then
        if [ "${os_id}" = "chimera" ]; then
            elevate_cmd apk add clang cmake pkgconf curl-devel glfw-devel nlohmann-json mesa-devel xdg-utils
        else
            elevate_cmd apk add build-base cmake pkgconf curl-dev glfw-dev nlohmann-json mesa-dev xdg-utils
        fi
    elif command -v eopkg >/dev/null 2>&1; then
        elevate_cmd eopkg it -y -c system.devel
        elevate_cmd eopkg it -y cmake pkg-config curl-devel glfw-devel nlohmann-json mesalib-devel xdg-utils
    elif command -v urpmi >/dev/null 2>&1; then
        elevate_cmd urpmi --auto gcc-c++ cmake pkgconfig lib64curl-devel lib64glfw-devel nlohmann-json-devel lib64mesa-devel xdg-utils
    elif command -v swupd >/dev/null 2>&1; then
        elevate_cmd swupd bundle-add c-basic devpkg-curl devpkg-glfw devpkg-mesa
    elif command -v nix-shell >/dev/null 2>&1; then
        echo " [!] En NixOS utiliza un entorno declarativo para compilar:"
        echo "     nix-shell -p gcc cmake pkg-config curl glfw nlohmann_json libGL xdg-utils --run './install.sh --user'"
        exit 0
    elif command -v guix >/dev/null 2>&1; then
        echo " [!] En GNU Guix utiliza guix shell:"
        echo "     guix shell gcc-toolchain cmake pkg-config curl glfw nlohmann-json mesa xdg-utils -- ./install.sh --user"
        exit 0
    elif command -v pkg >/dev/null 2>&1; then
        elevate_cmd pkg install -y cmake pkgconf curl glfw nlohmann-json mesa-libs xdg-utils
    else
        echo " [!] No se reconoció automáticamente tu gestor de paquetes." >&2
        echo "     Ejecuta './install.sh --print-deps' para ver los comandos de todas las distros." >&2
        exit 1
    fi
}

version_ge() {
    # Retorna 0 si $1 >= $2 (versiones numéricas separadas por punto)
    [ "$(printf '%s\n%s\n' "$2" "$1" | sort -V | head -n 1)" = "$2" ]
}

run_doctor() {
    local os_id
    os_id="$(detect_os_id)"
    local missing_build=0
    local missing_runtime=0

    echo "============================================================"
    echo " WallFinder — Diagnóstico del sistema (--doctor)"
    echo "============================================================"
    echo " Sistema operativo : ${os_id} ($(uname -s) $(uname -m))"
    echo " Sesión gráfica    : XDG_SESSION_TYPE=${XDG_SESSION_TYPE:-desconocido} | WAYLAND_DISPLAY=${WAYLAND_DISPLAY:-no} | DISPLAY=${DISPLAY:-no}"
    echo " Escritorio / WM   : XDG_CURRENT_DESKTOP=${XDG_CURRENT_DESKTOP:-no} | DESKTOP_SESSION=${DESKTOP_SESSION:-no}"
    echo ""
    echo " [1/3] Herramientas de compilación C++20:"

    # Compilador C++20
    local cxx_bin=""
    local cxx_ver=""
    if command -v g++ >/dev/null 2>&1; then
        cxx_bin="g++"
        cxx_ver="$(g++ -dumpfullversion -dumpversion 2>/dev/null || echo 0)"
        if version_ge "${cxx_ver}" "10.0"; then
            echo "   [OK]    g++ ${cxx_ver} (C++20 compatible)"
        else
            echo "   [FALTA] g++ ${cxx_ver} demasiado antiguo (se requiere GCC >= 10 o Clang >= 13)"
            missing_build=1
        fi
    elif command -v clang++ >/dev/null 2>&1; then
        cxx_bin="clang++"
        cxx_ver="$(clang++ -dumpversion 2>/dev/null || echo 0)"
        if version_ge "${cxx_ver}" "13.0"; then
            echo "   [OK]    clang++ ${cxx_ver} (C++20 compatible)"
        else
            echo "   [FALTA] clang++ ${cxx_ver} demasiado antiguo (se requiere Clang >= 13)"
            missing_build=1
        fi
    else
        echo "   [FALTA] Compilador C++20 (g++ o clang++) no encontrado"
        missing_build=1
    fi

    # CMake >= 3.20
    if command -v cmake >/dev/null 2>&1; then
        local cm_ver
        cm_ver="$(cmake --version | head -n 1 | awk '{print $3}')"
        if version_ge "${cm_ver}" "3.20"; then
            echo "   [OK]    cmake ${cm_ver}"
        else
            echo "   [FALTA] cmake ${cm_ver} (se requiere >= 3.20)"
            missing_build=1
        fi
    else
        echo "   [FALTA] cmake no encontrado"
        missing_build=1
    fi

    # pkg-config / pkgconf
    local pkgcfg=""
    if command -v pkg-config >/dev/null 2>&1; then
        pkgcfg="pkg-config"
        echo "   [OK]    pkg-config"
    elif command -v pkgconf >/dev/null 2>&1; then
        pkgcfg="pkgconf"
        echo "   [OK]    pkgconf"
    else
        echo "   [FALTA] pkg-config / pkgconf no encontrado"
        missing_build=1
    fi

    echo ""
    echo " [2/3] Bibliotecas de desarrollo:"
    if [ -n "${pkgcfg}" ]; then
        if "${pkgcfg}" --exists libcurl 2>/dev/null; then
            echo "   [OK]    libcurl ($("${pkgcfg}" --modversion libcurl))"
        else
            echo "   [FALTA] libcurl (cabeceras de desarrollo)"
            missing_build=1
        fi

        if "${pkgcfg}" --exists glfw3 2>/dev/null; then
            echo "   [OK]    glfw3 ($("${pkgcfg}" --modversion glfw3))"
        else
            echo "   [FALTA] glfw3 (cabeceras de desarrollo)"
            missing_build=1
        fi

        if "${pkgcfg}" --exists gl 2>/dev/null || "${pkgcfg}" --exists opengl 2>/dev/null; then
            echo "   [OK]    OpenGL (Mesa / GL)"
        else
            echo "   [AVISO] pkg-config no reportó 'gl' (CMake buscará libGL directamente)"
        fi

        if "${pkgcfg}" --exists nlohmann_json 2>/dev/null || [ -f /usr/include/nlohmann/json.hpp ] || [ -f /usr/local/include/nlohmann/json.hpp ]; then
            echo "   [OK]    nlohmann_json"
        else
            echo "   [FALTA] nlohmann/json.hpp no encontrado"
            missing_build=1
        fi
    fi

    echo ""
    echo " [3/3] Integración con tu escritorio Linux:"
    local de_comb
    de_comb="$(printf '%s:%s:%s' "${XDG_CURRENT_DESKTOP:-}" "${DESKTOP_SESSION:-}" "${XDG_SESSION_DESKTOP:-}" | tr '[:upper:]' '[:lower:]')"

    if [ -n "${HYPRLAND_INSTANCE_SIGNATURE:-}" ] || printf '%s' "${de_comb}" | grep -q "hyprland"; then
        if command -v awww >/dev/null 2>&1 || command -v swww >/dev/null 2>&1 || command -v hyprctl >/dev/null 2>&1 || command -v swaybg >/dev/null 2>&1; then
            echo "   [OK]    Backend de fondos Hyprland disponible (swww/awww/hyprctl/swaybg)"
        else
            echo "   [AVISO] Hyprland detectado pero falta swww, hyprpaper o swaybg"
            missing_runtime=1
        fi
    elif [ -n "${SWAYSOCK:-}" ] || printf '%s' "${de_comb}" | grep -q "sway"; then
        if command -v swaymsg >/dev/null 2>&1 || command -v swaybg >/dev/null 2>&1 || command -v swww >/dev/null 2>&1; then
            echo "   [OK]    Backend de fondos Sway disponible"
        else
            echo "   [AVISO] Sway detectado pero falta swaybg o swww"
            missing_runtime=1
        fi
    elif [ -n "${NIRI_SOCKET:-}" ] || [ -n "${WAYLAND_DISPLAY:-}" ] && printf '%s' "${de_comb}" | grep -qE "niri|river|labwc|wayfire|wlroots"; then
        if command -v awww >/dev/null 2>&1 || command -v swww >/dev/null 2>&1 || command -v wbg >/dev/null 2>&1 || command -v swaybg >/dev/null 2>&1; then
            echo "   [OK]    Backend de fondos Wayland (wlroots/Niri) disponible"
        else
            echo "   [AVISO] Compositor Wayland detectado: instala 'swww' o 'swaybg' para aplicar fondos"
            missing_runtime=1
        fi
        if [ -z "${NIRI_SOCKET:-}" ] && ! command -v wlr-randr >/dev/null 2>&1; then
            echo "   [INFO]  Instala 'wlr-randr' para detección exacta multi-monitor en wlroots"
        fi
    elif [ -n "${KDE_FULL_SESSION:-}" ] || printf '%s' "${de_comb}" | grep -qE "kde|plasma"; then
        if command -v plasma-apply-wallpaperimage >/dev/null 2>&1 || command -v qdbus6 >/dev/null 2>&1 || command -v qdbus >/dev/null 2>&1 || command -v gdbus >/dev/null 2>&1; then
            echo "   [OK]    Backend de fondos KDE Plasma disponible"
        else
            echo "   [AVISO] KDE detectado pero falta plasma-apply-wallpaperimage o qdbus6/gdbus"
            missing_runtime=1
        fi
        if command -v kscreen-doctor >/dev/null 2>&1; then
            echo "   [OK]    kscreen-doctor disponible (multi-monitor Wayland/X11 exacto)"
        fi
    elif printf '%s' "${de_comb}" | grep -q "cosmic"; then
        echo "   [OK]    COSMIC Desktop detectado (configuración RON nativa, sin binarios extra)"
    elif printf '%s' "${de_comb}" | grep -qE "gnome|ubuntu|pop|budgie|cinnamon|mate|pantheon"; then
        if command -v gsettings >/dev/null 2>&1; then
            echo "   [OK]    gsettings disponible (GNOME/Cinnamon/MATE/Budgie/Pantheon)"
        else
            echo "   [AVISO] Falta 'gsettings' (paquete glib2 / libglib2.0-bin)"
            missing_runtime=1
        fi
    elif printf '%s' "${de_comb}" | grep -q "xfce"; then
        if command -v xfconf-query >/dev/null 2>&1; then
            echo "   [OK]    xfconf-query disponible (XFCE)"
        else
            echo "   [AVISO] Falta 'xfconf-query' (paquete xfconf)"
            missing_runtime=1
        fi
    elif printf '%s' "${de_comb}" | grep -q "lxqt"; then
        if command -v pcmanfm-qt >/dev/null 2>&1; then
            echo "   [OK]    pcmanfm-qt disponible (LXQt)"
        else
            echo "   [AVISO] Falta 'pcmanfm-qt'"
            missing_runtime=1
        fi
    elif [ -n "${DISPLAY:-}" ]; then
        if command -v feh >/dev/null 2>&1 || command -v xwallpaper >/dev/null 2>&1 || command -v nitrogen >/dev/null 2>&1 || command -v hsetroot >/dev/null 2>&1; then
            echo "   [OK]    Backend X11 disponible (feh/xwallpaper/nitrogen/hsetroot)"
        else
            echo "   [AVISO] Entorno X11 genérico: instala 'feh' o 'xwallpaper' para aplicar fondos"
            missing_runtime=1
        fi
    else
        echo "   [INFO]  Sesión headless/TTY sin servidor gráfico activo"
    fi

    if command -v xdg-open >/dev/null 2>&1 || command -v gio >/dev/null 2>&1 || command -v kioclient >/dev/null 2>&1; then
        echo "   [OK]    Abridor de enlaces/carpetas disponible (xdg-open/gio/kioclient)"
    else
        echo "   [INFO]  Instala 'xdg-utils' para abrir enlaces y carpetas con el gestor predeterminado"
    fi

    if command -v systemctl >/dev/null 2>&1 && systemctl --user status >/dev/null 2>&1; then
        echo "   [OK]    systemd --user activo (rotación automática en segundo plano compatible)"
    else
        echo "   [INFO]  systemd --user no activo (OpenRC/runit/s6): usa cron con 'wallpaper_finder --apply-random'"
    fi

    echo "============================================================"
    if [ "${missing_build}" -ne 0 ]; then
        echo " [!] Faltan dependencias de compilación. Ejecuta './install.sh --deps --user'"
        echo "     o './install.sh --print-deps' para ver el comando exacto de tu distro."
        return 1
    elif [ "${missing_runtime}" -ne 0 ]; then
        echo " [OK] Compilación lista (revisa los avisos de runtime del escritorio arriba)."
        return 0
    else
        echo " [OK] Todo listo para compilar e instalar WallFinder con compatibilidad total."
        return 0
    fi
}

check_build_prerequisites() {
    if ! command -v cmake >/dev/null 2>&1; then
        echo " [ERROR] 'cmake' no está instalado. Ejecuta './install.sh --deps --user' o './install.sh --print-deps'." >&2
        exit 1
    fi
    if ! command -v g++ >/dev/null 2>&1 && ! command -v clang++ >/dev/null 2>&1 && ! command -v c++ >/dev/null 2>&1; then
        echo " [ERROR] No se encontró compilador C++20 (g++/clang++). Ejecuta './install.sh --deps --user'." >&2
        exit 1
    fi
}

refresh_desktop_caches() {
    local prefix="$1"
    local run_as_root="$2"
    local app_dir="${prefix}/share/applications"
    local icon_dir="${prefix}/share/icons/hicolor"

    if command -v update-desktop-database >/dev/null 2>&1 && [ -d "${app_dir}" ]; then
        if [ "${run_as_root}" = "1" ]; then
            elevate_cmd update-desktop-database "${app_dir}" >/dev/null 2>&1 || true
        else
            update-desktop-database "${app_dir}" >/dev/null 2>&1 || true
        fi
    fi

    if command -v gtk-update-icon-cache >/dev/null 2>&1 && [ -d "${icon_dir}" ]; then
        if [ "${run_as_root}" = "1" ]; then
            elevate_cmd gtk-update-icon-cache -f -t "${icon_dir}" >/dev/null 2>&1 || true
        else
            gtk-update-icon-cache -f -t "${icon_dir}" >/dev/null 2>&1 || true
        fi
    fi

    # Refrescar caché de menú de aplicaciones en KDE Plasma 6 / 5 para el usuario actual
    if [ "${run_as_root}" = "0" ]; then
        if command -v kbuildsycoca6 >/dev/null 2>&1; then
            kbuildsycoca6 >/dev/null 2>&1 || true
        elif command -v kbuildsycoca5 >/dev/null 2>&1; then
            kbuildsycoca5 >/dev/null 2>&1 || true
        fi
    fi
}

uninstall_from_prefix() {
    local prefix="$1"
    local need_root="$2"
    local run_rm=()
    if [ "${need_root}" = "1" ]; then
        if [ "$(id -u)" -ne 0 ]; then
            if command -v sudo >/dev/null 2>&1; then
                run_rm=(sudo)
            elif command -v doas >/dev/null 2>&1; then
                run_rm=(doas)
            elif command -v pkexec >/dev/null 2>&1; then
                run_rm=(pkexec)
            fi
        fi
    fi

    local removed=0
    if [ -f "${prefix}/bin/wallpaper_finder" ]; then
        "${run_rm[@]}" rm -f "${prefix}/bin/wallpaper_finder"
        removed=1
    fi
    if [ -d "${prefix}/share/wallpaper-finder" ]; then
        "${run_rm[@]}" rm -rf "${prefix}/share/wallpaper-finder"
        removed=1
    fi
    if [ -f "${prefix}/share/applications/wallfinder.desktop" ]; then
        "${run_rm[@]}" rm -f "${prefix}/share/applications/wallfinder.desktop"
        removed=1
    fi
    for sz in 16 24 32 48 64 128 256 512; do
        if [ -f "${prefix}/share/icons/hicolor/${sz}x${sz}/apps/wallfinder.png" ]; then
            "${run_rm[@]}" rm -f "${prefix}/share/icons/hicolor/${sz}x${sz}/apps/wallfinder.png"
            removed=1
        fi
    done
    if [ -f "${prefix}/share/icons/hicolor/scalable/apps/wallfinder.svg" ]; then
        "${run_rm[@]}" rm -f "${prefix}/share/icons/hicolor/scalable/apps/wallfinder.svg"
        removed=1
    fi

    if [ "${removed}" -eq 1 ]; then
        refresh_desktop_caches "${prefix}" "${need_root}"
        echo " [OK] Desinstalado correctamente de ${prefix}"
    fi
    return 0
}

while [ $# -gt 0 ]; do
    case "$1" in
        --user)       MODE="user"; shift ;;
        --system)     MODE="system"; shift ;;
        --prefix)
            if [ $# -lt 2 ] || [ -z "${2:-}" ]; then
                echo " [ERROR] Debes indicar una ruta después de --prefix" >&2
                exit 1
            fi
            MODE="custom"
            CUSTOM_PREFIX="$2"
            shift 2
            ;;
        --deps)       INSTALL_DEPS=1; shift ;;
        --print-deps) MODE="print-deps"; shift ;;
        --doctor)     MODE="doctor"; shift ;;
        --deb)        MODE="deb"; shift ;;
        --rpm)        MODE="rpm"; shift ;;
        --uninstall)  MODE="uninstall"; shift ;;
        -h|--help)    show_help; exit 0 ;;
        *)            echo " [ERROR] Opción desconocida: $1" >&2; show_help; exit 1 ;;
    esac
done

if [ "${MODE}" = "print-deps" ]; then
    print_all_distro_commands
    exit 0
fi

if [ "${MODE}" = "doctor" ]; then
    run_doctor
    exit $?
fi

if [ "${MODE}" = "uninstall" ]; then
    echo " [*] Buscando instalaciones de WallFinder..."
    uninstall_from_prefix "${HOME}/.local" "0"
    if [ -f "/usr/local/bin/wallpaper_finder" ] || [ -f "/usr/local/share/applications/wallfinder.desktop" ]; then
        uninstall_from_prefix "/usr/local" "1"
    fi
    if [ -n "${CUSTOM_PREFIX}" ]; then
        uninstall_from_prefix "${CUSTOM_PREFIX}" "0"
    fi
    echo " [OK] Proceso de desinstalación finalizado."
    exit 0
fi

if [ "${INSTALL_DEPS}" -eq 1 ]; then
    install_system_dependencies
fi

check_build_prerequisites

NPROCS="$(nproc 2>/dev/null || getconf _NPROCESSORS_ONLN 2>/dev/null || sysctl -n hw.ncpu 2>/dev/null || echo 2)"

case "${MODE}" in
    user)
        TARGET_PREFIX="${HOME}/.local"
        cmake -B "${BUILD_DIR}" -S "${PROJECT_ROOT}" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="${TARGET_PREFIX}"
        cmake --build "${BUILD_DIR}" --target wallpaper_finder -j"${NPROCS}"
        cmake --install "${BUILD_DIR}" --prefix "${TARGET_PREFIX}"
        refresh_desktop_caches "${TARGET_PREFIX}" "0"
        echo ""
        echo "============================================================"
        echo " [OK] WallFinder instalado para tu usuario:"
        echo "   - Binario: ${TARGET_PREFIX}/bin/wallpaper_finder"
        echo "   - Menú:    Ya aparece como 'WallFinder' en tu lanzador de aplicaciones"
        echo "============================================================"
        case ":${PATH}:" in
            *":${TARGET_PREFIX}/bin:"*) ;;
            *) echo " [Nota] Si quieres lanzarlo por terminal como 'wallpaper_finder', añade ~/.local/bin a tu PATH." ;;
        esac
        ;;

    system)
        TARGET_PREFIX="/usr/local"
        cmake -B "${BUILD_DIR}" -S "${PROJECT_ROOT}" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="${TARGET_PREFIX}"
        cmake --build "${BUILD_DIR}" --target wallpaper_finder -j"${NPROCS}"
        elevate_cmd cmake --install "${BUILD_DIR}" --prefix "${TARGET_PREFIX}"
        refresh_desktop_caches "${TARGET_PREFIX}" "1"
        refresh_desktop_caches "${HOME}/.local" "0"
        echo ""
        echo "============================================================"
        echo " [OK] WallFinder instalado globalmente en ${TARGET_PREFIX}/bin/wallpaper_finder"
        echo "============================================================"
        ;;

    custom)
        if [ -z "${CUSTOM_PREFIX}" ]; then
            echo " [ERROR] Debes indicar una ruta tras --prefix" >&2
            exit 1
        fi
        cmake -B "${BUILD_DIR}" -S "${PROJECT_ROOT}" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="${CUSTOM_PREFIX}"
        cmake --build "${BUILD_DIR}" --target wallpaper_finder -j"${NPROCS}"
        cmake --install "${BUILD_DIR}" --prefix "${CUSTOM_PREFIX}"
        refresh_desktop_caches "${CUSTOM_PREFIX}" "0"
        echo " [OK] WallFinder instalado en ${CUSTOM_PREFIX}"
        ;;

    deb)
        if ! command -v dpkg-deb >/dev/null 2>&1; then
            echo " [ERROR] 'dpkg-deb' no encontrado (instala el paquete 'dpkg' para empaquetar .deb)." >&2
            exit 1
        fi
        cmake -B "${BUILD_DIR}" -S "${PROJECT_ROOT}" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr
        cmake --build "${BUILD_DIR}" --target wallpaper_finder -j"${NPROCS}"
        (cd "${BUILD_DIR}" && cpack -G DEB)
        echo " [OK] Paquete .deb generado en ${BUILD_DIR}/:"
        ls -1 "${BUILD_DIR}"/*.deb
        local_deb="$(basename "$(ls -1 "${BUILD_DIR}"/*.deb | head -n 1)")"
        echo " Instálalo con: sudo apt install ./build/${local_deb}"
        ;;

    rpm)
        if ! command -v rpmbuild >/dev/null 2>&1; then
            echo " [ERROR] 'rpmbuild' no encontrado (instala el paquete 'rpm-build' para empaquetar .rpm)." >&2
            exit 1
        fi
        cmake -B "${BUILD_DIR}" -S "${PROJECT_ROOT}" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr
        cmake --build "${BUILD_DIR}" --target wallpaper_finder -j"${NPROCS}"
        (cd "${BUILD_DIR}" && cpack -G RPM)
        echo " [OK] Paquete .rpm generado en ${BUILD_DIR}/:"
        ls -1 "${BUILD_DIR}"/*.rpm
        ;;
esac
