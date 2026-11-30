#pragma once

#include <GLFW/glfw3.h>

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <queue>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace wallpaper {

class ThreadPool;

struct TextureInfo {
    GLuint texture_id = 0;
    int width = 0;
    int height = 0;
    int channels = 4;
    size_t vram_bytes = 0;
    bool loaded = false;
    bool failed = false;
    std::chrono::steady_clock::time_point last_accessed{};
};

class TextureCache {
public:
    explicit TextureCache(std::shared_ptr<ThreadPool> thread_pool = nullptr);
    ~TextureCache();

    TextureCache(const TextureCache&) = delete;
    TextureCache& operator=(const TextureCache&) = delete;
    TextureCache(TextureCache&&) noexcept;
    TextureCache& operator=(TextureCache&&) noexcept;

    // Synchronous memory decode & upload (works directly if GL context is current)
    TextureInfo load_from_memory(const std::string& key, const uint8_t* data, size_t size);
    TextureInfo load_from_memory(const std::string& key, const std::string& data);
    TextureInfo load_from_memory(const std::string& key, const std::vector<uint8_t>& data);

    // Asynchronous background download (or disk-cache hit) and decode for thumbnails / full previews
    void request_texture(const std::string& key,
                         const std::string& url,
                         const std::filesystem::path& local_file_hint = {});

    // Queue in-memory raw buffer to be decoded in worker thread
    void queue_decode_from_memory(const std::string& key, std::vector<uint8_t> data);

    // Upload pending textures to OpenGL (must be called from main render thread each frame)
    void process_pending_uploads(size_t max_uploads_per_frame = 8);

    // Frame counter for viewport-priority scheduling (skips off-screen scrolled-past thumbnails)
    void advance_frame() noexcept { current_frame_.fetch_add(1, std::memory_order_relaxed); }

    // Optional callback invoked from worker threads when new uploads are ready (e.g., glfwPostEmptyEvent)
    void set_wakeup_callback(std::function<void()> cb);

    // Disk & VRAM cache configuration
    void set_disk_cache_enabled(bool enabled) noexcept { disk_cache_enabled_.store(enabled, std::memory_order_relaxed); }
    [[nodiscard]] bool is_disk_cache_enabled() const noexcept { return disk_cache_enabled_.load(std::memory_order_relaxed); }
    void set_cache_dir_override(const std::filesystem::path& dir);
    void set_max_vram_bytes(size_t max_bytes) noexcept { max_vram_bytes_.store(max_bytes, std::memory_order_relaxed); }
    [[nodiscard]] size_t vram_usage_bytes() const;
    void prune_disk_cache(size_t max_disk_bytes);

    // Query status
    [[nodiscard]] TextureInfo get_texture(const std::string& key) const;
    [[nodiscard]] bool has_texture(const std::string& key) const;
    [[nodiscard]] bool is_loading(const std::string& key) const;

    // Cache management
    void remove_texture(const std::string& key);
    void evict_full_previews_except(const std::string& keep_key = "");
    void clear();

    [[nodiscard]] size_t size() const;
    [[nodiscard]] size_t pending_count() const;
    [[nodiscard]] size_t in_flight_count() const;

private:
    struct DecodedImage {
        std::string key;
        unsigned char* pixels{nullptr};
        bool allocated_with_new{false};
        int width{0};
        int height{0};
        int channels{4};
        bool success{false};
    };

    std::shared_ptr<ThreadPool> thread_pool_;
    bool owns_thread_pool_{false};

    mutable std::mutex cache_mutex_;
    std::unordered_map<std::string, TextureInfo> textures_;
    std::unordered_set<std::string> in_flight_keys_;
    mutable std::unordered_map<std::string, uint64_t> visibility_frames_;
    size_t total_vram_bytes_{0};

    mutable std::mutex pending_mutex_;
    std::queue<DecodedImage> pending_uploads_;

    mutable std::mutex config_mutex_;
    std::filesystem::path cache_dir_override_;
    std::function<void()> wakeup_cb_;

    std::atomic<uint64_t> current_frame_{1};
    std::atomic<bool> disk_cache_enabled_{true};
    std::atomic<size_t> max_vram_bytes_{192ULL * 1024ULL * 1024ULL};

    static void free_decoded_pixels(DecodedImage& img) noexcept;
    std::filesystem::path resolve_cache_dir() const;
    void notify_wakeup() const;
    void enforce_vram_budget_locked(size_t incoming_bytes, const std::string& protected_key);

    void mark_in_flight(const std::string& key);
    void unmark_in_flight(const std::string& key);
    bool check_in_flight(const std::string& key) const;
    void touch_visibility(const std::string& key) const;
    bool is_recently_visible(const std::string& key, uint64_t max_age_frames = 28) const;
};

} // namespace wallpaper
