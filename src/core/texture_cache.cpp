#include "core/texture_cache.hpp"
#include "app/config.hpp"
#include "app/thread_pool.hpp"
#include "core/wallpaper_setter.hpp"
#include "net/http_client.hpp"

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"
#pragma GCC diagnostic pop

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <fstream>

namespace wallpaper {

namespace {

constexpr int kMaxPreviewTexW = 3840;
constexpr int kMaxPreviewTexH = 2160;

bool is_full_preview_key(std::string_view key) {
    return key.size() > 5 && key.substr(key.size() - 5) == "_full";
}

std::string sanitize_cache_key(std::string_view key) {
    std::string out;
    out.reserve(key.size());
    for (char c : key) {
        if (std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-') {
            out.push_back(c);
        } else {
            out.push_back('_');
        }
    }
    return out.empty() ? "item" : out;
}

bool read_file_bytes(const std::filesystem::path& path, std::vector<uint8_t>& out) {
    std::error_code ec;
    if (!std::filesystem::exists(path, ec) || !std::filesystem::is_regular_file(path, ec)) {
        return false;
    }
    auto sz = std::filesystem::file_size(path, ec);
    if (ec || sz == 0 || sz > 128ULL * 1024ULL * 1024ULL) {
        return false;
    }
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs.is_open()) {
        return false;
    }
    out.resize(static_cast<size_t>(sz));
    ifs.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(sz));
    return ifs.good() || ifs.gcount() == static_cast<std::streamsize>(sz);
}

void write_file_atomic(const std::filesystem::path& path, const void* data, size_t size) {
    if (!data || size == 0) return;
    std::error_code ec;
    if (path.has_parent_path()) {
        std::filesystem::create_directories(path.parent_path(), ec);
        if (ec) return;
    }
    static std::atomic<uint64_t> tmp_seq{0};
    std::filesystem::path tmp = path;
    tmp += ".tmp." + std::to_string(tmp_seq.fetch_add(1, std::memory_order_relaxed) + 1);
    {
        std::ofstream ofs(tmp, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) return;
        ofs.write(static_cast<const char*>(data), static_cast<std::streamsize>(size));
        if (!ofs.good()) {
            ofs.close();
            std::filesystem::remove(tmp, ec);
            return;
        }
    }
    std::filesystem::rename(tmp, path, ec);
    if (ec) {
        std::filesystem::remove(tmp, ec);
    }
}

// Reescalado bilineal ligero en hilo worker cuando una imagen supera 4K (ej. 5K/8K)
unsigned char* downscale_bilinear(const unsigned char* src, int src_w, int src_h, int channels,
                                  int dst_w, int dst_h) {
    if (!src || dst_w <= 0 || dst_h <= 0) return nullptr;
    auto* dst = new (std::nothrow) unsigned char[static_cast<size_t>(dst_w) * static_cast<size_t>(dst_h) * static_cast<size_t>(channels)];
    if (!dst) return nullptr;

    const float x_ratio = static_cast<float>(src_w - 1) / static_cast<float>(std::max(1, dst_w - 1));
    const float y_ratio = static_cast<float>(src_h - 1) / static_cast<float>(std::max(1, dst_h - 1));

    for (int y = 0; y < dst_h; ++y) {
        float sy = static_cast<float>(y) * y_ratio;
        int y0 = static_cast<int>(sy);
        int y1 = std::min(y0 + 1, src_h - 1);
        float fy = sy - static_cast<float>(y0);

        const unsigned char* row0 = src + static_cast<size_t>(y0) * static_cast<size_t>(src_w) * static_cast<size_t>(channels);
        const unsigned char* row1 = src + static_cast<size_t>(y1) * static_cast<size_t>(src_w) * static_cast<size_t>(channels);
        unsigned char* drow = dst + static_cast<size_t>(y) * static_cast<size_t>(dst_w) * static_cast<size_t>(channels);

        for (int x = 0; x < dst_w; ++x) {
            float sx = static_cast<float>(x) * x_ratio;
            int x0 = static_cast<int>(sx);
            int x1 = std::min(x0 + 1, src_w - 1);
            float fx = sx - static_cast<float>(x0);

            const unsigned char* p00 = row0 + static_cast<size_t>(x0) * static_cast<size_t>(channels);
            const unsigned char* p10 = row0 + static_cast<size_t>(x1) * static_cast<size_t>(channels);
            const unsigned char* p01 = row1 + static_cast<size_t>(x0) * static_cast<size_t>(channels);
            const unsigned char* p11 = row1 + static_cast<size_t>(x1) * static_cast<size_t>(channels);

            float w00 = (1.0f - fx) * (1.0f - fy);
            float w10 = fx * (1.0f - fy);
            float w01 = (1.0f - fx) * fy;
            float w11 = fx * fy;

            unsigned char* out_px = drow + static_cast<size_t>(x) * static_cast<size_t>(channels);
            for (int c = 0; c < channels; ++c) {
                float val = static_cast<float>(p00[c]) * w00 +
                            static_cast<float>(p10[c]) * w10 +
                            static_cast<float>(p01[c]) * w01 +
                            static_cast<float>(p11[c]) * w11;
                out_px[c] = static_cast<unsigned char>(std::clamp(val + 0.5f, 0.0f, 255.0f));
            }
        }
    }
    return dst;
}

