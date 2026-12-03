#pragma once

#include "app/config.hpp"
#include "app/thread_pool.hpp"
#include "core/library_manager.hpp"
#include "core/models.hpp"
#include "core/texture_cache.hpp"
#include "core/wallpaper_setter.hpp"
#include "net/wallhaven_provider.hpp"
#include "net/wallpaper_provider.hpp"
#include "ui/grid_view.hpp"
#include "ui/preview_modal.hpp"
#include "ui/theme.hpp"

#include <GLFW/glfw3.h>

#include <atomic>
#include <chrono>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_set>
#include <vector>

namespace wallpaper {

class UIManager {
public:
    enum class ActiveTab : int {
        Explore = 0,
        Favorites = 1,
        Downloads = 2
    };

    UIManager();
    ~UIManager();

    UIManager(const UIManager&) = delete;
    UIManager& operator=(const UIManager&) = delete;

    bool init(int width = 1280, int height = 820, const char* title = "WallFinder");
    void run();
    void shutdown();

    void trigger_search(bool reset = true, bool immediate = false);
    void load_more();
    void show_toast(const std::string& message, bool is_success = true, float duration_seconds = 3.5f);

    [[nodiscard]] GLFWwindow* get_window() const noexcept { return window_; }

private:
    enum class ToastKind { Info = 0, Success, Warning, Error };

    struct ToastState {
        bool active{false};
        std::string message;
        ToastKind kind{ToastKind::Info};
        bool show_retry{false};
        bool retry_is_load_more{false};
        std::chrono::steady_clock::time_point created_at{};
        std::chrono::steady_clock::time_point expires_at{};
    };

    struct PopupFadeState {
        bool was_open{false};
        std::chrono::steady_clock::time_point opened_at{};
    };

    struct DirPickerState {
        std::mutex mutex;
        bool alive{true};
        bool running{false};
        bool has_result{false};
        std::string selected_path;
    };
    GLFWwindow* window_{nullptr};

    std::shared_ptr<ThreadPool> api_pool_;
    std::shared_ptr<ThreadPool> thread_pool_;
    std::unique_ptr<TextureCache> texture_cache_;
    std::shared_ptr<WallhavenProvider> provider_;
    WallpaperSetter wallpaper_setter_;

    GridView grid_view_;
    PreviewModal preview_modal_;

    // Navegación principal (Explorar / Favoritos / Local)
    ActiveTab active_tab_{ActiveTab::Explore};
    std::atomic<size_t> cached_downloads_count_{0};

    // Estado de búsqueda y filtros
    char search_text_[256]{};
    int selected_resolution_idx_{0};   // 0: Cualquiera, 1: Mi pantalla, 2: 1080p, 3: 1440p, 4: 4K, 5: Ultrawide, 6: Custom
    bool resolution_at_least_{true};   // true: atleast=WxH, false: resolutions=WxH
    int monitor_native_w_{1920};
    int monitor_native_h_{1080};
    std::vector<std::string> selected_ratios_; // Multi-selección de relaciones de aspecto (ej. {"16x9", "16x10"})
    char custom_resolution_[64]{"1920x1080"};

    bool hide_ai_art_{false};
    bool only_png_{false};

    // Categorías base y temáticas combinables
    bool cat_general_{true};
    bool cat_anime_{true};
    bool cat_people_{true};
    bool cat_sketchy_{false};
    bool cat_nature_{false};
    bool cat_gaming_{false};
    bool cat_cyberpunk_{false};
    bool cat_digital_art_{false};
    bool cat_space_{false};
    bool cat_vehicles_{false};
    bool cat_fantasy_{false};
    bool cat_minimalism_{false};
    bool cat_animals_{false};
    bool cat_architecture_{false};

    void clear_thematic_categories() noexcept {
        cat_nature_ = false;
        cat_gaming_ = false;
        cat_cyberpunk_ = false;
        cat_digital_art_ = false;
        cat_space_ = false;
        cat_vehicles_ = false;
        cat_fantasy_ = false;
        cat_minimalism_ = false;
        cat_animals_ = false;
        cat_architecture_ = false;
    }

    int selected_sort_idx_{0};
    int selected_top_range_idx_{5};     // 0: 1d, 1: 1w, 2: 1M, 3: 3M, 4: 6M, 5: 1y
    std::string active_random_seed_;    // Semilla persistida para paginar modo Aleatorio sin duplicados
    std::atomic<int> next_page_{2};
    std::atomic<bool> has_more_{true};
    std::atomic<unsigned> search_generation_{0};
    bool focus_search_{false};
    bool scroll_grid_to_top_{false};
    bool smooth_scroll_to_top_{false};
    std::unordered_set<std::string> loaded_item_ids_;

