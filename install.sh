#!/usr/bin/env bash
# ==============================================================================
# Instalador Universal de WallFinder (Máxima Compatibilidad Linux & BSD)
#
# Distribuciones soportadas:
#   Gentoo/Funtoo/Calculate, Debian/Ubuntu/Mint/Pop!_OS/Devuan/RPi OS/MX,
#   Arch/Manjaro/EndeavourOS/CachyOS/Garuda/Artix, Fedora/Nobara/Ultramarine,
#   Fedora Silverblue/Kinoite/Bazzite (rpm-ostree), RHEL/Rocky/Alma/CentOS,
#   openSUSE Tumbleweed/Leap/MicroOS/Aeon, Void Linux, Alpine/postmarketOS,
#   Chimera Linux, Solus, Mageia, NixOS, GNU Guix, Clear Linux, Slackware
#   y FreeBSD.
# ==============================================================================

set -euo pipefail

# Garantizar HOME incluso en entornos mínimos (cron, contenedores, chroot)
if [ -z "${HOME:-}" ]; then
    HOME="$(getent passwd "$(id -u)" 2>/dev/null | cut -d: -f6 || true)"
    HOME="${HOME:-/tmp}"
    export HOME
fi

PROJECT_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" >/dev/null 2>&1 && pwd)"
BUILD_DIR="${PROJECT_ROOT}/build"

MODE="user"        # user (~/.local) | system (/usr/local) | custom | deb | rpm | uninstall | doctor | print-deps
EXPLICIT_MODE=0
DO_UPDATE=0
INSTALL_DEPS=0
ASSUME_YES=0
NO_PROMPT=0
CUSTOM_PREFIX=""
ORIGINAL_ARGS=("$@")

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

# Inmune a arrays vacíos bajo 'set -u' en cualquier versión de Bash (incl. 4.3 LTS)
run_with_priv() {
    local need_root="$1"
    shift
    if [ "${need_root}" = "1" ] && [ "$(id -u)" -ne 0 ]; then
        elevate_cmd "$@"
    else
        "$@"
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

detect_pkg_manager() {
    local os_id
    os_id="$(detect_os_id)"
    if [ -f /run/ostree-booted ] && command -v rpm-ostree >/dev/null 2>&1; then
        echo "rpm-ostree"
    elif command -v transactional-update >/dev/null 2>&1 && [ ! -w /usr ]; then
        echo "transactional-update"
    elif command -v emerge >/dev/null 2>&1; then
        echo "emerge"
    elif command -v apt-get >/dev/null 2>&1; then
        echo "apt"
    elif command -v pacman >/dev/null 2>&1; then
        echo "pacman"
    elif command -v dnf >/dev/null 2>&1; then
        echo "dnf"
    elif command -v yum >/dev/null 2>&1; then
        echo "yum"
    elif command -v zypper >/dev/null 2>&1; then
        echo "zypper"
    elif command -v xbps-install >/dev/null 2>&1; then
        echo "xbps"
    elif command -v apk >/dev/null 2>&1; then
        if [ "${os_id}" = "chimera" ]; then
            echo "apk-chimera"
        else
            echo "apk-alpine"
        fi
    elif command -v eopkg >/dev/null 2>&1; then
        echo "eopkg"
    elif command -v urpmi >/dev/null 2>&1; then
        echo "urpmi"
    elif command -v swupd >/dev/null 2>&1; then
        echo "swupd"
    elif command -v nix-shell >/dev/null 2>&1; then
        echo "nix"
    elif command -v guix >/dev/null 2>&1; then
        echo "guix"
    elif command -v pkg >/dev/null 2>&1; then
        echo "pkg"
    else
        echo "unknown"
    fi
}

# Comparador de versiones POSIX (funciona en BusyBox/Alpine, GNU, BSD y macOS sin depender de 'sort -V')
version_ge() {
    awk -v a="$1" -v b="$2" 'BEGIN {
        na = split(a, va, /[^0-9]+/);
        nb = split(b, vb, /[^0-9]+/);
        n = (na > nb ? na : nb);
        for (i = 1; i <= n; i++) {
            xa = (i <= na && va[i] != "" ? va[i] + 0 : 0);
            xb = (i <= nb && vb[i] != "" ? vb[i] + 0 : 0);
            if (xa > xb) exit 0;
            if (xa < xb) exit 1;
        }
        exit 0;
    }'
}

prompt_yes_no() {
    local question="$1"
    if [ "${ASSUME_YES}" -eq 1 ]; then
        return 0
    fi
    if [ "${NO_PROMPT}" -eq 1 ] || [ ! -t 0 ]; then
        return 1
    fi
    local reply=""
    printf " %s [S/n]: " "${question}"
    if ! read -r reply; then
        return 1
    fi
    case "${reply}" in
        ""|s|S|si|SI|sí|SÍ|y|Y|yes|YES) return 0 ;;
        *) return 1 ;;
    esac
}

is_dir_writable_or_parent() {
    local target="$1"
    local p="${target}"
    while [ ! -e "${p}" ] && [ "${p}" != "/" ] && [ -n "${p}" ]; do
        p="$(dirname "${p}")"
    done
    [ -w "${p}" ]
}

