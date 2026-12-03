#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace wallpaper::platform {

// Obtiene la ruta absoluta del binario en ejecución (Linux, FreeBSD, NetBSD, macOS, Windows)
[[nodiscard]] std::filesystem::path get_executable_path();

// Directorios de datos del sistema respetando XDG_DATA_HOME, XDG_DATA_DIRS, /usr/local/share, NixOS, macOS y Windows
[[nodiscard]] std::vector<std::filesystem::path> get_system_data_dirs();

// Localiza la carpeta 'assets' en compilaciones locales, instalaciones FHS (/usr/share, /usr/local/share), NixOS o bundles
[[nodiscard]] std::filesystem::path find_assets_directory();

// Directorios de fuentes multi-distribución (Gentoo, Debian, Arch, Fedora, openSUSE, Alpine, Void, NixOS, BSD, macOS, Windows)
[[nodiscard]] std::vector<std::filesystem::path> get_font_search_directories();

// Busca un archivo de fuente por lista de nombres candidatos en todos los directorios del sistema
[[nodiscard]] std::filesystem::path find_system_font(const std::vector<std::string_view>& filenames);

// Localiza un ejecutable en PATH o rutas estándar multi-SO (/usr/bin, /usr/local/bin, /usr/pkg/bin, NixOS, Homebrew)
[[nodiscard]] std::string find_executable(std::string_view name);

// Comprueba si una ruta es un archivo regular ejecutable
[[nodiscard]] bool is_executable_file(const std::filesystem::path& path);

// Escapa un argumento de forma segura para shells POSIX (/bin/sh)
[[nodiscard]] std::string escape_shell_arg(std::string_view arg);

// Detecta el archivo bundle de certificados CA TLS en distintas distribuciones Linux y BSD
[[nodiscard]] std::string detect_ca_bundle_path();

// Abre una carpeta local o URL externa de forma nativa sin depender exclusivamente de xdg-open
bool open_external(const std::string& target_path_or_url);

// Indica si existe un selector gráfico de carpetas nativo (kdialog/zenity/qarma)
[[nodiscard]] bool has_directory_picker();

// Abre un diálogo nativo de selección de carpeta en Linux/BSD; devuelve false si cancela o no hay selector
[[nodiscard]] bool pick_directory_dialog(const std::filesystem::path& initial_dir, std::string& out_selected_path);

} // namespace wallpaper::platform
