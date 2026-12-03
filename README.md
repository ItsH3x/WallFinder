# WallFinder

<p align="center">
  <img src="assets/wallfinder.png" alt="WallFinder Logo" width="140" height="140" />
</p>

<p align="center">
  <b>Explorador, gestor y aplicador nativo de fondos de pantalla de alta resolución.</b><br>
  Multi-sistema operativo (<b>Linux</b>, <b>FreeBSD</b>, <b>macOS</b> y <b>Windows</b>) con soporte nativo para <b>+18 entornos de escritorio y gestores de ventanas</b>.
</p>

<p align="center">
  <a href="https://github.com/ItsH3x/WallFinder/releases/latest"><b>⬇ Descargar última versión (Releases · .deb / .rpm / .tar.gz)</b></a>
  &nbsp;·&nbsp;
  <a href="#2-cómo-actualizar-sin-complicaciones"><b>Cómo actualizar</b></a>
  &nbsp;·&nbsp;
  <a href="#1-instalador-universal-installsh"><b>Compilar desde código</b></a>
</p>

---

## Características Principales

- **Búsqueda de Máxima Precisión (Paridad Wallhaven)**:
  - Conexión directa por HTTP/2 multiplexado con soporte completo para `atleast` (`≥ Mínima` / `= Exacta`), autodetección `Mi pantalla`, rango `TopList` (`1d`–`1y`), `seed` persistente en modo aleatorio, filtro `Sin Arte IA`, `Solo PNG`, búsqueda por similitud (`like:ID`), `@uploader` y `#tags` interactivos.
- **Interfaz Zero-Noise y Confort Visual**:
  - **8 Temas Curados + Modo Personalizado** (selector HSV/HEX, contraste automático WCAG y transición cúbica suave), **vista limpia de galería** con *skeleton cards*, scroll infinito integrado, *overlay toast* efímero con `Reintentar`, **drawer lateral flotante de filtros en 3 pestañas** (`Básico · Color · Contenido`), barra inferior en píldoras (`Escritorio`, `Temas`, `Carpeta`, `↺` + `Ctrl+Z`, tarjeta `?` de atajos) y navegación completa por teclado (`↑↓←→`/`WASD`, `Enter`, `Shift+Enter`, `L`).
  - **Pantalla Completa Zen Multi-Monitor**: abre en el monitor donde está la app, botones para moverse entre monitores (`M`/`Tab`/`1..9`), HUD auto-ocultable tras reposo, rueda para navegar, `Ctrl+Rueda`/doble clic para **Zoom 1:1 con paneo**, simulación de barra de escritorio (`D`) y botones **`Guardar (S)`**, **`Aplicar en este monitor`** y **`En todas`**.
- **Biblioteca Offline, Historial y Automatización (`Favoritos` y `Local`)**:
  - Colección persistente (`favorites.json`), **historial para volver al fondo anterior** (`history.json` + botón `↺` / `Ctrl+Z`), **carpeta de descarga configurable** desde el menú `Escritorio` (`Pantallas` · `Rotación`), borrado seguro con confirmación y asistente 1-clic de temporizador **`systemd --user`** (`wallpaper_finder --apply-random`).
- **Filtro Cromático Perceptual (CIELAB + CIEDE2000)**:
  - Paleta compacta de 12 colores expandible a los **29 colores oficiales de Wallhaven**, modo bicolor, `Monocromo` estricto, temperatura (`Cálidos` / `Fríos`) y luminancia (`Oscuros / OLED` y `Claros`).
- **Automatización, Multi-Monitor y Acento del Sistema**:
  - Selector de monitor individual por pantalla, sincronización automática del color de acento (nativa en KDE Plasma 6 + hook opcional `%c` / `%f` para `matugen` o `pywal`), rotación automática por temporizador y modo CLI silencioso (`wallpaper_finder --apply-random`).