show_help() {
    cat <<'EOF'
WallFinder - Instalador Multi-Distribución Linux & BSD

Uso: ./install.sh [opciones]

Modos de instalación y actualización:
  --user            Instala para tu usuario actual en ~/.local (por defecto, sin root)
  --system          Instala para todo el sistema en /usr/local (usa sudo/doas/pkexec)
  --prefix <ruta>   Instala en un prefijo personalizado (pide elevación solo si hace falta)
  --update          Actualiza desde Git (git pull), recompila y reinstala conservando tu configuración
  --deb             Genera un paquete instalable .deb (Debian / Ubuntu / Mint / Pop!_OS)
  --rpm             Genera un paquete instalable .rpm (Fedora / RHEL / openSUSE / Mageia)
  --uninstall       Desinstala WallFinder limpiando todos sus archivos (usuario y sistema)

Dependencias y diagnóstico:
  --deps            Instala automáticamente las dependencias faltantes sin preguntar
  -y, --yes         Responde "Sí" automáticamente si el instalador solicita paquetes faltantes
  --no-prompt       No hace preguntas interactivas (útil para CI o scripts desatendidos)
  --print-deps      Muestra los comandos de instalación para todas las distros Linux y BSD
  --doctor          Verifica compilador C++20, librerías dev y backend de fondos de tu escritorio
  -h, --help        Muestra esta ayuda

Ejemplos rápidos:
  ./install.sh                    # Verifica todo; si falta algo, te ofrece instalarlo y compila en ~/.local
  ./install.sh --update           # Descarga la última versión, recompila y actualiza tu instalación
  ./install.sh --deps --user      # Instala dependencias automáticamente + compila + instala en ~/.local
  ./install.sh --doctor           # Diagnóstico completo de compilación y escritorio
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
    nlohmann-json3-dev libgl-dev libopengl-dev xdg-utils
  # (En versiones antiguas de Debian/Ubuntu, usa libgl1-mesa-dev en lugar de libgl-dev libopengl-dev)

[Arch Linux / Manjaro / EndeavourOS / CachyOS / Garuda / Artix]
  sudo pacman -S --needed base-devel cmake pkgconf curl glfw nlohmann-json xdg-utils

[Fedora Workstation / KDE Spin / Nobara / Ultramarine]
  sudo dnf install -y \
    gcc gcc-c++ make cmake pkgconf-pkg-config libcurl-devel glfw-devel \
    json-devel mesa-libGL-devel libglvnd-devel xdg-utils

[Fedora Silverblue / Kinoite / Sericea / Bazzite / Aurora (Inmutable)]
  # Opción recomendada (sin ensuciar la imagen base):
  toolbox enter   # o: distrobox enter
  sudo dnf install -y gcc gcc-c++ make cmake pkgconf-pkg-config libcurl-devel glfw-devel json-devel mesa-libGL-devel libglvnd-devel
  ./install.sh --user
  # Opción directa en el host (requiere reinicio):
  rpm-ostree install gcc gcc-c++ make cmake pkgconf-pkg-config libcurl-devel glfw-devel json-devel mesa-libGL-devel libglvnd-devel

[RHEL / Rocky Linux / AlmaLinux / CentOS Stream / Oracle Linux]
  sudo dnf install -y epel-release
  sudo dnf config-manager --set-enabled crb 2>/dev/null || sudo dnf config-manager --set-enabled powertools 2>/dev/null || true
  sudo dnf install -y \
    gcc gcc-c++ make cmake pkgconf-pkg-config libcurl-devel glfw-devel \
    json-devel mesa-libGL-devel libglvnd-devel xdg-utils

[openSUSE Tumbleweed / Leap / Slowroll]
  sudo zypper install -y \
    gcc gcc-c++ make cmake pkg-config libcurl-devel glfw-devel \
    nlohmann_json-devel Mesa-libGL-devel libglvnd-devel xdg-utils

[openSUSE MicroOS / Aeon / Kalpa (Inmutable)]
  # Recomendado dentro de distrobox, o en el host (requiere reinicio):
  sudo transactional-update pkg install \
    gcc gcc-c++ make cmake pkg-config libcurl-devel glfw-devel nlohmann_json-devel Mesa-libGL-devel libglvnd-devel

[Gentoo / Funtoo / Calculate Linux]
  sudo emerge --ask --noreplace \
    dev-build/cmake virtual/pkgconfig virtual/opengl net-misc/curl \
    media-libs/glfw dev-cpp/nlohmann_json x11-misc/xdg-utils
  # Consejo Wayland en Gentoo: asegúrate de tener USE="wayland" en media-libs/glfw

[Void Linux (glibc / musl)]
  sudo xbps-install -Sy \
    base-devel cmake pkg-config libcurl-devel glfw-devel nlohmann-json \
    MesaLib-devel libglvnd-devel xdg-utils

[Alpine Linux / postmarketOS]
  # Asegúrate de tener el repositorio 'community' habilitado en /etc/apk/repositories
  sudo apk add build-base cmake pkgconf curl-dev glfw-dev nlohmann-json mesa-dev xdg-utils

[Chimera Linux]
  doas apk add clang cmake make pkgconf curl-devel glfw-devel nlohmann-json mesa-devel xdg-utils

[Solus]
  sudo eopkg it -c system.devel
  sudo eopkg it cmake pkg-config curl-devel glfw-devel nlohmann-json mesalib-devel xdg-utils

[Mageia]
  sudo urpmi gcc gcc-c++ make cmake pkgconfig lib64curl-devel lib64glfw-devel nlohmann-json-devel lib64mesa-devel xdg-utils

[NixOS]
  nix-shell -p gcc gnumake cmake pkg-config curl glfw nlohmann_json libGL xdg-utils --run "./install.sh --user"

[GNU Guix]
  guix shell gcc-toolchain make cmake pkg-config curl glfw nlohmann-json mesa xdg-utils -- ./install.sh --user

[Clear Linux]
  sudo swupd bundle-add c-basic dev-utils devpkg-curl devpkg-glfw devpkg-mesa

[Slackware]
  # gcc, make, cmake, curl y mesa vienen incluidos; instala desde SlackBuilds (sbopkg/sboinstall):
  sbopkg -i "glfw nlohmann_json"

[FreeBSD / GhostBSD]
  sudo pkg install -y cmake gmake pkgconf curl glfw nlohmann-json mesa-libs xdg-utils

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

# Traduce identificadores lógicos (feh, swaybg, wlr-randr, xdg-utils, dpkg, rpmbuild, xfconf, gsettings, pcmanfm-qt)
# al nombre exacto del paquete en cada distribución Linux/BSD
resolve_distro_pkg_name() {
    local pm="$1"
    local logical="$2"
    case "${pm}:${logical}" in
        emerge:xdg-utils)      echo "x11-misc/xdg-utils" ;;
        emerge:feh)            echo "media-gfx/feh" ;;
        emerge:swaybg)         echo "gui-apps/swaybg" ;;
        emerge:wlr-randr)      echo "gui-apps/wlr-randr" ;;
        emerge:xfconf)         echo "xfce-base/xfconf" ;;
        emerge:gsettings)      echo "dev-libs/glib" ;;
        emerge:pcmanfm-qt)     echo "x11-misc/pcmanfm-qt" ;;
        emerge:dpkg)           echo "app-arch/dpkg" ;;
        emerge:rpmbuild)       echo "app-arch/rpm" ;;

        apt:gsettings)         echo "libglib2.0-bin" ;;
        apt:rpmbuild)          echo "rpm" ;;
        apt:xfconf)            echo "xfconf" ;;
        apt:dpkg)              echo "dpkg" ;;

        pacman:gsettings)      echo "glib2" ;;
        pacman:rpmbuild)       echo "rpm-tools" ;;
        pacman:dpkg)           echo "dpkg" ;;

        dnf:gsettings|yum:gsettings|rpm-ostree:gsettings) echo "glib2" ;;
        dnf:rpmbuild|yum:rpmbuild|rpm-ostree:rpmbuild)    echo "rpm-build" ;;

        zypper:gsettings)      echo "glib2-tools" ;;
        zypper:rpmbuild)       echo "rpm-build" ;;

        xbps:gsettings)        echo "glib" ;;
        xbps:rpmbuild)         echo "rpm" ;;

        apk-alpine:gsettings|apk-chimera:gsettings) echo "glib" ;;
        apk-alpine:rpmbuild|apk-chimera:rpmbuild)   echo "rpm" ;;

        eopkg:gsettings)       echo "glib2" ;;
        urpmi:gsettings)       echo "glib2.0-common" ;;
        urpmi:rpmbuild)        echo "rpm-build" ;;
        pkg:gsettings)         echo "glib" ;;

        *)                     echo "${logical}" ;;
    esac
}