    float card_zoom_width_{220.0f};

    // Paleta Multi-Color (1 a 5 colores), exclusión y luz
    std::vector<int> selected_color_indices_;   // Hasta 5 índices (1..29) de kColorPresets, ordenados por prioridad
    std::vector<int> excluded_color_indices_;   // Hasta 5 índices (1..29) a evitar (clic derecho en muestra)
    bool palette_strict_{true};                 // true: Precisa (todos), false: Armónica (mejor afinidad)
    bool expand_all_colors_{false};             // false: 12 principales + '+', true: 29 colores oficiales
    int selected_temp_idx_{0};                  // 0: Todos, 1: Cálidos, 2: Fríos, 3: Blanco y negro
    int selected_lum_idx_{0};                   // 0: Cualquier luz, 1: Oscuros / OLED, 2: Claros

    // Panel lateral de filtros ergonómico por pestañas + anclaje + estilos guardados
    enum class FilterDrawerTab : int { Basic = 0, Color = 1, Content = 2 };
    FilterDrawerTab active_filter_tab_{FilterDrawerTab::Basic};
    bool show_filters_{false};
    bool show_save_preset_input_{false};
    char new_preset_name_[64]{};

    [[nodiscard]] int get_basic_filter_count() const noexcept;
    [[nodiscard]] int get_color_filter_count() const noexcept;
    [[nodiscard]] int get_content_filter_count() const noexcept;
    [[nodiscard]] int get_active_filter_count() const noexcept;
    [[nodiscard]] bool is_filters_pinned_active(float viewport_w) const noexcept;

    mutable std::mutex items_mutex_;
    std::vector<WallpaperItem> items_;
    std::shared_ptr<const std::vector<WallpaperItem>> items_snapshot_;
    std::string last_search_error_;
    bool last_search_was_rate_limit_{false};
    std::atomic<bool> is_searching_{false};
    std::atomic<bool> is_loading_more_{false};

    // Transición suave de cuadrícula (~150 ms) al cambiar de pestaña o al llegar resultados
    bool grid_fade_active_{false};
    std::chrono::steady_clock::time_point grid_fade_start_{};
    std::atomic<uint64_t> grid_results_version_{0};
    uint64_t last_seen_grid_version_{0};

    // Acciones rápidas en tarjetas (tracking de IDs aplicando en segundo plano)
    mutable std::mutex applying_mutex_;
    std::unordered_set<std::string> applying_ids_;

    // Multi-Monitor, Integración de escritorio, Cambio automático, Carpeta e Historial
    enum class DesktopTab : int { Displays = 0, Rotation = 1 };
    DesktopTab active_desktop_tab_{DesktopTab::Displays};
    std::vector<MonitorInfo> detected_monitors_;
    char post_apply_cmd_buf_[256]{};
    char wallpaper_dir_buf_[512]{};
    std::string wallpaper_dir_error_;
    bool has_native_dir_picker_{false};
    std::shared_ptr<DirPickerState> dir_picker_state_;
    std::chrono::steady_clock::time_point next_auto_rotate_time_{};
    std::string last_rotated_id_;
    std::atomic<bool> rotation_in_flight_{false};
    bool bg_timer_enabled_{false};

    // Apariencia y personalización visual sin temblores (aplicación al inicio de frame)
    enum class AppearanceTab : int { Themes = 0, Custom = 1, Interface = 2 };
    AppearanceTab active_appearance_tab_{AppearanceTab::Themes};
    float custom_bg_rgb_[3]{0.078f, 0.071f, 0.063f};
    float custom_surface_rgb_[3]{0.114f, 0.102f, 0.090f};
    float custom_accent_rgb_[3]{0.486f, 0.514f, 1.0f};
    bool pending_theme_refresh_{false};
    bool pending_theme_persist_{false};
    bool pending_theme_animate_{false};
    bool theme_prefs_dirty_{false};

    // Transición suave (fade) al cambiar entre temas predefinidos
    bool theme_fade_active_{false};
    std::chrono::steady_clock::time_point theme_fade_start_{};
    float theme_fade_duration_{0.28f};
    theme::ThemePalette theme_fade_from_{};
    theme::ThemePalette theme_fade_to_{};

    // Confirmación segura de eliminación en pestaña Local
    bool has_pending_delete_{false};
    bool request_delete_popup_{false};
    WallpaperItem pending_delete_item_;