bool decode_buffer_smart(const uint8_t* data, size_t size,
                         unsigned char*& out_pixels, bool& out_new_alloc,
                         int& out_w, int& out_h, int& out_channels,
                         int max_w, int max_h) {
    out_pixels = nullptr;
    out_new_alloc = false;
    out_w = 0;
    out_h = 0;
    out_channels = 3;

    if (!data || size == 0) return false;

    int info_w = 0, info_h = 0, info_comp = 0;
    int desired_channels = 3;
    if (stbi_info_from_memory(reinterpret_cast<const stbi_uc*>(data), static_cast<int>(size), &info_w, &info_h, &info_comp)) {
        // Usar 4 canales solo si la imagen tiene canal alfa real (RGBA / Grey+Alpha); ahorra 25% de RAM y VRAM en JPEGs
        desired_channels = (info_comp == 4 || info_comp == 2) ? 4 : 3;
    } else {
        desired_channels = 4;
    }

    int orig_comp = 0;
    unsigned char* raw = stbi_load_from_memory(
        reinterpret_cast<const stbi_uc*>(data),
        static_cast<int>(size),
        &out_w, &out_h, &orig_comp, desired_channels
    );
    if (!raw || out_w <= 0 || out_h <= 0) {
        if (raw) stbi_image_free(raw);
        return false;
    }
    out_channels = desired_channels;

    if (max_w > 0 && max_h > 0 && (out_w > max_w || out_h > max_h)) {
        float scale = std::min(
            static_cast<float>(max_w) / static_cast<float>(out_w),
            static_cast<float>(max_h) / static_cast<float>(out_h)
        );
        int dst_w = std::max(1, static_cast<int>(static_cast<float>(out_w) * scale));
        int dst_h = std::max(1, static_cast<int>(static_cast<float>(out_h) * scale));
        unsigned char* scaled = downscale_bilinear(raw, out_w, out_h, out_channels, dst_w, dst_h);
        if (scaled) {
            stbi_image_free(raw);
            out_pixels = scaled;
            out_new_alloc = true;
            out_w = dst_w;
            out_h = dst_h;
            return true;
        }
    }

    out_pixels = raw;
    out_new_alloc = false;
    return true;
}

GLuint upload_gl_texture(const unsigned char* pixels, int width, int height, int channels) {
    if (glfwGetCurrentContext() == nullptr || !pixels || width <= 0 || height <= 0) {
        return 0;
    }
    GLenum fmt = (channels == 4) ? GL_RGBA : GL_RGB;
    GLuint tex_id = 0;
    glGenTextures(1, &tex_id);
    glBindTexture(GL_TEXTURE_2D, tex_id);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, static_cast<GLint>(fmt), width, height, 0, fmt, GL_UNSIGNED_BYTE, pixels);
    glBindTexture(GL_TEXTURE_2D, 0);
    return tex_id;
}

} // namespace

TextureCache::TextureCache(std::shared_ptr<ThreadPool> thread_pool)
    : thread_pool_(std::move(thread_pool)) {
    max_vram_bytes_.store(Config::instance().max_vram_cache_mb * 1024ULL * 1024ULL, std::memory_order_relaxed);
    if (!thread_pool_) {
        size_t hw = std::thread::hardware_concurrency();
        size_t workers = std::clamp<size_t>(hw > 0 ? hw : 4, 4, 8);
        thread_pool_ = std::make_shared<ThreadPool>(workers);
        owns_thread_pool_ = true;
    }
}

