# WallFinder

<p align="center">
  <img src="assets/wallfinder.png" alt="WallFinder Logo" width="140" height="140" />
</p>

<p align="center">
  <b>Explorador, gestor y aplicador nativo de fondos de pantalla de alta resolución.</b><br>
  Multi-sistema operativo (<b>Linux</b>, <b>FreeBSD</b>, <b>macOS</b> y <b>Windows</b>) con soporte nativo para <b>+18 entornos de escritorio y gestores de ventanas</b>.
</p>

---

## Características Principales

- **Búsqueda Avanzada**: Conexión directa por HTTP/2 multiplexado con el catálogo de Wallhaven.
- **Filtro Cromático Perceptual (CIELAB + CIEDE2000)**:
  - Detección perceptual calibrada, modo bicolor y filtros por temperatura cromática.
- **Compatibilidad Universal de Escritorios (+18 entornos)**:
  - **Escritorios completos**: **KDE Plasma (5/6)**, **GNOME**, **Cinnamon**, **MATE**, **XFCE (4.12–4.20+)**, **LXQt**, **LXDE**, **Budgie**, **Pantheon**, **COSMIC**, **Deepin (DDE)**, **Enlightenment / Moksha** y **Trinity (TDE)**.
  - **Wayland Compositors**: **Hyprland**, **Sway**, **Niri**, **River**, **Wayfire**, **Labwc**, **dwl** y **Weston** (`awww` / `swww`, `swaymsg`, `hyprpaper`, `wbg`, `swaybg` desacoplado).
  - **Gestores X11**: **i3**, **bspwm**, **awesome**, **dwm**, **openbox**, **fluxbox**, **qtile**, **xmonad**, **icewm** (`feh`, `nitrogen`, `xwallpaper`, `hsetroot`, `fbsetbg`) + soporte para comando personalizado (`custom_wallpaper_command`).
  - **Otros sistemas**: **macOS** (`System Events`) y **Windows 10/11** (`Win32 SystemParametersInfoW` nativo).
- **Alto Rendimiento y Bajo Consumo**:
  - Desarrollado en **C++20** con aceleración por hardware (OpenGL) y renderizado adaptativo (`0% CPU/GPU` en reposo).
  - Conexiones HTTP/2 persistentes con caché TLS/DNS compartida, caché en disco XDG (`~/.cache/wallpaper-finder`), presupuesto inteligente de VRAM y cero doble descarga en vistas previas 4K/8K.

---

## Dependencias por Sistema Operativo / Distribución

### Gentoo Linux (OpenRC / systemd, glibc / musl)
```bash
sudo emerge --ask dev-build/cmake net-misc/curl media-libs/glfw dev-cpp/nlohmann_json
```

### Debian / Ubuntu / Linux Mint / Devuan / Raspberry Pi OS
```bash
sudo apt update
sudo apt install build-essential cmake pkg-config libcurl4-openssl-dev libglfw3-dev nlohmann-json3-dev libgl1-mesa-dev
```

### Arch Linux / CachyOS / Manjaro / Artix
```bash
sudo pacman -S --needed base-devel cmake pkgconf curl glfw nlohmann-json
```

### Fedora / RHEL / AlmaLinux / Rocky Linux
```bash
sudo dnf install gcc-c++ cmake pkgconf-pkg-config libcurl-devel glfw-devel json-devel mesa-libGL-devel
```

### openSUSE (Tumbleweed / Leap)
```bash
sudo zypper install gcc-c++ cmake pkg-config libcurl-devel glfw-devel nlohmann_json-devel Mesa-libGL-devel
```

### Void Linux
```bash
sudo xbps-install -S base-devel cmake pkg-config libcurl-devel glfw-devel nlohmann-json MesaLib-devel
```

### Alpine Linux (musl)
```bash
sudo apk add build-base cmake pkgconf curl-dev glfw-dev nlohmann-json mesa-dev
```

### NixOS
```bash
nix-shell -p cmake pkg-config curl glfw nlohmann_json libGL
```

### FreeBSD
```bash
sudo pkg install cmake pkgconf curl glfw nlohmann-json mesa-libs
```

### macOS (Homebrew)
```bash
brew install cmake pkg-config curl glfw nlohmann-json
```

### Windows (MSYS2 / MinGW64 o vcpkg)
```bash
pacman -S mingw-w64-x86_64-toolchain mingw-w64-x86_64-cmake mingw-w64-x86_64-curl mingw-w64-x86_64-glfw mingw-w64-x86_64-nlohmann-json
```

---

## Compilación, Ejecución e Instalación

### 1. Ejecución rápida automática
```bash
chmod +x run.sh
./run.sh
```

### 2. Instalación en el menú de aplicaciones del usuario (`~/.local`)
Instala el binario, iconos escalables/hicolor y el lanzador `.desktop` estándar FHS sin requerir permisos de administrador:
```bash
./run.sh --install-local
```

### 3. Compilación manual e instalación FHS / Empaquetado (`.deb` / `.rpm`)
```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j$(nproc)

# Ejecutar pruebas automatizadas
./build/wallpaper_finder_test

# (Opcional) Generar paquete instalable .deb en Debian/Ubuntu/Mint
cd build && cpack -G DEB
```

---

## Licencia

Distribuido bajo la licencia MIT.
