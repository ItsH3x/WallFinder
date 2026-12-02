#pragma once

#include "core/models.hpp"

#include <atomic>
#include <chrono>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace wallpaper {

class TextureCache;
class WallpaperSetter;
class WallhavenProvider;
class ThreadPool;

struct FullscreenMonitorOption {
    int glfw_index{0};
    std::string connector;     // ej. "DP-1", "HDMI-A-1"
    std::string short_label;   // ej. "Pantalla 1 · DP-1"
    std::string detail_label;  // ej. "Pantalla 1 — DP-1 · 2560x1440 @ 144Hz"
    bool primary{false};
};

struct ModalCallbacks {
    std::function<void(const std::string& message, bool is_success)> toast_cb;
    std::function<void(const std::string& tag, bool exclude)> on_tag_click;
    std::function<void(const std::string& uploader)> on_uploader_click;
    std::function<void(const std::string& hex_no_hash)> on_color_click;
    std::function<void(const WallpaperItem& item)> on_find_similar;
    std::function<void(const WallpaperItem& item)> on_toggle_favorite;
    std::function<void(const std::filesystem::path& saved_path, const WallpaperItem& item)> on_wallpaper_applied;

    const std::vector<FullscreenMonitorOption>* fs_monitors{nullptr};
    int active_fs_monitor_glfw_index{0};
    std::function<void(int glfw_monitor_index)> on_switch_fs_monitor;
};

class PreviewModal {
public:
    PreviewModal();
    ~PreviewModal() = default;

    void open(const WallpaperItem& item,
              std::shared_ptr<const std::vector<WallpaperItem>> gallery_items = nullptr,
              size_t index = 0,
              std::shared_ptr<WallhavenProvider> provider = nullptr,
              std::shared_ptr<ThreadPool> api_pool = nullptr);

    void close(TextureCache* texture_cache = nullptr);
    [[nodiscard]] bool is_open() const noexcept { return is_open_; }
    [[nodiscard]] bool is_fullscreen() const noexcept { return is_fullscreen_; }
    [[nodiscard]] bool is_busy() const noexcept;
    [[nodiscard]] bool needs_hud_idle_timer() const noexcept { return is_fullscreen_ && fs_hud_visible_alpha_ > 0.02f; }
    void close_fullscreen() noexcept { is_fullscreen_ = false; }

    void render(
        TextureCache& texture_cache,
        WallpaperSetter& wallpaper_setter,
        ThreadPool& thread_pool,
        const ModalCallbacks& callbacks
    );

private:
    struct ActionState {
        std::atomic<bool> in_progress{false};
        std::atomic<float> progress{0.0f};
        std::atomic<bool> last_success{true};
        mutable std::mutex mutex;
        std::string status_text;
        std::string item_id;
        std::chrono::steady_clock::time_point feedback_until{};

        void set_status(const std::string& s, bool ok = true, float show_seconds = 3.5f) {
            std::lock_guard<std::mutex> lock(mutex);
            status_text = s;
            last_success.store(ok, std::memory_order_relaxed);
            feedback_until = std::chrono::steady_clock::now() +
                             std::chrono::milliseconds(static_cast<int>(show_seconds * 1000.0f));
        }
        std::string get_status() const {
            std::lock_guard<std::mutex> lock(mutex);
            return status_text;
        }
        bool has_active_feedback() const {
            std::lock_guard<std::mutex> lock(mutex);
            return !status_text.empty() && std::chrono::steady_clock::now() < feedback_until;
        }
    };

    bool is_open_{false};
    bool request_open_{false};
    bool just_opened_{false};
    bool is_fullscreen_{false};
    bool is_fullscreen_just_opened_{false};
    bool img_press_armed_{false};
    bool fs_bg_press_armed_{false};
    bool fs_wait_mouse_release_{false};

    // Estado Zen en Pantalla Completa: auto-ocultación HUD, zoom/paneo 1:1 y simulación de escritorio
    double fs_last_activity_time_{0.0};
    float fs_last_mouse_x_{-1.0f};
    float fs_last_mouse_y_{-1.0f};
    float fs_hud_visible_alpha_{1.0f};
    float fs_zoom_{1.0f};
    float fs_pan_x_{0.0f};
    float fs_pan_y_{0.0f};
    bool fs_simulate_desktop_{false};

    WallpaperItem item_;
    std::shared_ptr<const std::vector<WallpaperItem>> gallery_;
    size_t current_index_{0};
    std::shared_ptr<WallhavenProvider> provider_;
    std::shared_ptr<ThreadPool> api_pool_;

    mutable std::mutex details_mutex_;
    std::unordered_map<std::string, WallpaperItem> details_cache_;
    std::unordered_set<std::string> details_in_flight_;

    std::shared_ptr<ActionState> action_state_;

    void select_item_at(size_t new_index, TextureCache* texture_cache);
    void request_details_if_needed();
    void sync_enriched_details();
    void start_save_async(WallpaperSetter& wallpaper_setter, ThreadPool& thread_pool, const ModalCallbacks& callbacks);
    void start_apply_async(
        WallpaperSetter& wallpaper_setter,
        ThreadPool& thread_pool,
        const ModalCallbacks& callbacks,
        const std::string& target_monitor_override = ""
    );
    void render_fullscreen_overlay(
        TextureCache& texture_cache,
        WallpaperSetter& wallpaper_setter,
        ThreadPool& thread_pool,
        const ModalCallbacks& callbacks
    );
};

} // namespace wallpaper