TextureCache::~TextureCache() {
    if (owns_thread_pool_ && thread_pool_) {
        thread_pool_->shutdown();
    }
    clear();
}

TextureCache::TextureCache(TextureCache&& other) noexcept {
    std::scoped_lock lock(other.cache_mutex_, other.pending_mutex_, other.config_mutex_);
    thread_pool_ = std::move(other.thread_pool_);
    owns_thread_pool_ = other.owns_thread_pool_;
    other.owns_thread_pool_ = false;
    textures_ = std::move(other.textures_);
    in_flight_keys_ = std::move(other.in_flight_keys_);
    visibility_frames_ = std::move(other.visibility_frames_);
    total_vram_bytes_ = other.total_vram_bytes_;
    other.total_vram_bytes_ = 0;
    pending_uploads_ = std::move(other.pending_uploads_);
    cache_dir_override_ = std::move(other.cache_dir_override_);
    wakeup_cb_ = std::move(other.wakeup_cb_);
    current_frame_.store(other.current_frame_.load());
    disk_cache_enabled_.store(other.disk_cache_enabled_.load());
    max_vram_bytes_.store(other.max_vram_bytes_.load());
}

TextureCache& TextureCache::operator=(TextureCache&& other) noexcept {
    if (this != &other) {
        clear();
        std::scoped_lock lock(cache_mutex_, other.cache_mutex_, pending_mutex_, other.pending_mutex_, config_mutex_, other.config_mutex_);
        thread_pool_ = std::move(other.thread_pool_);
        owns_thread_pool_ = other.owns_thread_pool_;
        other.owns_thread_pool_ = false;
        textures_ = std::move(other.textures_);
        in_flight_keys_ = std::move(other.in_flight_keys_);
        visibility_frames_ = std::move(other.visibility_frames_);
        total_vram_bytes_ = other.total_vram_bytes_;
        other.total_vram_bytes_ = 0;
        pending_uploads_ = std::move(other.pending_uploads_);
        cache_dir_override_ = std::move(other.cache_dir_override_);
        wakeup_cb_ = std::move(other.wakeup_cb_);
        current_frame_.store(other.current_frame_.load());
        disk_cache_enabled_.store(other.disk_cache_enabled_.load());
        max_vram_bytes_.store(other.max_vram_bytes_.load());
    }
    return *this;
}

void TextureCache::free_decoded_pixels(DecodedImage& img) noexcept {
    if (!img.pixels) return;
    if (img.allocated_with_new) {
        delete[] img.pixels;
    } else {
        stbi_image_free(img.pixels);
    }
    img.pixels = nullptr;
}

void TextureCache::set_wakeup_callback(std::function<void()> cb) {
    std::lock_guard<std::mutex> lock(config_mutex_);
    wakeup_cb_ = std::move(cb);
}

void TextureCache::set_cache_dir_override(const std::filesystem::path& dir) {
    std::lock_guard<std::mutex> lock(config_mutex_);
    cache_dir_override_ = dir;
}

std::filesystem::path TextureCache::resolve_cache_dir() const {
    std::lock_guard<std::mutex> lock(config_mutex_);
    if (!cache_dir_override_.empty()) {
        return cache_dir_override_;
    }
    return Config::get_cache_directory();
}

void TextureCache::notify_wakeup() const {
    std::function<void()> cb;
    {
        std::lock_guard<std::mutex> lock(config_mutex_);
        cb = wakeup_cb_;
    }
    if (cb) {
        cb();
    }
}

size_t TextureCache::vram_usage_bytes() const {
    std::lock_guard<std::mutex> lock(cache_mutex_);
    return total_vram_bytes_;
}

void TextureCache::prune_disk_cache(size_t max_disk_bytes) {
    if (max_disk_bytes == 0) return;
    std::filesystem::path base = resolve_cache_dir();
    if (base.empty()) return;

    struct DiskEntry {
        std::filesystem::path path;
        uint64_t size{0};
        std::filesystem::file_time_type mtime{};
    };

    std::vector<DiskEntry> entries;
    uint64_t total_bytes = 0;
    std::error_code ec;

    for (const char* sub : { "thumbs", "previews" }) {
        std::filesystem::path dir = base / sub;
        if (!std::filesystem::exists(dir, ec)) continue;
        for (const auto& dent : std::filesystem::directory_iterator(dir, ec)) {
            if (ec) break;
            if (!dent.is_regular_file(ec)) continue;
            auto sz = dent.file_size(ec);
            if (ec) continue;
            auto mt = dent.last_write_time(ec);
            entries.push_back(DiskEntry{dent.path(), sz, mt});
            total_bytes += sz;
        }
    }

    if (total_bytes <= max_disk_bytes) {
        return;
    }

    std::sort(entries.begin(), entries.end(), [](const DiskEntry& a, const DiskEntry& b) {
        return a.mtime < b.mtime;
    });

    const uint64_t target_bytes = (max_disk_bytes * 80ULL) / 100ULL;
    for (const auto& e : entries) {
        if (total_bytes <= target_bytes) break;
        std::filesystem::remove(e.path, ec);
        if (!ec) {
            total_bytes = (total_bytes > e.size) ? (total_bytes - e.size) : 0;
        }
    }
}