- **Compatibilidad Universal de Escritorios (+18 entornos)**:
  - **Escritorios completos**: **KDE Plasma (5/6)**, **GNOME**, **Cinnamon**, **MATE**, **XFCE (4.12–4.20+)**, **LXQt**, **LXDE**, **Budgie**, **Pantheon**, **COSMIC**, **Deepin (DDE)**, **Enlightenment / Moksha** y **Trinity (TDE)**.
  - **Wayland Compositors**: **Hyprland**, **Sway**, **Niri**, **River**, **Wayfire**, **Labwc**, **dwl** y **Weston** (`awww` / `swww`, `swaymsg`, `hyprpaper`, `wbg`, `swaybg` desacoplado).
  - **Gestores X11**: **i3**, **bspwm**, **awesome**, **dwm**, **openbox**, **fluxbox**, **qtile**, **xmonad**, **icewm** (`feh`, `nitrogen`, `xwallpaper`, `hsetroot`, `fbsetbg`) + soporte para comando personalizado (`custom_wallpaper_command`).
  - **Otros sistemas**: **macOS** (`System Events`) y **Windows 10/11** (`Win32 SystemParametersInfoW` nativo).
- **Alto Rendimiento y Bajo Consumo**:
  - Desarrollado en **C++20** con aceleración por hardware (OpenGL) y renderizado adaptativo (`0% CPU/GPU` en reposo).
  - Conexiones HTTP/2 persistentes con caché TLS/DNS compartida, caché en disco XDG (`~/.cache/wallpaper-finder`), presupuesto inteligente de VRAM (`GL_RGB`) y cero doble descarga en vistas previas 4K/8K.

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

### 1. Instalador universal (`install.sh`)
Compila en modo `Release`, instala el binario, fuentes, iconos `hicolor`/SVG y el acceso directo en el menú de tu escritorio, y refresca las cachés de KDE/GNOME/GTK:

```bash
# Instalar solo para tu usuario en ~/.local (recomendado, no pide contraseña)
./install.sh

# Instalar dependencias automáticamente + instalar para todo el sistema (/usr/local, usa sudo o doas)
./install.sh --deps --system

# Generar paquete nativo .deb (Debian/Ubuntu/Mint) o .rpm (Fedora/openSUSE)
./install.sh --deb
./install.sh --rpm

# Diagnóstico de dependencias / desinstalar
./install.sh --doctor
./install.sh --uninstall
```

### 2. Cómo Actualizar (sin complicaciones)
Al actualizar **no pierdes nada**: se conservan tus ajustes (`~/.config/wallpaper-finder/config.json`), favoritos, historial y carpeta de fondos.

- **Si instalaste desde el código con `./install.sh` (Arch, Gentoo, Void, etc.)**, entra a la carpeta del proyecto y ejecuta:
  ```bash
  cd WallFinder && ./install.sh --update
  ```
  *(Descarga la última versión desde GitHub, recompila y actualiza tu lanzador automáticamente).*

- **Si instalaste con paquete `.deb` (Ubuntu / Debian / Linux Mint / Pop!_OS)**:
  Descarga el `.deb` nuevo en [Releases](https://github.com/ItsH3x/WallFinder/releases/latest) y ejecuta en tu carpeta de descargas:
  ```bash
  sudo apt install ./wallfinder-*.deb
  ```

- **Si instalaste con paquete `.rpm` (Fedora / RHEL / openSUSE)**:
  Descarga el `.rpm` nuevo en [Releases](https://github.com/ItsH3x/WallFinder/releases/latest) y ejecuta en tu carpeta de descargas:
  ```bash
  sudo dnf install ./wallfinder-*.rpm      # Fedora / RHEL
  sudo zypper install ./wallfinder-*.rpm   # openSUSE
  ```

> [!TIP]
> Cuando haya una nueva versión disponible, WallFinder mostrará un aviso discreto (`★ vX.Y.Z`) en la esquina inferior derecha que te lleva directo a la descarga.

### 3. Ejecución rápida portable (sin instalar en el sistema)
```bash
./run.sh
```

### 4. Compilación manual FHS (Gentoo ebuild / PKGBUILD / FreeBSD)
```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr
cmake --build build -j$(nproc)
./build/wallpaper_finder_test
DESTDIR="${D}" cmake --install build
```

---

## Verificación de Releases (Integridad y Firma)

Cada lanzamiento etiquetado (`v*`) se compila automáticamente en limpio en GitHub Actions, pasa todas las pruebas unitarias y adjunta `SHA256SUMS` junto con **GitHub Artifact Attestations (Sigstore)** sin claves privadas manuales:

```bash
# 1. Comprobar integridad SHA-256 de los archivos descargados
sha256sum -c SHA256SUMS

# 2. Comprobar firma criptográfica de procedencia y compilación en GitHub
gh attestation verify wallfinder-*.deb --owner ItsH3x
```

---

## Licencia

Distribuido bajo la licencia MIT.
