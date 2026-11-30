#pragma once

#include "core/models.hpp"

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <string>

namespace wallpaper {

class TextureCache;
class WallpaperSetter;
class ThreadPool;

class PreviewModal {
public:
    PreviewModal();
    ~PreviewModal() = default;

    void open(const WallpaperItem& item);
    void close(TextureCache* texture_cache = nullptr);
    [[nodiscard]] bool is_open() const noexcept { return is_open_; }
    [[nodiscard]] bool is_fullscreen() const noexcept { return is_fullscreen_; }
    [[nodiscard]] bool is_busy() const noexcept;
    void close_fullscreen() noexcept { is_fullscreen_ = false; }

    void render(
        TextureCache& texture_cache,
        WallpaperSetter& wallpaper_setter,
        ThreadPool& thread_pool,
        std::function<void(const std::string& message, bool is_success)> toast_cb
    );

private:
    struct ActionState {
        std::atomic<bool> in_progress{false};
        std::atomic<float> progress{0.0f};
        mutable std::mutex mutex;
        std::string status_text;
        std::string item_id;

        void set_status(const std::string& s) {
            std::lock_guard<std::mutex> lock(mutex);
            status_text = s;
        }
        std::string get_status() const {
            std::lock_guard<std::mutex> lock(mutex);
            return status_text;
        }
    };

    bool is_open_{false};
    bool request_open_{false};
    bool just_opened_{false};
    bool is_fullscreen_{false};
    bool is_fullscreen_just_opened_{false};
    WallpaperItem item_;

    std::shared_ptr<ActionState> action_state_;

    void render_fullscreen_overlay(TextureCache& texture_cache);
};

} // namespace wallpaper