TextureInfo TextureCache::load_from_memory(const std::string& key, const uint8_t* data, size_t size) {
    if (!data || size == 0) {
        return TextureInfo{};
    }

    unsigned char* pixels = nullptr;
    bool new_alloc = false;
    int width = 0, height = 0, channels = 3;
    if (!decode_buffer_smart(data, size, pixels, new_alloc, width, height, channels, 0, 0)) {
        return TextureInfo{};
    }

    TextureInfo info;
    info.width = width;
    info.height = height;
    info.channels = channels;
    info.vram_bytes = static_cast<size_t>(width) * static_cast<size_t>(height) * static_cast<size_t>(channels);
    info.loaded = true;
    info.last_accessed = std::chrono::steady_clock::now();
    info.texture_id = upload_gl_texture(pixels, width, height, channels);

    if (new_alloc) delete[] pixels;
    else stbi_image_free(pixels);

    {
        std::lock_guard<std::mutex> lock(cache_mutex_);
        auto prev = textures_.find(key);
        if (prev != textures_.end()) {
            if (prev->second.texture_id != 0 && glfwGetCurrentContext() != nullptr) {
                glDeleteTextures(1, &prev->second.texture_id);
            }
            total_vram_bytes_ -= std::min(total_vram_bytes_, prev->second.vram_bytes);
        }
        enforce_vram_budget_locked(info.vram_bytes, key);
        total_vram_bytes_ += info.vram_bytes;
        textures_[key] = info;
    }

    return info;
}

TextureInfo TextureCache::load_from_memory(const std::string& key, const std::string& data) {
    return load_from_memory(key, reinterpret_cast<const uint8_t*>(data.data()), data.size());
}

TextureInfo TextureCache::load_from_memory(const std::string& key, const std::vector<uint8_t>& data) {
    return load_from_memory(key, data.data(), data.size());
}

