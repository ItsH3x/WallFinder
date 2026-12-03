#pragma once

#include "core/models.hpp"
#include <cstddef>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace wallpaper {

struct SavedFilterPreset {
    std::string name;
    std::string keywords;
    int resolution_idx{0};
    bool resolution_at_least{true};
    std::string custom_resolution;
    std::vector<std::string> ratios;          // ej. {"16x9", "16x10"}
    bool hide_ai_art{false};
    bool only_png{false};
    bool cat_general{true};
    bool cat_anime{true};
    bool cat_people{true};
    bool cat_sketchy{false};
    std::vector<std::string> thematic_tags;   // ej. {"nature", "minimalism"}
    int sort_idx{0};
    int top_range_idx{5};
    std::vector<std::string> palette_colors;  // hasta 5 hex sin '#'
    std::vector<std::string> excluded_colors; // hex sin '#'
    bool palette_strict{true};
    int temperature_idx{0};                   // 0: Todos, 1: Cálidos, 2: Fríos, 3: B/N
    int luminance_idx{0};                     // 0: Cualquiera, 1: Oscuros/OLED, 2: Claros
};

class Config {
public:
    Config();

    // Rutas, red y caché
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

    // Filtros y presets personales
    bool resolution_at_least{true};
    bool hide_ai_art{false};
    float card_zoom_width{220.0f};
    std::vector<SavedFilterPreset> saved_filter_presets;

    // Apariencia y comodidad visual
    int theme_preset{0};                        // 0..7 = Temas curados
    bool custom_theme_enabled{false};           // Activa tema personalizado (fondo y paneles libres)
    std::string custom_background_hex{"#141210"};
    bool custom_panels_enabled{false};          // Color independiente para barras y paneles
    std::string custom_panels_hex{"#1d1a17"};
    bool custom_accent_enabled{false};          // Color de acento personalizado sobre cualquier tema
    std::string custom_accent_hex{"#7c83ff"};
    bool clean_gallery_view{true};              // Vista limpia de galería (oculta detalles hasta hover)
    bool auto_hide_fullscreen_controls{true};   // Oculta controles en pantalla completa tras reposo
    bool pin_filters_panel{false};              // Ancla el panel de filtros en pantallas anchas

    // Escritorio, multi-monitor, integración y cambio automático
    std::string target_monitor;                 // "" = Todas las pantallas, o ej. "DP-1", "HDMI-A-1"
    bool sync_desktop_accent{false};            // Adapta el color de acento del escritorio al fondo aplicado
    std::string post_apply_command;             // Comando opcional tras aplicar (ej. "matugen image %f")
    int slideshow_interval_minutes{0};          // 0 = Apagado, 5, 15, 30, 60...
    int slideshow_source{0};                    // 0 = Favoritos, 1 = Descargados, 2 = Búsqueda actual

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
    static std::filesystem::path expand_user_path(std::string_view raw_input);
    static bool validate_and_resolve_wallpaper_dir(
        std::string_view raw_input,
        std::filesystem::path& out_resolved,
        std::string& out_error,
        bool create_if_missing = false
    );
    static std::string format_display_path(const std::filesystem::path& path);

    // JSON serialization
    nlohmann::json to_json() const;
    void from_json(const nlohmann::json& j);
};

} // namespace wallpaper