install_extra_packages() {
    local pm
    pm="$(detect_pkg_manager)"
    local pkgs=()
    local item mapped
    for item in "$@"; do
        mapped="$(resolve_distro_pkg_name "${pm}" "${item}")"
        [ -n "${mapped}" ] && pkgs+=("${mapped}")
    done
    [ "${#pkgs[@]}" -eq 0 ] && return 0

    case "${pm}" in
        emerge)      elevate_cmd emerge --ask=n --noreplace "${pkgs[@]}" ;;
        apt)         elevate_cmd apt-get install -y "${pkgs[@]}" ;;
        pacman)      elevate_cmd pacman -S --needed --noconfirm "${pkgs[@]}" ;;
        dnf)         elevate_cmd dnf install -y "${pkgs[@]}" ;;
        yum)         elevate_cmd yum install -y "${pkgs[@]}" ;;
        zypper)      elevate_cmd zypper install -y "${pkgs[@]}" ;;
        xbps)        elevate_cmd xbps-install -Sy "${pkgs[@]}" ;;
        apk-alpine|apk-chimera) elevate_cmd apk add "${pkgs[@]}" ;;
        eopkg)       elevate_cmd eopkg it -y "${pkgs[@]}" ;;
        urpmi)       elevate_cmd urpmi --auto "${pkgs[@]}" ;;
        pkg)         elevate_cmd pkg install -y "${pkgs[@]}" ;;
        rpm-ostree)  rpm-ostree install --idempotent --apply-live "${pkgs[@]}" || rpm-ostree install --idempotent "${pkgs[@]}" ;;
        *)
            echo " [!] Instala manualmente los siguientes paquetes con tu gestor: ${pkgs[*]}" >&2
            return 1
            ;;
    esac
}

install_system_dependencies() {
    local os_id pm
    os_id="$(detect_os_id)"
    pm="$(detect_pkg_manager)"
    echo " [*] Detectando gestor de paquetes del sistema (OS: ${os_id}, gestor: ${pm})..."

    case "${pm}" in
        rpm-ostree)
            echo " [!] Sistema inmutable rpm-ostree detectado (${os_id})."
            echo "     Instalando dependencias con rpm-ostree (consejo: usa 'toolbox enter' para evitar reiniciar):"
            rpm-ostree install --idempotent --apply-live \
                gcc gcc-c++ make cmake pkgconf-pkg-config libcurl-devel glfw-devel json-devel mesa-libGL-devel libglvnd-devel \
                || rpm-ostree install --idempotent \
                   gcc gcc-c++ make cmake pkgconf-pkg-config libcurl-devel glfw-devel json-devel mesa-libGL-devel libglvnd-devel
            ;;
        transactional-update)
            echo " [!] Sistema transaccional openSUSE MicroOS/Aeon detectado."
            echo "     Para compilar sin reiniciar, ejecuta dentro de 'distrobox enter'."
            echo "     Si deseas instalarlas en el host, ejecuta:"
            echo "       sudo transactional-update pkg install gcc gcc-c++ make cmake pkg-config libcurl-devel glfw-devel nlohmann_json-devel Mesa-libGL-devel libglvnd-devel"
            exit 1
            ;;
        emerge)
            local cmake_atom="dev-build/cmake"
            if command -v equery >/dev/null 2>&1; then
                if ! equery which dev-build/cmake >/dev/null 2>&1 && [ -d /var/db/repos/gentoo/dev-util/cmake ]; then
                    cmake_atom="dev-util/cmake"
                fi
            elif [ ! -d /var/db/repos/gentoo/dev-build/cmake ] && [ -d /var/db/repos/gentoo/dev-util/cmake ]; then
                cmake_atom="dev-util/cmake"
            fi
            local gentoo_pkgs=("${cmake_atom}" virtual/pkgconfig virtual/opengl net-misc/curl media-libs/glfw dev-cpp/nlohmann_json x11-misc/xdg-utils)
            if ! command -v make >/dev/null 2>&1 && ! command -v ninja >/dev/null 2>&1; then
                gentoo_pkgs+=(dev-build/make)
            fi
            elevate_cmd emerge --ask=n --noreplace "${gentoo_pkgs[@]}"
            ;;
        apt)
            elevate_cmd apt-get update
            local gl_pkgs=()
            if apt-cache show libgl-dev >/dev/null 2>&1; then
                gl_pkgs+=(libgl-dev)
                if apt-cache show libopengl-dev >/dev/null 2>&1; then
                    gl_pkgs+=(libopengl-dev)
                fi
            else
                gl_pkgs+=(libgl1-mesa-dev)
            fi
            elevate_cmd apt-get install -y \
                build-essential cmake pkg-config libcurl4-openssl-dev libglfw3-dev nlohmann-json3-dev "${gl_pkgs[@]}" xdg-utils
            ;;
        pacman)
            elevate_cmd pacman -S --needed --noconfirm \
                base-devel cmake pkgconf curl glfw nlohmann-json xdg-utils
            ;;
        dnf)
            case "${os_id}" in
                rhel|rocky|almalinux|centos|ol)
                    elevate_cmd dnf install -y epel-release || true
                    elevate_cmd dnf config-manager --set-enabled crb >/dev/null 2>&1 \
                        || elevate_cmd dnf config-manager --set-enabled powertools >/dev/null 2>&1 \
                        || true
                    ;;
            esac
            elevate_cmd dnf install -y \
                gcc gcc-c++ make cmake pkgconf-pkg-config libcurl-devel glfw-devel json-devel mesa-libGL-devel libglvnd-devel xdg-utils
            ;;
        yum)
            elevate_cmd yum install -y epel-release || true
            elevate_cmd yum install -y \
                gcc gcc-c++ make cmake pkgconfig libcurl-devel glfw-devel json-devel mesa-libGL-devel xdg-utils
            ;;
        zypper)
            elevate_cmd zypper install -y \
                gcc gcc-c++ make cmake pkg-config libcurl-devel glfw-devel nlohmann_json-devel Mesa-libGL-devel libglvnd-devel xdg-utils
            ;;
        xbps)
            elevate_cmd xbps-install -Sy \
                base-devel cmake pkg-config libcurl-devel glfw-devel nlohmann-json MesaLib-devel libglvnd-devel xdg-utils
            ;;
        apk-chimera)
            elevate_cmd apk add clang cmake make pkgconf curl-devel glfw-devel nlohmann-json mesa-devel xdg-utils
            ;;
        apk-alpine)
            if [ -r /etc/apk/repositories ] && ! grep -Eq '^[[:space:]]*[^#].*/community' /etc/apk/repositories; then
                echo " [AVISO] En Alpine Linux, 'nlohmann-json' y 'glfw-dev' requieren el repositorio 'community' habilitado en /etc/apk/repositories." >&2
            fi
            elevate_cmd apk add build-base cmake pkgconf curl-dev glfw-dev nlohmann-json mesa-dev xdg-utils
            ;;
        eopkg)
            elevate_cmd eopkg it -y -c system.devel
            elevate_cmd eopkg it -y cmake pkg-config curl-devel glfw-devel nlohmann-json mesalib-devel xdg-utils
            ;;
        urpmi)
            elevate_cmd urpmi --auto gcc gcc-c++ make cmake pkgconfig lib64curl-devel lib64glfw-devel nlohmann-json-devel lib64mesa-devel xdg-utils
            ;;
        swupd)
            elevate_cmd swupd bundle-add c-basic dev-utils devpkg-curl devpkg-glfw devpkg-mesa
            ;;
        nix)
            echo " [!] En NixOS utiliza un entorno declarativo para compilar:"
            echo "     nix-shell -p gcc gnumake cmake pkg-config curl glfw nlohmann_json libGL xdg-utils --run './install.sh --user'"
            exit 0
            ;;
        guix)
            echo " [!] En GNU Guix utiliza guix shell:"
            echo "     guix shell gcc-toolchain make cmake pkg-config curl glfw nlohmann-json mesa xdg-utils -- ./install.sh --user"
            exit 0
            ;;
        pkg)
            elevate_cmd pkg install -y cmake gmake pkgconf curl glfw nlohmann-json mesa-libs xdg-utils
            ;;
        *)
            echo " [!] No se reconoció automáticamente tu gestor de paquetes." >&2
            echo "     Ejecuta './install.sh --print-deps' para ver los comandos de todas las distros." >&2
            exit 1
            ;;
    esac
}