void TextureCache::request_texture(const std::string& key,
                                   const std::string& url,
                                   const std::filesystem::path& local_file_hint) {
    if (key.empty() || (url.empty() && local_file_hint.empty())) {
        return;
    }

    touch_visibility(key);

    {
        std::lock_guard<std::mutex> lock(cache_mutex_);
        auto it = textures_.find(key);
        if (it != textures_.end()) {
            if (it->second.loaded || it->second.failed) {
                it->second.last_accessed = std::chrono::steady_clock::now();
                return;
            }
        }
    }

    if (check_in_flight(key)) {
        return;
    }

    mark_in_flight(key);

    if (!thread_pool_ || thread_pool_->is_stopped()) {
        unmark_in_flight(key);
        return;
    }

    const bool is_full = is_full_preview_key(key);
    const TaskPriority prio = is_full ? TaskPriority::High : TaskPriority::Normal;

    auto pool = thread_pool_;
    thread_pool_->enqueue_priority(prio, /*lifo=*/true, [this, pool, key, url, local_file_hint, is_full]() {
        auto is_cancelled = [&pool]() -> bool {
            return !pool || pool->is_stopped();
        };

        // Abortar al instante si la app está cerrando o la miniatura salió de vista
        if (is_cancelled() || (!is_full && !is_recently_visible(key))) {
            unmark_in_flight(key);
            return;
        }

        // Handle HTTP persistente por hilo worker: reutiliza sockets HTTP/2 y sesiones TLS
        thread_local HttpClient tl_client;
        tl_client.set_timeout(is_full ? 25 : 10);

        std::vector<uint8_t> raw_bytes;
        const bool use_disk = disk_cache_enabled_.load(std::memory_order_relaxed);

        if (is_full) {
            // 1. Intentar leer primero de la carpeta de fondos del usuario si ya estaba guardado
            if (!local_file_hint.empty()) {
                (void)read_file_bytes(local_file_hint, raw_bytes);
            }

            // 2. Intentar leer/escribir en caché de vistas previas (evita doble descarga al Guardar/Aplicar)
            std::filesystem::path preview_cache_file;
            if (use_disk) {
                std::filesystem::path custom_base = resolve_cache_dir();
                preview_cache_file = custom_base / "previews" / ("full_" + sanitize_cache_key(key.substr(0, key.size() - 5)) + ".bin");
                if (raw_bytes.empty()) {
                    (void)read_file_bytes(preview_cache_file, raw_bytes);
                }
            }

            if (raw_bytes.empty() && !url.empty() && !is_cancelled()) {
                if (use_disk && !preview_cache_file.empty()) {
                    if (tl_client.download_file(url, preview_cache_file, nullptr, is_cancelled)) {
                        (void)read_file_bytes(preview_cache_file, raw_bytes);
                    }
                } else {
                    HttpResponse resp = tl_client.get(url, {}, is_cancelled);
                    if (resp.success && !resp.body.empty()) {
                        raw_bytes.assign(resp.body.begin(), resp.body.end());
                    }
                }
            }
        } else {
            // Miniatura de cuadrícula (remota con caché en disco o archivo local en pestaña Descargados)
            std::filesystem::path thumb_cache_file;
            if (use_disk) {
                thumb_cache_file = resolve_cache_dir() / "thumbs" / ("thumb_" + sanitize_cache_key(key) + ".bin");
                (void)read_file_bytes(thumb_cache_file, raw_bytes);
            }

            if (raw_bytes.empty() && !url.empty() && !is_cancelled()) {
                HttpResponse resp = tl_client.get(url, {}, is_cancelled);
                if (resp.success && !resp.body.empty()) {
                    if (use_disk && !thumb_cache_file.empty()) {
                        write_file_atomic(thumb_cache_file, resp.body.data(), resp.body.size());
                    }
                    raw_bytes.assign(resp.body.begin(), resp.body.end());
                }
            }

            if (raw_bytes.empty() && !local_file_hint.empty() && !is_cancelled()) {
                (void)read_file_bytes(local_file_hint, raw_bytes);
            }
        }

        if (is_cancelled()) {
            unmark_in_flight(key);
            return;
        }

        if (raw_bytes.empty()) {
            {
                std::lock_guard<std::mutex> lock(pending_mutex_);
                pending_uploads_.push(DecodedImage{key, nullptr, false, 0, 0, 4, false});
            }
            notify_wakeup();
            return;
        }

        unsigned char* pixels = nullptr;
        bool new_alloc = false;
        int width = 0, height = 0, channels = 3;
        const int cap_w = is_full ? kMaxPreviewTexW : (!local_file_hint.empty() ? 640 : 0);
        const int cap_h = is_full ? kMaxPreviewTexH : (!local_file_hint.empty() ? 360 : 0);
        bool decoded = decode_buffer_smart(
            raw_bytes.data(),
            raw_bytes.size(),
            pixels,
            new_alloc,
            width,
            height,
            channels,
            cap_w,
            cap_h
        );

        {
            std::lock_guard<std::mutex> lock(pending_mutex_);
            if (decoded && pixels) {
                pending_uploads_.push(DecodedImage{key, pixels, new_alloc, width, height, channels, true});
            } else {
                pending_uploads_.push(DecodedImage{key, nullptr, false, 0, 0, 4, false});
            }
        }
        notify_wakeup();
    });
}

void TextureCache::queue_decode_from_memory(const std::string& key, std::vector<uint8_t> data) {
    if (key.empty() || data.empty()) {
        return;
    }

    if (has_texture(key) || check_in_flight(key)) {
        return;
    }

    mark_in_flight(key);

    if (!thread_pool_ || thread_pool_->is_stopped()) {
        unmark_in_flight(key);
        return;
    }

    thread_pool_->enqueue([this, key, buf = std::move(data)]() {
        unsigned char* pixels = nullptr;
        bool new_alloc = false;
        int width = 0, height = 0, channels = 3;
        bool ok = decode_buffer_smart(buf.data(), buf.size(), pixels, new_alloc, width, height, channels, 0, 0);

        {
            std::lock_guard<std::mutex> lock(pending_mutex_);
            if (ok && pixels) {
                pending_uploads_.push(DecodedImage{key, pixels, new_alloc, width, height, channels, true});
            } else {
                pending_uploads_.push(DecodedImage{key, nullptr, false, 0, 0, 4, false});
            }
        }
        notify_wakeup();
    });
}

