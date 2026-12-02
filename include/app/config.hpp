#pragma once

#include "core/models.hpp"
#include <cstddef>
#include <filesystem>
#include <memory>
#include <string>

namespace wallpaper {

class Config {
public:
    Config();

    // Configuration properties
    std::filesystem::path wallpaper_dir;
    ResolutionFilter preferred_resolution{ResolutionFilter::ANY};
    bool dark_mode{true};
    int results_per_page{24};
    int download_concurrency{4};
    bool auto_set_wallpaper{true};
    DesktopEnvironment desktop_environment{DesktopEnvironment::UNKNOWN};
    std::string custom_wallpaper_command; // Opcional: usa %f para inyectar la ruta del fondo
    std::string github_repo{"ItsH3x/WallFinder"};
    bool check_updates_on_startup{true};
    size_t max_vram_cache_mb{192};
    size_t max_disk_cache_mb{256};

    // Preferencias ergonómicas, confort visual, multi-monitor, acento y rotación automática
    bool resolution_at_least{true};
    bool hide_ai_art{false};
    float card_zoom_width{220.0f};
    int theme_atmosphere{0};            // 0..7 = Temas curados (Noche Índigo, Grafito Cálido, OLED, Bosque, Nórdico, Amatista, Espresso, Papel)
    bool custom_bg_enabled{false};      // Modo Full Custom para color de fondo y superficies
    std::string custom_bg_hex{"#141210"};
    bool custom_surface_enabled{false}; // Opcional en Full Custom: color propio para paneles y tarjetas
    std::string custom_surface_hex{"#1d1a17"};
    bool custom_accent_enabled{false};  // Color de acento personalizado (sobre cualquier tema o Full Custom)
    std::string custom_accent_hex{"#7c83ff"};
    bool relaxed_mode{true};            // Cuadrícula más aireada con metadatos silenciosos en hover
    bool auto_hide_fullscreen_hud{true};// Oculta suavemente los controles en pantalla completa tras ~2.5s de reposo
    std::string target_monitor;         // "" = Todos los monitores, o ej. "DP-1", "HDMI-A-1"
    bool sync_accent_color{false};      // Sincroniza el color de acento con el fondo aplicado
    std::string accent_hook_command;    // Hook opcional (ej. "matugen image %f" o "wal -n -q -i %f")
    int auto_rotate_minutes{0};         // 0 = Desactivado, 5, 15, 30, 60...
    int auto_rotate_source{0};          // 0 = Favoritos, 1 = Descargados, 2 = Resultados actuales

    // Singleton access
    static Config& instance();

    // Reset fields to system defaults
    void reset_defaults();

    // Desktop environment getter / setter
    [[nodiscard]] DesktopEnvironment get_desktop_environment() const noexcept { return desktop_environment; }
    void set_desktop_environment(DesktopEnvironment de) noexcept { desktop_environment = de; }

    // Load from disk (uses default path if custom_path is empty)
    bool load(const std::filesystem::path& custom_path = "");

    // Save to disk (uses default path if custom_path is empty)
    bool save(const std::filesystem::path& custom_path = "") const;

    // Detection helpers (Linux/BSD XDG, macOS, Windows)
    static DesktopEnvironment detect_desktop_environment();
    static std::filesystem::path detect_pictures_directory();
    static std::filesystem::path get_default_wallpaper_path();
    static std::filesystem::path get_default_config_path();
    static std::filesystem::path get_cache_directory();
    static std::filesystem::path get_home_directory();

    // JSON serialization
    nlohmann::json to_json() const;
    void from_json(const nlohmann::json& j);
};

} // namespace wallpaper