# Revisa compilador C/C++20, generador (make/ninja), CMake >= 3.20, pkg-config y cabeceras dev
# Rellena MISSING_BUILD_ITEMS[] y retorna 0 si todo está listo, 1 si falta algo
MISSING_BUILD_ITEMS=()
MISSING_RUNTIME_PKGS=()
MISSING_RUNTIME_MSGS=()

scan_build_dependencies() {
    MISSING_BUILD_ITEMS=()

    # 1. Compilador C (requerido por project(... LANGUAGES CXX C))
    if ! command -v gcc >/dev/null 2>&1 && ! command -v clang >/dev/null 2>&1 && ! command -v cc >/dev/null 2>&1; then
        MISSING_BUILD_ITEMS+=("Compilador C (gcc / clang)")
    fi

    # 2. Compilador C++20 (GCC >= 10 o Clang >= 13)
    local cxx_ok=0
    if command -v g++ >/dev/null 2>&1; then
        local gv
        gv="$(g++ -dumpfullversion -dumpversion 2>/dev/null || echo 0)"
        if version_ge "${gv}" "10.0"; then
            cxx_ok=1
        else
            MISSING_BUILD_ITEMS+=("g++ ${gv} demasiado antiguo (requiere GCC >= 10 o Clang >= 13)")
        fi
    elif command -v clang++ >/dev/null 2>&1; then
        local cv
        cv="$(clang++ -dumpversion 2>/dev/null || echo 0)"
        if version_ge "${cv}" "13.0"; then
            cxx_ok=1
        else
            MISSING_BUILD_ITEMS+=("clang++ ${cv} demasiado antiguo (requiere Clang >= 13)")
        fi
    else
        MISSING_BUILD_ITEMS+=("Compilador C++20 (g++ / clang++)")
    fi
    [ "${cxx_ok}" -eq 1 ] || true

    # 3. Herramienta de compilación (make, gmake o ninja)
    if ! command -v make >/dev/null 2>&1 && ! command -v gmake >/dev/null 2>&1 && ! command -v ninja >/dev/null 2>&1 && ! command -v ninja-build >/dev/null 2>&1; then
        MISSING_BUILD_ITEMS+=("make o ninja (generador de compilación para CMake)")
    fi

    # 4. CMake >= 3.20
    if command -v cmake >/dev/null 2>&1; then
        local cm_ver
        cm_ver="$(cmake --version | head -n 1 | awk '{print $3}')"
        if ! version_ge "${cm_ver}" "3.20"; then
            MISSING_BUILD_ITEMS+=("cmake ${cm_ver} demasiado antiguo (requiere >= 3.20)")
        fi
    else
        MISSING_BUILD_ITEMS+=("cmake (>= 3.20)")
    fi

    # 5. pkg-config / pkgconf
    local pkgcfg=""
    if command -v pkg-config >/dev/null 2>&1; then
        pkgcfg="pkg-config"
    elif command -v pkgconf >/dev/null 2>&1; then
        pkgcfg="pkgconf"
    else
        MISSING_BUILD_ITEMS+=("pkg-config / pkgconf")
    fi

    # 6. Bibliotecas dev: libcurl, glfw3, OpenGL, nlohmann_json
    if [ -n "${pkgcfg}" ]; then
        if ! "${pkgcfg}" --exists libcurl 2>/dev/null && [ ! -f /usr/include/curl/curl.h ] && [ ! -f /usr/local/include/curl/curl.h ]; then
            MISSING_BUILD_ITEMS+=("libcurl (cabeceras de desarrollo)")
        fi
        if ! "${pkgcfg}" --exists glfw3 2>/dev/null && [ ! -f /usr/include/GLFW/glfw3.h ] && [ ! -f /usr/local/include/GLFW/glfw3.h ]; then
            MISSING_BUILD_ITEMS+=("glfw3 (cabeceras de desarrollo)")
        fi
        if ! "${pkgcfg}" --exists gl 2>/dev/null && ! "${pkgcfg}" --exists opengl 2>/dev/null && [ ! -f /usr/include/GL/gl.h ] && [ ! -f /usr/local/include/GL/gl.h ]; then
            MISSING_BUILD_ITEMS+=("OpenGL / Mesa (cabeceras GL/gl.h)")
        fi
        if ! "${pkgcfg}" --exists nlohmann_json 2>/dev/null && [ ! -f /usr/include/nlohmann/json.hpp ] && [ ! -f /usr/local/include/nlohmann/json.hpp ]; then
            MISSING_BUILD_ITEMS+=("nlohmann_json (cabecera nlohmann/json.hpp)")
        fi
    else
        [ -f /usr/include/curl/curl.h ] || [ -f /usr/local/include/curl/curl.h ] || MISSING_BUILD_ITEMS+=("libcurl (cabeceras de desarrollo)")
        [ -f /usr/include/GLFW/glfw3.h ] || [ -f /usr/local/include/GLFW/glfw3.h ] || MISSING_BUILD_ITEMS+=("glfw3 (cabeceras de desarrollo)")
        [ -f /usr/include/GL/gl.h ] || [ -f /usr/local/include/GL/gl.h ] || MISSING_BUILD_ITEMS+=("OpenGL / Mesa (cabeceras GL/gl.h)")
        [ -f /usr/include/nlohmann/json.hpp ] || [ -f /usr/local/include/nlohmann/json.hpp ] || MISSING_BUILD_ITEMS+=("nlohmann_json (cabecera nlohmann/json.hpp)")
    fi

    [ "${#MISSING_BUILD_ITEMS[@]}" -eq 0 ]
}