void TextureCache::enforce_vram_budget_locked(size_t incoming_bytes, const std::string& protected_key) {
    // Evitar crecimiento indefinido de visibility_frames_ en sesiones largas de exploración
    if (visibility_frames_.size() > 1024) {
        const uint64_t now_f = current_frame_.load(std::memory_order_relaxed);
        for (auto vit = visibility_frames_.begin(); vit != visibility_frames_.end(); ) {
            if (now_f > vit->second && (now_f - vit->second) > 600) {
                vit = visibility_frames_.erase(vit);
            } else {
                ++vit;
            }
        }
    }

    const size_t budget = max_vram_bytes_.load(std::memory_order_relaxed);
    const size_t max_entries = 600;

    if (textures_.size() < max_entries && (total_vram_bytes_ + incoming_bytes <= budget)) {
        return;
    }

    struct EvictCand {
        std::string key;
        bool is_full;
        std::chrono::steady_clock::time_point last_accessed;
    };

    std::vector<EvictCand> candidates;
    candidates.reserve(textures_.size());
    for (const auto& [k, v] : textures_) {
        if (k == protected_key || !v.loaded) continue;
        candidates.push_back(EvictCand{k, is_full_preview_key(k), v.last_accessed});
    }

    // Desalojar primero vistas previas completas antiguas (_full) y luego miniaturas menos usadas (LRU)
    std::sort(candidates.begin(), candidates.end(), [](const EvictCand& a, const EvictCand& b) {
        if (a.is_full != b.is_full) return a.is_full > b.is_full;
        return a.last_accessed < b.last_accessed;
    });

    const size_t target_bytes = (budget * 85ULL) / 100ULL;
    for (const auto& c : candidates) {
        if (textures_.size() < max_entries && (total_vram_bytes_ + incoming_bytes <= target_bytes)) {
            break;
        }
        auto it = textures_.find(c.key);
        if (it == textures_.end()) continue;
        if (it->second.texture_id != 0 && glfwGetCurrentContext() != nullptr) {
            glDeleteTextures(1, &it->second.texture_id);
        }
        total_vram_bytes_ -= std::min(total_vram_bytes_, it->second.vram_bytes);
        visibility_frames_.erase(it->first);
        textures_.erase(it);
    }
}

void TextureCache::process_pending_uploads(size_t max_uploads_per_frame) {
    std::vector<DecodedImage> to_upload;
    {
        std::lock_guard<std::mutex> lock(pending_mutex_);
        size_t count = 0;
        while (!pending_uploads_.empty() && count < max_uploads_per_frame) {
            to_upload.push_back(std::move(pending_uploads_.front()));
            pending_uploads_.pop();
            ++count;
        }
    }

    for (auto& item : to_upload) {
        unmark_in_flight(item.key);

        if (!item.success || !item.pixels) {
            free_decoded_pixels(item);
            TextureInfo failed_info;
            failed_info.loaded = false;
            failed_info.failed = true;
            failed_info.last_accessed = std::chrono::steady_clock::now();
            std::lock_guard<std::mutex> lock(cache_mutex_);
            textures_[item.key] = failed_info;
            continue;
        }

        TextureInfo info;
        info.width = item.width;
        info.height = item.height;
        info.channels = item.channels;
        info.vram_bytes = static_cast<size_t>(item.width) * static_cast<size_t>(item.height) * static_cast<size_t>(item.channels);
        info.loaded = true;
        info.failed = false;
        info.last_accessed = std::chrono::steady_clock::now();
        info.texture_id = upload_gl_texture(item.pixels, item.width, item.height, item.channels);

        free_decoded_pixels(item);

        {
            std::lock_guard<std::mutex> lock(cache_mutex_);
            auto prev = textures_.find(item.key);
            if (prev != textures_.end()) {
                if (prev->second.texture_id != 0 && glfwGetCurrentContext() != nullptr) {
                    glDeleteTextures(1, &prev->second.texture_id);
                }
                total_vram_bytes_ -= std::min(total_vram_bytes_, prev->second.vram_bytes);
            }
            enforce_vram_budget_locked(info.vram_bytes, item.key);
            total_vram_bytes_ += info.vram_bytes;
            textures_[item.key] = info;
        }
    }
}