    void refresh_monitors();
    void save_user_preferences();
    void sync_theme_pickers_from_config();
    void apply_visual_theme_from_config(bool persist_now = false);
    void request_theme_refresh(bool persist_now = false, bool animate = false);
    void apply_theme_atmosphere(int atmosphere_idx);
    void apply_mood_preset(int preset_id);
    SavedFilterPreset capture_current_filter_preset(const std::string& name) const;
    void apply_saved_filter_preset(const SavedFilterPreset& preset);
    void toggle_ratio_filter(const std::string& api_val);
    [[nodiscard]] bool is_ratio_selected(const std::string& api_val) const;
    void toggle_palette_color(int preset_idx);
    void toggle_excluded_color(int preset_idx);
    void promote_palette_color(size_t pos);
    void apply_current_theme_to_palette();
    void reset_auto_rotate_timer();
    void check_auto_rotation();
    void trigger_random_rotation_async();
    void undo_last_wallpaper_async();
    void quick_apply_item_async(const WallpaperItem& item);
    void quick_save_item_async(const WallpaperItem& item);
    void toggle_favorite_item(const WallpaperItem& item);
    void search_similar_to(const WallpaperItem& item);
    void apply_tag_filter(const std::string& tag, bool exclude);
    void select_closest_color_preset(const std::string& hex_no_hash);
    void refresh_local_tab_items();
    void switch_tab(ActiveTab new_tab, bool force_refresh = false);
    void trigger_grid_fade() noexcept;
    [[nodiscard]] bool can_relax_palette() const noexcept;
    [[nodiscard]] std::string relax_palette_tooltip() const;
    void relax_palette_filters();
    bool apply_wallpaper_dir_input(std::string_view raw_path, bool announce_toast = true);
    void launch_directory_picker_async();
    void process_pending_picked_directory();

    // Overlay toast efímero sobre la galería
    mutable std::mutex toast_mutex_;
    ToastState toast_;
    void show_overlay_toast(
        const std::string& message,
        ToastKind kind,
        float duration_seconds = 3.5f,
        bool show_retry = false,
        bool retry_is_load_more = false
    );
    void dismiss_toast();

    // Fade de entrada (~120 ms) y anclas de popovers inferiores
    PopupFadeState theme_popup_fade_;
    PopupFadeState desktop_popup_fade_;
    PopupFadeState shortcuts_popup_fade_;
    ImVec2 theme_popup_anchor_{};
    ImVec2 desktop_popup_anchor_{};
    ImVec2 shortcuts_popup_anchor_{};
    bool request_shortcuts_popup_{false};

    bool is_monitor_fullscreen_{false};
    bool was_maximized_{false};
    int saved_win_x_{100}, saved_win_y_{100};
    int saved_win_w_{1280}, saved_win_h_{820};
    int active_fs_monitor_idx_{0};
    int initial_fs_monitor_idx_{-1};
    int extra_wakeup_frames_{0};
    std::vector<FullscreenMonitorOption> fs_monitors_;

    void rebuild_fullscreen_monitors();
    [[nodiscard]] int detect_window_glfw_monitor_index();
    void switch_fullscreen_monitor(int glfw_idx);
    void set_monitor_fullscreen(bool enable);

    // Debounce y throttling de búsquedas
    std::atomic<bool> search_pending_{false};
    std::atomic<bool> search_pending_reset_{true};
    std::chrono::steady_clock::time_point search_debounce_deadline_{};
    std::chrono::steady_clock::time_point last_load_more_time_{};
    void execute_search(bool reset = true);
    void process_pending_search();

    // Logo de marca (versión oscura y versión clara con mipmaps alpha-weighted)
    unsigned int logo_texture_id_{0};
    int logo_width_{0};
    int logo_height_{0};
    unsigned int logo_light_texture_id_{0};
    int logo_light_width_{0};
    int logo_light_height_{0};
    void load_brand_logo();

    // Verificación de versiones en GitHub
    std::atomic<bool> update_checked_{false};
    std::atomic<bool> update_available_{false};
    mutable std::mutex update_mutex_;
    std::string latest_version_tag_;
    std::string release_url_;
    void check_for_updates_async();

    void setup_style_metrics();
    void sync_style_colors();
    void load_fonts();
    void load_window_icon();
    SearchQuery build_query(int page) const;
    void reset_filters();
    void render_ui();
    void render_top_bar();
    void render_active_chips_bar();
    void render_filters_tab_basic();
    void render_filters_tab_color();
    void render_filters_tab_content();
    void render_filters_drawer();
    void render_status_bar();
    void render_gallery_toast_overlay(ImVec2 gallery_min, ImVec2 gallery_max);
    void render_visual_comfort_popup();
    void render_desktop_automation_popup();
    void render_shortcuts_help_popup();
    void render_delete_confirm_modal();
};

} // namespace wallpaper