scan_runtime_dependencies() {
    MISSING_RUNTIME_PKGS=()
    MISSING_RUNTIME_MSGS=()

    local de_comb
    de_comb="$(printf '%s:%s:%s' "${XDG_CURRENT_DESKTOP:-}" "${DESKTOP_SESSION:-}" "${XDG_SESSION_DESKTOP:-}" | tr '[:upper:]' '[:lower:]')"

    if [ -n "${HYPRLAND_INSTANCE_SIGNATURE:-}" ] || printf '%s' "${de_comb}" | grep -q "hyprland"; then
        if ! command -v awww >/dev/null 2>&1 && ! command -v swww >/dev/null 2>&1 && ! command -v hyprctl >/dev/null 2>&1 && ! command -v swaybg >/dev/null 2>&1; then
            MISSING_RUNTIME_PKGS+=("swaybg")
            MISSING_RUNTIME_MSGS+=("Hyprland: falta backend de fondos (swaybg / swww / hyprpaper)")
        fi
    elif [ -n "${SWAYSOCK:-}" ] || printf '%s' "${de_comb}" | grep -q "sway"; then
        if ! command -v swaymsg >/dev/null 2>&1 && ! command -v swaybg >/dev/null 2>&1 && ! command -v swww >/dev/null 2>&1; then
            MISSING_RUNTIME_PKGS+=("swaybg")
            MISSING_RUNTIME_MSGS+=("Sway: falta swaybg o swww para aplicar fondos")
        fi
    elif [ -n "${NIRI_SOCKET:-}" ] || { [ -n "${WAYLAND_DISPLAY:-}" ] && printf '%s' "${de_comb}" | grep -qE "niri|river|labwc|wayfire|wlroots"; }; then
        if ! command -v awww >/dev/null 2>&1 && ! command -v swww >/dev/null 2>&1 && ! command -v wbg >/dev/null 2>&1 && ! command -v swaybg >/dev/null 2>&1; then
            MISSING_RUNTIME_PKGS+=("swaybg")
            MISSING_RUNTIME_MSGS+=("Compositor Wayland: falta swaybg (o swww) para aplicar fondos")
        fi
        if [ -z "${NIRI_SOCKET:-}" ] && ! command -v wlr-randr >/dev/null 2>&1; then
            MISSING_RUNTIME_PKGS+=("wlr-randr")
            MISSING_RUNTIME_MSGS+=("Compositor wlroots: falta wlr-randr para detección multi-monitor exacta")
        fi
    elif [ -n "${KDE_FULL_SESSION:-}" ] || printf '%s' "${de_comb}" | grep -qE "kde|plasma"; then
        if ! command -v plasma-apply-wallpaperimage >/dev/null 2>&1 && ! command -v qdbus6 >/dev/null 2>&1 && ! command -v qdbus >/dev/null 2>&1 && ! command -v gdbus >/dev/null 2>&1; then
            MISSING_RUNTIME_PKGS+=("gsettings")
            MISSING_RUNTIME_MSGS+=("KDE Plasma minimal: falta plasma-apply-wallpaperimage, qdbus6 o gdbus")
        fi
    elif printf '%s' "${de_comb}" | grep -q "cosmic"; then
        : # COSMIC usa archivo RON directo
    elif printf '%s' "${de_comb}" | grep -qE "gnome|ubuntu|pop|budgie|cinnamon|mate|pantheon"; then
        if ! command -v gsettings >/dev/null 2>&1; then
            MISSING_RUNTIME_PKGS+=("gsettings")
            MISSING_RUNTIME_MSGS+=("GNOME/Cinnamon/MATE/Budgie: falta gsettings")
        fi
    elif printf '%s' "${de_comb}" | grep -q "xfce"; then
        if ! command -v xfconf-query >/dev/null 2>&1; then
            MISSING_RUNTIME_PKGS+=("xfconf")
            MISSING_RUNTIME_MSGS+=("XFCE: falta xfconf-query")
        fi
    elif printf '%s' "${de_comb}" | grep -q "lxqt"; then
        if ! command -v pcmanfm-qt >/dev/null 2>&1; then
            MISSING_RUNTIME_PKGS+=("pcmanfm-qt")
            MISSING_RUNTIME_MSGS+=("LXQt: falta pcmanfm-qt")
        fi
    elif [ -n "${DISPLAY:-}" ]; then
        if ! command -v feh >/dev/null 2>&1 && ! command -v xwallpaper >/dev/null 2>&1 && ! command -v nitrogen >/dev/null 2>&1 && ! command -v hsetroot >/dev/null 2>&1; then
            MISSING_RUNTIME_PKGS+=("feh")
            MISSING_RUNTIME_MSGS+=("Entorno X11 genérico: falta feh (o xwallpaper) para aplicar fondos")
        fi
    fi

    if [ -n "${WAYLAND_DISPLAY:-}${DISPLAY:-}" ]; then
        if ! command -v xdg-open >/dev/null 2>&1 && ! command -v gio >/dev/null 2>&1 && ! command -v kioclient >/dev/null 2>&1; then
            MISSING_RUNTIME_PKGS+=("xdg-utils")
            MISSING_RUNTIME_MSGS+=("Falta xdg-utils (xdg-open) para abrir enlaces y carpetas del escritorio")
        fi
    fi

    [ "${#MISSING_RUNTIME_PKGS[@]}" -eq 0 ]
}

ensure_build_dependencies() {
    if [ "${INSTALL_DEPS}" -eq 1 ]; then
        install_system_dependencies
    fi

    if scan_build_dependencies; then
        return 0
    fi

    echo ""
    echo " [!] Faltan paquetes necesarios para compilar WallFinder:"
    local item
    for item in "${MISSING_BUILD_ITEMS[@]}"; do
        echo "     - ${item}"
    done
    echo ""

    if prompt_yes_no "¿Deseas instalar automáticamente estos paquetes ahora con tu gestor del sistema?"; then
        install_system_dependencies
        if ! scan_build_dependencies; then
            echo " [ERROR] Aún faltan requisitos tras la instalación:" >&2
            for item in "${MISSING_BUILD_ITEMS[@]}"; do
                echo "     - ${item}" >&2
            done
            echo " Ejecuta './install.sh --doctor' o './install.sh --print-deps' para más detalles." >&2
            exit 1
        fi
        echo " [OK] Todas las dependencias de compilación están listas."
    else
        echo " [ERROR] No se puede compilar sin las dependencias listadas arriba." >&2
        echo "         Ejecuta './install.sh --deps --user' o consulta './install.sh --print-deps'." >&2
        exit 1
    fi
}