TextureInfo TextureCache::get_texture(const std::string& key) const {
    std::lock_guard<std::mutex> lock(cache_mutex_);
    visibility_frames_[key] = current_frame_.load(std::memory_order_relaxed);
    auto it = textures_.find(key);
    if (it != textures_.end()) {
        const_cast<TextureInfo&>(it->second).last_accessed = std::chrono::steady_clock::now();
        return it->second;
    }
    return TextureInfo{};
}

bool TextureCache::has_texture(const std::string& key) const {
    std::lock_guard<std::mutex> lock(cache_mutex_);
    auto it = textures_.find(key);
    return (it != textures_.end() && it->second.loaded);
}

bool TextureCache::is_loading(const std::string& key) const {
    return check_in_flight(key);
}

void TextureCache::remove_texture(const std::string& key) {
    std::lock_guard<std::mutex> lock(cache_mutex_);
    visibility_frames_.erase(key);
    auto it = textures_.find(key);
    if (it != textures_.end()) {
        if (it->second.texture_id != 0 && glfwGetCurrentContext() != nullptr) {
            glDeleteTextures(1, &it->second.texture_id);
        }
        total_vram_bytes_ -= std::min(total_vram_bytes_, it->second.vram_bytes);
        textures_.erase(it);
    }
}

void TextureCache::evict_full_previews_except(const std::string& keep_key) {
    std::lock_guard<std::mutex> lock(cache_mutex_);
    for (auto it = textures_.begin(); it != textures_.end(); ) {
        if (is_full_preview_key(it->first) && it->first != keep_key) {
            if (it->second.texture_id != 0 && glfwGetCurrentContext() != nullptr) {
                glDeleteTextures(1, &it->second.texture_id);
            }
            total_vram_bytes_ -= std::min(total_vram_bytes_, it->second.vram_bytes);
            visibility_frames_.erase(it->first);
            it = textures_.erase(it);
        } else {
            ++it;
        }
    }
}

void TextureCache::clear() {
    {
        std::lock_guard<std::mutex> lock(pending_mutex_);
        while (!pending_uploads_.empty()) {
            auto& item = pending_uploads_.front();
            free_decoded_pixels(item);
            pending_uploads_.pop();
        }
    }

    std::lock_guard<std::mutex> lock(cache_mutex_);
    if (glfwGetCurrentContext() != nullptr) {
        for (auto& [key, info] : textures_) {
            if (info.texture_id != 0) {
                glDeleteTextures(1, &info.texture_id);
                info.texture_id = 0;
            }
        }
    }
    textures_.clear();
    in_flight_keys_.clear();
    visibility_frames_.clear();
    total_vram_bytes_ = 0;
}

size_t TextureCache::size() const {
    std::lock_guard<std::mutex> lock(cache_mutex_);
    return textures_.size();
}

size_t TextureCache::pending_count() const {
    std::lock_guard<std::mutex> lock(pending_mutex_);
    return pending_uploads_.size();
}

size_t TextureCache::in_flight_count() const {
    std::lock_guard<std::mutex> lock(cache_mutex_);
    return in_flight_keys_.size();
}

void TextureCache::mark_in_flight(const std::string& key) {
    std::lock_guard<std::mutex> lock(cache_mutex_);
    in_flight_keys_.insert(key);
}

void TextureCache::unmark_in_flight(const std::string& key) {
    std::lock_guard<std::mutex> lock(cache_mutex_);
    in_flight_keys_.erase(key);
}

bool TextureCache::check_in_flight(const std::string& key) const {
    std::lock_guard<std::mutex> lock(cache_mutex_);
    return in_flight_keys_.find(key) != in_flight_keys_.end();
}

void TextureCache::touch_visibility(const std::string& key) const {
    std::lock_guard<std::mutex> lock(cache_mutex_);
    visibility_frames_[key] = current_frame_.load(std::memory_order_relaxed);
}

bool TextureCache::is_recently_visible(const std::string& key, uint64_t max_age_frames) const {
    uint64_t now_f = current_frame_.load(std::memory_order_relaxed);
    std::lock_guard<std::mutex> lock(cache_mutex_);
    auto it = visibility_frames_.find(key);
    if (it == visibility_frames_.end()) {
        return true;
    }
    return (now_f <= it->second) || ((now_f - it->second) <= max_age_frames);
}

} // namespace wallpaper