ensure_packaging_tool() {
    local bin_name="$1"
    local logical_pkg="$2"
    if command -v "${bin_name}" >/dev/null 2>&1; then
        return 0
    fi
    echo " [!] Se requiere '${bin_name}' (paquete '${logical_pkg}') para generar el paquete instalable."
    if [ "${INSTALL_DEPS}" -eq 1 ] || prompt_yes_no "¿Deseas instalar '${logical_pkg}' ahora?"; then
        install_extra_packages "${logical_pkg}"
        if ! command -v "${bin_name}" >/dev/null 2>&1; then
            echo " [ERROR] '${bin_name}' sigue sin estar disponible tras la instalación." >&2
            exit 1
        fi
    else
        echo " [ERROR] Instala '${logical_pkg}' para usar este modo de empaquetado." >&2
        exit 1
    fi
}

offer_missing_runtime_packages() {
    if scan_runtime_dependencies; then
        return 0
    fi
    echo ""
    echo " [!] Tu escritorio actual requiere paquetes opcionales recomendados para aplicar fondos / abrir carpetas:"
    local msg
    for msg in "${MISSING_RUNTIME_MSGS[@]}"; do
        echo "     - ${msg}"
    done
    if [ "${INSTALL_DEPS}" -eq 1 ] || prompt_yes_no "¿Deseas instalar automáticamente (${MISSING_RUNTIME_PKGS[*]}) ahora?"; then
        install_extra_packages "${MISSING_RUNTIME_PKGS[@]}" || true
    else
        echo " [Nota] Puedes instalarlos más tarde o revisar con './install.sh --doctor'."
    fi
}

run_doctor() {
    local os_id pm
    os_id="$(detect_os_id)"
    pm="$(detect_pkg_manager)"
    local missing_build=0
    local missing_runtime=0

    echo "============================================================"
    echo " WallFinder — Diagnóstico del sistema (--doctor)"
    echo "============================================================"
    echo " Sistema operativo : ${os_id} ($(uname -s) $(uname -m)) | gestor: ${pm}"
    echo " Sesión gráfica    : XDG_SESSION_TYPE=${XDG_SESSION_TYPE:-desconocido} | WAYLAND_DISPLAY=${WAYLAND_DISPLAY:-no} | DISPLAY=${DISPLAY:-no}"
    echo " Escritorio / WM   : XDG_CURRENT_DESKTOP=${XDG_CURRENT_DESKTOP:-no} | DESKTOP_SESSION=${DESKTOP_SESSION:-no}"
    echo ""
    echo " [1/3] Herramientas de compilación C / C++20:"

    if command -v gcc >/dev/null 2>&1 || command -v clang >/dev/null 2>&1 || command -v cc >/dev/null 2>&1; then
        echo "   [OK]    Compilador C disponible"
    else
        echo "   [FALTA] Compilador C (gcc / clang) no encontrado"
        missing_build=1
    fi

    if command -v g++ >/dev/null 2>&1; then
        local gv
        gv="$(g++ -dumpfullversion -dumpversion 2>/dev/null || echo 0)"
        if version_ge "${gv}" "10.0"; then
            echo "   [OK]    g++ ${gv} (C++20 compatible)"
        else
            echo "   [FALTA] g++ ${gv} demasiado antiguo (se requiere GCC >= 10 o Clang >= 13)"
            missing_build=1
        fi
    elif command -v clang++ >/dev/null 2>&1; then
        local cv
        cv="$(clang++ -dumpversion 2>/dev/null || echo 0)"
        if version_ge "${cv}" "13.0"; then
            echo "   [OK]    clang++ ${cv} (C++20 compatible)"
        else
            echo "   [FALTA] clang++ ${cv} demasiado antiguo (se requiere Clang >= 13)"
            missing_build=1
        fi
    else
        echo "   [FALTA] Compilador C++20 (g++ o clang++) no encontrado"
        missing_build=1
    fi

    if command -v make >/dev/null 2>&1; then
        echo "   [OK]    make"
    elif command -v gmake >/dev/null 2>&1; then
        echo "   [OK]    gmake"
    elif command -v ninja >/dev/null 2>&1 || command -v ninja-build >/dev/null 2>&1; then
        echo "   [OK]    ninja (CMake usará -G Ninja automáticamente)"
    else
        echo "   [FALTA] make o ninja no encontrado"
        missing_build=1
    fi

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
    if [ -n "${pkgcfg}" ] && "${pkgcfg}" --exists libcurl 2>/dev/null; then
        echo "   [OK]    libcurl ($("${pkgcfg}" --modversion libcurl))"
    elif [ -f /usr/include/curl/curl.h ] || [ -f /usr/local/include/curl/curl.h ]; then
        echo "   [OK]    libcurl (cabecera detectada)"
    else
        echo "   [FALTA] libcurl (cabeceras de desarrollo)"
        missing_build=1
    fi

    if [ -n "${pkgcfg}" ] && "${pkgcfg}" --exists glfw3 2>/dev/null; then
        echo "   [OK]    glfw3 ($("${pkgcfg}" --modversion glfw3))"
    elif [ -f /usr/include/GLFW/glfw3.h ] || [ -f /usr/local/include/GLFW/glfw3.h ]; then
        echo "   [OK]    glfw3 (cabecera detectada)"
    else
        echo "   [FALTA] glfw3 (cabeceras de desarrollo)"
        missing_build=1
    fi

    if [ -n "${pkgcfg}" ] && { "${pkgcfg}" --exists gl 2>/dev/null || "${pkgcfg}" --exists opengl 2>/dev/null; }; then
        echo "   [OK]    OpenGL (Mesa / GLVND)"
    elif [ -f /usr/include/GL/gl.h ] || [ -f /usr/local/include/GL/gl.h ]; then
        echo "   [OK]    OpenGL (GL/gl.h detectado)"
    else
        echo "   [FALTA] OpenGL / Mesa (cabeceras GL/gl.h)"
        missing_build=1
    fi

    if { [ -n "${pkgcfg}" ] && "${pkgcfg}" --exists nlohmann_json 2>/dev/null; } || [ -f /usr/include/nlohmann/json.hpp ] || [ -f /usr/local/include/nlohmann/json.hpp ]; then
        echo "   [OK]    nlohmann_json"
    else
        echo "   [FALTA] nlohmann/json.hpp no encontrado"
        missing_build=1
    fi

    echo ""
    echo " [3/3] Integración con tu escritorio Linux:"
    if scan_runtime_dependencies; then
        echo "   [OK]    Backend de fondos y utilidades del escritorio verificados"
    else
        local msg
        for msg in "${MISSING_RUNTIME_MSGS[@]}"; do
            echo "   [AVISO] ${msg}"
        done
        missing_runtime=1
    fi

    if command -v kscreen-doctor >/dev/null 2>&1; then
        echo "   [OK]    kscreen-doctor disponible (multi-monitor Wayland/X11 exacto)"
    fi

    if command -v systemctl >/dev/null 2>&1 && systemctl --user status >/dev/null 2>&1; then
        echo "   [OK]    systemd --user activo (rotación automática en segundo plano compatible)"
    else
        echo "   [INFO]  systemd --user no activo (OpenRC/runit/s6): usa cron con 'wallpaper_finder --apply-random'"
    fi

    echo "============================================================"
    if [ "${missing_build}" -ne 0 ]; then
        echo " [!] Faltan dependencias de compilación."
        if [ "${INSTALL_DEPS}" -eq 1 ] || prompt_yes_no "¿Deseas instalarlas automáticamente ahora?"; then
            install_system_dependencies
            echo " [OK] Dependencias instaladas. Vuelve a ejecutar './install.sh --doctor' para confirmar."
            return 0
        fi
        echo "     Ejecuta './install.sh --deps --user' o './install.sh --print-deps'."
        return 1
    elif [ "${missing_runtime}" -ne 0 ]; then
        echo " [OK] Compilación lista (hay paquetes opcionales de escritorio recomendados)."
        if [ "${INSTALL_DEPS}" -eq 1 ] || prompt_yes_no "¿Deseas instalar los paquetes de escritorio recomendados (${MISSING_RUNTIME_PKGS[*]})?"; then
            install_extra_packages "${MISSING_RUNTIME_PKGS[@]}" || true
        fi
        return 0
    else
        echo " [OK] Todo listo para compilar e instalar WallFinder con compatibilidad total."
        return 0
    fi
}

configure_and_build() {
    local install_prefix="$1"
    local cmake_args=(-B "${BUILD_DIR}" -S "${PROJECT_ROOT}" -DCMAKE_BUILD_TYPE=Release "-DCMAKE_INSTALL_PREFIX=${install_prefix}")

    # Si no existe make/gmake pero sí ninja, seleccionar generador Ninja automáticamente
    if ! command -v make >/dev/null 2>&1 && ! command -v gmake >/dev/null 2>&1; then
        if command -v ninja >/dev/null 2>&1 || command -v ninja-build >/dev/null 2>&1; then
            cmake_args+=(-G Ninja)
            # Evitar conflicto si existía un CMakeCache.txt anterior de Unix Makefiles
            if [ -f "${BUILD_DIR}/CMakeCache.txt" ] && ! grep -q "CMAKE_GENERATOR:INTERNAL=Ninja" "${BUILD_DIR}/CMakeCache.txt" 2>/dev/null; then
                rm -rf "${BUILD_DIR}"
            fi
        fi
    fi

    local nprocs
    nprocs="$(nproc 2>/dev/null || getconf _NPROCESSORS_ONLN 2>/dev/null || sysctl -n hw.ncpu 2>/dev/null || echo 2)"

    cmake "${cmake_args[@]}"
    cmake --build "${BUILD_DIR}" --target wallpaper_finder -j"${nprocs}"
}

refresh_desktop_caches() {
    local prefix="$1"
    local run_as_root="$2"
    local app_dir="${prefix}/share/applications"
    local icon_dir="${prefix}/share/icons/hicolor"

    if command -v update-desktop-database >/dev/null 2>&1 && [ -d "${app_dir}" ]; then
        run_with_priv "${run_as_root}" update-desktop-database "${app_dir}" >/dev/null 2>&1 || true
    fi

    if command -v gtk-update-icon-cache >/dev/null 2>&1 && [ -d "${icon_dir}" ]; then
        run_with_priv "${run_as_root}" gtk-update-icon-cache -f -t "${icon_dir}" >/dev/null 2>&1 || true
    fi

    # Refrescar caché de menú de aplicaciones en KDE Plasma 6 / 5 para el usuario real
    if [ "${run_as_root}" = "0" ] && [ "$(id -u)" -ne 0 ]; then
        if command -v kbuildsycoca6 >/dev/null 2>&1; then
            kbuildsycoca6 >/dev/null 2>&1 || true
        elif command -v kbuildsycoca5 >/dev/null 2>&1; then
            kbuildsycoca5 >/dev/null 2>&1 || true
        fi
    elif [ -n "${SUDO_USER:-}" ] && [ "${SUDO_USER}" != "root" ] && command -v su >/dev/null 2>&1; then
        if command -v kbuildsycoca6 >/dev/null 2>&1; then
            su - "${SUDO_USER}" -c "kbuildsycoca6" >/dev/null 2>&1 || true
        elif command -v kbuildsycoca5 >/dev/null 2>&1; then
            su - "${SUDO_USER}" -c "kbuildsycoca5" >/dev/null 2>&1 || true
        fi
    fi
}

uninstall_from_prefix() {
    local prefix="$1"
    local need_root="$2"
    local removed=0

    if [ -f "${prefix}/bin/wallpaper_finder" ]; then
        run_with_priv "${need_root}" rm -f "${prefix}/bin/wallpaper_finder"
        removed=1
    fi
    if [ -d "${prefix}/share/wallpaper-finder" ]; then
        run_with_priv "${need_root}" rm -rf "${prefix}/share/wallpaper-finder"
        removed=1
    fi
    if [ -f "${prefix}/share/applications/wallfinder.desktop" ]; then
        run_with_priv "${need_root}" rm -f "${prefix}/share/applications/wallfinder.desktop"
        removed=1
    fi
    for sz in 16 24 32 48 64 128 256 512; do
        if [ -f "${prefix}/share/icons/hicolor/${sz}x${sz}/apps/wallfinder.png" ]; then
            run_with_priv "${need_root}" rm -f "${prefix}/share/icons/hicolor/${sz}x${sz}/apps/wallfinder.png"
            removed=1
        fi
    done
    if [ -f "${prefix}/share/icons/hicolor/scalable/apps/wallfinder.svg" ]; then
        run_with_priv "${need_root}" rm -f "${prefix}/share/icons/hicolor/scalable/apps/wallfinder.svg"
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
        --user)       MODE="user"; EXPLICIT_MODE=1; shift ;;
        --system)     MODE="system"; EXPLICIT_MODE=1; shift ;;
        --prefix)
            if [ $# -lt 2 ] || [ -z "${2:-}" ]; then
                echo " [ERROR] Debes indicar una ruta después de --prefix" >&2
                exit 1
            fi
            MODE="custom"
            EXPLICIT_MODE=1
            CUSTOM_PREFIX="$2"
            shift 2
            ;;
        --update)     DO_UPDATE=1; shift ;;
        --deps)       INSTALL_DEPS=1; shift ;;
        -y|--yes)     ASSUME_YES=1; shift ;;
        --no-prompt)  NO_PROMPT=1; shift ;;
        --print-deps) MODE="print-deps"; EXPLICIT_MODE=1; shift ;;
        --doctor)     MODE="doctor"; EXPLICIT_MODE=1; shift ;;
        --deb)        MODE="deb"; EXPLICIT_MODE=1; shift ;;
        --rpm)        MODE="rpm"; EXPLICIT_MODE=1; shift ;;
        --uninstall)  MODE="uninstall"; EXPLICIT_MODE=1; shift ;;
        -h|--help)    show_help; exit 0 ;;
        *)            echo " [ERROR] Opción desconocida: $1" >&2; show_help; exit 1 ;;
    esac
done

update_source_repo() {
    if [ "${WF_UPDATED_ONCE:-0}" = "1" ]; then
        return 0
    fi

    if ! command -v git >/dev/null 2>&1 || ! git -C "${PROJECT_ROOT}" rev-parse --is-inside-work-tree >/dev/null 2>&1; then
        echo " [AVISO] Esta carpeta no es un repositorio Git; se recompilará el código actual."
        echo "         Para obtener nuevas versiones desde GitHub, usa el paquete .deb/.rpm de:"
        echo "         https://github.com/ItsH3x/WallFinder/releases/latest"
        return 0
    fi

    if [ -n "$(git -C "${PROJECT_ROOT}" status --porcelain --untracked-files=no)" ]; then
        echo " [ERROR] Hay cambios locales sin guardar en el repositorio." >&2
        echo "         Guarda o descarta esos cambios ('git stash') antes de ejecutar '--update'." >&2
        exit 1
    fi

    local old_rev new_rev cur_branch
    old_rev="$(git -C "${PROJECT_ROOT}" rev-parse --short HEAD)"
    cur_branch="$(git -C "${PROJECT_ROOT}" symbolic-ref --short -q HEAD || true)"

    echo " [*] Comprobando actualizaciones en GitHub (${cur_branch:-detached})..."
    git -C "${PROJECT_ROOT}" fetch --tags origin

    if [ -n "${cur_branch}" ]; then
        git -C "${PROJECT_ROOT}" pull --ff-only origin "${cur_branch}"
    else
        local latest_tag
        latest_tag="$(git -C "${PROJECT_ROOT}" describe --tags --abbrev=0 "$(git -C "${PROJECT_ROOT}" rev-list --tags --max-count=1 2>/dev/null)" 2>/dev/null || true)"
        if [ -n "${latest_tag}" ]; then
            git -C "${PROJECT_ROOT}" checkout --quiet "${latest_tag}"
        fi
    fi

    new_rev="$(git -C "${PROJECT_ROOT}" rev-parse --short HEAD)"
    if [ "${old_rev}" = "${new_rev}" ]; then
        echo " [OK] El código ya estaba en la última revisión (${new_rev}). Se verificará la instalación."
    else
        echo " [OK] Código actualizado: ${old_rev} -> ${new_rev}"
        # Re-ejecutar el nuevo install.sh por si el propio instalador recibió mejoras
        export WF_UPDATED_ONCE=1
        if [ ${#ORIGINAL_ARGS[@]} -gt 0 ]; then
            exec "${PROJECT_ROOT}/install.sh" "${ORIGINAL_ARGS[@]}"
        else
            exec "${PROJECT_ROOT}/install.sh" --update
        fi
    fi
}

if [ "${DO_UPDATE}" -eq 1 ]; then
    if [ "${EXPLICIT_MODE}" -eq 0 ]; then
        if [ -f "/usr/local/bin/wallpaper_finder" ] && [ ! -f "${HOME}/.local/bin/wallpaper_finder" ]; then
            MODE="system"
        else
            MODE="user"
        fi
    fi
    if [ "${MODE}" != "user" ] && [ "${MODE}" != "system" ] && [ "${MODE}" != "custom" ]; then
        echo " [ERROR] '--update' solo puede combinarse con --user, --system o --prefix." >&2
        exit 1
    fi
    update_source_repo
fi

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
        local_need_root="0"
        is_dir_writable_or_parent "${CUSTOM_PREFIX}" || local_need_root="1"
        uninstall_from_prefix "${CUSTOM_PREFIX}" "${local_need_root}"
    fi
    echo " [OK] Proceso de desinstalación finalizado."
    exit 0
fi

ensure_build_dependencies

case "${MODE}" in
    user)
        TARGET_PREFIX="${HOME}/.local"
        configure_and_build "${TARGET_PREFIX}"
        cmake --install "${BUILD_DIR}" --prefix "${TARGET_PREFIX}"
        refresh_desktop_caches "${TARGET_PREFIX}" "0"
        offer_missing_runtime_packages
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
        configure_and_build "${TARGET_PREFIX}"
        elevate_cmd cmake --install "${BUILD_DIR}" --prefix "${TARGET_PREFIX}"
        refresh_desktop_caches "${TARGET_PREFIX}" "1"
        refresh_desktop_caches "${HOME}/.local" "0"
        offer_missing_runtime_packages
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
        need_root="0"
        if ! is_dir_writable_or_parent "${CUSTOM_PREFIX}"; then
            need_root="1"
        fi
        configure_and_build "${CUSTOM_PREFIX}"
        run_with_priv "${need_root}" cmake --install "${BUILD_DIR}" --prefix "${CUSTOM_PREFIX}"
        refresh_desktop_caches "${CUSTOM_PREFIX}" "${need_root}"
        offer_missing_runtime_packages
        echo " [OK] WallFinder instalado en ${CUSTOM_PREFIX}"
        ;;

    deb)
        ensure_packaging_tool "dpkg-deb" "dpkg"
        configure_and_build "/usr"
        (cd "${BUILD_DIR}" && cpack -G DEB)
        latest_deb="$(ls -1t "${BUILD_DIR}"/*.deb 2>/dev/null | head -n 1 || true)"
        if [ -z "${latest_deb}" ]; then
            echo " [ERROR] No se generó ningún archivo .deb en ${BUILD_DIR}/" >&2
            exit 1
        fi
        echo " [OK] Paquete .deb generado:"
        echo "   ${latest_deb}"
        echo " Instálalo con: sudo apt install ./build/$(basename "${latest_deb}")"
        ;;

    rpm)
        ensure_packaging_tool "rpmbuild" "rpmbuild"
        configure_and_build "/usr"
        (cd "${BUILD_DIR}" && cpack -G RPM)
        latest_rpm="$(ls -1t "${BUILD_DIR}"/*.rpm 2>/dev/null | head -n 1 || true)"
        if [ -z "${latest_rpm}" ]; then
            echo " [ERROR] No se generó ningún archivo .rpm en ${BUILD_DIR}/" >&2
            exit 1
        fi
        echo " [OK] Paquete .rpm generado:"
        echo "   ${latest_rpm}"
        echo " Instálalo con: sudo dnf install ./build/$(basename "${latest_rpm}")"
        ;;
esac
