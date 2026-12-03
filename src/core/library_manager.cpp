#include "core/library_manager.hpp"
#include "app/config.hpp"
#include "app/platform.hpp"
#include "core/color_math.hpp"
#include "net/wallhaven_provider.hpp"
#include "stb_image.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace wallpaper {

namespace {

std::string to_lower_ascii(std::string_view s) {
    std::string out(s);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return out;
}

bool is_supported_image_ext(std::string_view ext) {
    std::string l = to_lower_ascii(ext);
    return l == ".jpg" || l == ".jpeg" || l == ".png" || l == ".webp" || l == ".bmp";
}

std::string mime_from_ext(std::string_view ext) {
    std::string l = to_lower_ascii(ext);
    if (l == ".png") return "image/png";
    if (l == ".webp") return "image/webp";
    if (l == ".bmp") return "image/bmp";
    return "image/jpeg";
}

bool parse_dims_from_stem(std::string_view stem, int& out_w, int& out_h) {
    auto last_under = stem.rfind('_');
    if (last_under == std::string_view::npos || last_under + 3 >= stem.size()) return false;
    std::string_view tail = stem.substr(last_under + 1);
    auto xpos = tail.find('x');
    if (xpos == std::string_view::npos || xpos == 0 || xpos + 1 >= tail.size()) return false;
    std::string_view w_str = tail.substr(0, xpos);
    std::string_view h_str = tail.substr(xpos + 1);
    auto all_digits = [](std::string_view sv) {
        return !sv.empty() && std::all_of(sv.begin(), sv.end(), [](unsigned char c) {
            return std::isdigit(c) != 0;
        });
    };
    if (!all_digits(w_str) || !all_digits(h_str)) return false;
    try {
        int w = std::stoi(std::string(w_str));
        int h = std::stoi(std::string(h_str));
        if (w > 0 && h > 0) {
            out_w = w;
            out_h = h;
            return true;
        }
    } catch (...) {}
    return false;
}

// Extrae ID de nombres tipo wallhaven_83w7kk_3840x2160.jpg o wallhaven-83w7kk.png
std::string parse_id_from_stem(std::string_view stem) {
    std::string s(stem);
    if (s.rfind("wallhaven_", 0) == 0 || s.rfind("wallhaven-", 0) == 0) {
        s = s.substr(10);
        int w = 0, h = 0;
        if (parse_dims_from_stem(s, w, h)) {
            auto last_under = s.rfind('_');
            if (last_under != std::string::npos) {
                s = s.substr(0, last_under);
            }
        }
        if (!s.empty()) return s;
    }
    return std::string(stem);
}

} // namespace

LibraryManager::LibraryManager() = default;

LibraryManager& LibraryManager::instance() {
    static LibraryManager inst;
    return inst;
}

std::filesystem::path LibraryManager::get_default_favorites_path() {
    return Config::get_default_config_path().parent_path() / "favorites.json";
}

std::filesystem::path LibraryManager::get_default_history_path() {
    return Config::get_default_config_path().parent_path() / "history.json";
}

void LibraryManager::rebuild_index_locked() {
    fav_index_.clear();
    fav_index_.reserve(favorites_.size());
    for (size_t i = 0; i < favorites_.size(); ++i) {
        fav_index_[favorites_[i].id] = i;
    }
}

bool LibraryManager::load_favorites(const std::filesystem::path& custom_path) {
    std::filesystem::path path = custom_path.empty() ? get_default_favorites_path() : custom_path;
    std::error_code ec;
    if (!std::filesystem::exists(path, ec)) {
        return false;
    }

    try {
        std::ifstream ifs(path);
        if (!ifs.is_open()) return false;
        nlohmann::json j;
        ifs >> j;
        if (!j.is_array()) return false;

        std::vector<WallpaperItem> loaded;
        loaded.reserve(j.size());
        for (const auto& el : j) {
            if (el.is_object() && el.contains("id")) {
                WallpaperItem item = el.get<WallpaperItem>();
                if (!item.id.empty()) {
                    loaded.push_back(std::move(item));
                }
            }
        }

        std::lock_guard<std::mutex> lock(mutex_);
        favorites_ = std::move(loaded);
        rebuild_index_locked();
        return true;
    } catch (...) {
        return false;
    }
}

bool LibraryManager::save_favorites(const std::filesystem::path& custom_path) const {
    std::filesystem::path path = custom_path.empty() ? get_default_favorites_path() : custom_path;
    try {
        std::error_code ec;
        if (path.has_parent_path()) {
            std::filesystem::create_directories(path.parent_path(), ec);
        }

        nlohmann::json arr = nlohmann::json::array();
        {
            std::lock_guard<std::mutex> lock(mutex_);
            for (const auto& item : favorites_) {
                arr.push_back(item);
            }
        }

        static std::atomic<uint64_t> hist_tmp_seq{0};
        std::filesystem::path tmp = path;
        tmp += ".tmp." + std::to_string(hist_tmp_seq.fetch_add(1, std::memory_order_relaxed) + 1);
        {
            std::ofstream ofs(tmp, std::ios::trunc);
            if (!ofs.is_open()) return false;
            ofs << arr.dump(2) << '\n';
            if (!ofs.good()) return false;
        }
        std::filesystem::rename(tmp, path, ec);
        if (ec) {
            std::filesystem::copy_file(tmp, path, std::filesystem::copy_options::overwrite_existing, ec);
            std::filesystem::remove(tmp, ec);
        }
        return !ec;
    } catch (...) {
        return false;
    }
}

bool LibraryManager::is_favorite(std::string_view id) const {
    std::lock_guard<std::mutex> lock(mutex_);
    return fav_index_.find(std::string(id)) != fav_index_.end();
}

bool LibraryManager::toggle_favorite(const WallpaperItem& item, const std::filesystem::path& custom_path) {
    if (item.id.empty()) return false;
    bool now_fav = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = fav_index_.find(item.id);
        if (it != fav_index_.end()) {
            favorites_.erase(favorites_.begin() + static_cast<std::ptrdiff_t>(it->second));
            rebuild_index_locked();
            now_fav = false;
        } else {
            WallpaperItem copy = item;
            copy.populate_display_labels();
            favorites_.insert(favorites_.begin(), std::move(copy)); // Más recientes primero
            rebuild_index_locked();
            now_fav = true;
        }
    }
    (void)save_favorites(custom_path);
    return now_fav;
}

void LibraryManager::update_favorite_metadata(const WallpaperItem& enriched_item, const std::filesystem::path& custom_path) {
    bool updated = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = fav_index_.find(enriched_item.id);
        if (it != fav_index_.end()) {
            auto& dst = favorites_[it->second];
            if (!enriched_item.tags.empty()) dst.tags = enriched_item.tags;
            if (!enriched_item.colors.empty()) dst.colors = enriched_item.colors;
            if (!enriched_item.uploader.empty()) dst.uploader = enriched_item.uploader;
            if (!enriched_item.web_url.empty()) dst.web_url = enriched_item.web_url;
            if (!enriched_item.original_source_url.empty()) dst.original_source_url = enriched_item.original_source_url;
            if (enriched_item.views > 0) dst.views = enriched_item.views;
            if (enriched_item.favorites_count > 0) dst.favorites_count = enriched_item.favorites_count;
            dst.populate_display_labels();
            updated = true;
        }
    }
    if (updated) {
        (void)save_favorites(custom_path);
    }
}

std::vector<WallpaperItem> LibraryManager::get_favorites() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return favorites_;
}

size_t LibraryManager::favorites_count() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return favorites_.size();
}

bool LibraryManager::load_history(const std::filesystem::path& custom_path) {
    std::filesystem::path path = custom_path.empty() ? get_default_history_path() : custom_path;
    std::error_code ec;
    if (!std::filesystem::exists(path, ec)) return false;

    try {
        std::ifstream ifs(path);
        if (!ifs.is_open()) return false;
        nlohmann::json j;
        ifs >> j;
        if (!j.is_array()) return false;

        std::vector<AppliedHistoryEntry> loaded;
        loaded.reserve(j.size());
        for (const auto& el : j) {
            if (!el.is_object()) continue;
            AppliedHistoryEntry e;
            e.path = el.value("path", "");
            e.id = el.value("id", "");
            e.target_monitor = el.value("target_monitor", "");
            if (!e.path.empty()) {
                loaded.push_back(std::move(e));
            }
        }
        if (loaded.size() > 20) loaded.resize(20);

        std::lock_guard<std::mutex> lock(mutex_);
        applied_history_ = std::move(loaded);
        return true;
    } catch (...) {
        return false;
    }
}

bool LibraryManager::save_history(const std::filesystem::path& custom_path) const {
    std::filesystem::path path = custom_path.empty() ? get_default_history_path() : custom_path;
    try {
        std::error_code ec;
        if (path.has_parent_path()) {
            std::filesystem::create_directories(path.parent_path(), ec);
        }

        nlohmann::json arr = nlohmann::json::array();
        {
            std::lock_guard<std::mutex> lock(mutex_);
            for (const auto& h : applied_history_) {
                arr.push_back(nlohmann::json{
                    {"path", h.path},
                    {"id", h.id},
                    {"target_monitor", h.target_monitor}
                });
            }
        }

        static std::atomic<uint64_t> hist_tmp_seq{0};
        std::filesystem::path tmp = path;
        tmp += ".tmp." + std::to_string(hist_tmp_seq.fetch_add(1, std::memory_order_relaxed) + 1);
        {
            std::ofstream ofs(tmp, std::ios::trunc);
            if (!ofs.is_open()) return false;
            ofs << arr.dump(2) << '\n';
            if (!ofs.good()) return false;
        }
        std::filesystem::rename(tmp, path, ec);
        if (ec) {
            std::filesystem::copy_file(tmp, path, std::filesystem::copy_options::overwrite_existing, ec);
            std::filesystem::remove(tmp, ec);
        }
        return !ec;
    } catch (...) {
        return false;
    }
}

void LibraryManager::record_applied(
    const std::filesystem::path& file_path,
    const std::string& item_id,
    const std::string& target_monitor,
    const std::filesystem::path& custom_path
) {
    if (file_path.empty()) return;
    std::string abs_str = file_path.string();
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!applied_history_.empty() &&
            applied_history_.front().path == abs_str &&
            applied_history_.front().target_monitor == target_monitor) {
            return;
        }
        AppliedHistoryEntry entry;
        entry.path = abs_str;
        entry.id = item_id;
        entry.target_monitor = target_monitor;
        applied_history_.insert(applied_history_.begin(), std::move(entry));
        if (applied_history_.size() > 20) {
            applied_history_.resize(20);
        }
    }
    (void)save_history(custom_path);
}

bool LibraryManager::can_undo_applied() const {
    return peek_previous_applied().has_value();
}

std::optional<AppliedHistoryEntry> LibraryManager::peek_last_applied() const {
    std::lock_guard<std::mutex> lock(mutex_);
    if (applied_history_.empty()) {
        return std::nullopt;
    }
    return applied_history_.front();
}

std::optional<AppliedHistoryEntry> LibraryManager::peek_previous_applied() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::error_code ec;
    for (size_t i = 1; i < applied_history_.size(); ++i) {
        if (!applied_history_[i].path.empty() && std::filesystem::exists(applied_history_[i].path, ec)) {
            return applied_history_[i];
        }
    }
    return std::nullopt;
}

std::optional<AppliedHistoryEntry> LibraryManager::pop_previous_applied(const std::filesystem::path& custom_path) {
    std::optional<AppliedHistoryEntry> prev;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        std::error_code ec;
        while (applied_history_.size() > 1) {
            applied_history_.erase(applied_history_.begin());
            if (!applied_history_.front().path.empty() && std::filesystem::exists(applied_history_.front().path, ec)) {
                prev = applied_history_.front();
                break;
            }
        }
    }
    if (prev.has_value()) {
        (void)save_history(custom_path);
    }
    return prev;
}

size_t LibraryManager::history_count() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return applied_history_.size();
}

bool LibraryManager::delete_local_wallpaper(
    const std::filesystem::path& file_path,
    const std::filesystem::path& allowed_root_dir
) {
    if (file_path.empty() || allowed_root_dir.empty()) return false;
    std::error_code ec;
    if (!std::filesystem::exists(file_path, ec) || !std::filesystem::is_regular_file(file_path, ec)) {
        return false;
    }

    std::filesystem::path canon_file = std::filesystem::weakly_canonical(file_path, ec);
    if (ec) return false;
    std::filesystem::path canon_root = std::filesystem::weakly_canonical(allowed_root_dir, ec);
    if (ec) return false;

    // Verificar estrictamente que el archivo pertenece al directorio permitido (evita traversal)
    std::filesystem::path rel = std::filesystem::relative(canon_file, canon_root, ec);
    if (ec || rel.empty()) return false;
    std::string rel_str = rel.generic_string();
    if (rel_str == ".." || rel_str.rfind("../", 0) == 0 || rel.is_absolute()) {
        return false;
    }

    return std::filesystem::remove(canon_file, ec) && !ec;
}

bool LibraryManager::is_systemd_user_available() {
#if defined(__linux__)
    std::error_code ec;
    return std::filesystem::exists("/run/systemd/system", ec) &&
           !platform::find_executable("systemctl").empty();
#else
    return false;
#endif
}

bool LibraryManager::is_background_rotation_enabled(const std::filesystem::path& unit_dir_override) {
#if defined(__linux__)
    std::filesystem::path unit_dir = unit_dir_override;
    if (unit_dir.empty()) {
        const char* xdg_cfg = std::getenv("XDG_CONFIG_HOME");
        std::filesystem::path cfg_root = (xdg_cfg && *xdg_cfg != '\0')
            ? std::filesystem::path(xdg_cfg)
            : (Config::get_home_directory() / ".config");
        unit_dir = cfg_root / "systemd" / "user";
    }
    std::error_code ec;
    return std::filesystem::exists(unit_dir / "wallfinder-rotate.timer", ec);
#else
    (void)unit_dir_override;
    return false;
#endif
}

bool LibraryManager::configure_background_rotation(
    int interval_minutes,
    const std::filesystem::path& exe_path,
    bool enable,
    std::string& out_message,
    const std::filesystem::path& unit_dir_override
) {
#if defined(__linux__)
    const bool dry_unit_only = !unit_dir_override.empty();
    if (!dry_unit_only && !is_systemd_user_available()) {
        out_message = "systemd --user no está disponible en este sistema.";
        return false;
    }

    std::filesystem::path unit_dir = unit_dir_override;
    if (unit_dir.empty()) {
        const char* xdg_cfg = std::getenv("XDG_CONFIG_HOME");
        std::filesystem::path cfg_root = (xdg_cfg && *xdg_cfg != '\0')
            ? std::filesystem::path(xdg_cfg)
            : (Config::get_home_directory() / ".config");
        unit_dir = cfg_root / "systemd" / "user";
    }

    std::filesystem::path service_path = unit_dir / "wallfinder-rotate.service";
    std::filesystem::path timer_path = unit_dir / "wallfinder-rotate.timer";
    std::error_code ec;

    if (!enable) {
        if (!dry_unit_only) {
            std::string sc = platform::escape_shell_arg(platform::find_executable("systemctl"));
            (void)std::system((sc + " --user disable --now wallfinder-rotate.timer >/dev/null 2>&1").c_str());
        }
        std::filesystem::remove(timer_path, ec);
        std::filesystem::remove(service_path, ec);
        if (!dry_unit_only) {
            std::string sc = platform::escape_shell_arg(platform::find_executable("systemctl"));
            (void)std::system((sc + " --user daemon-reload >/dev/null 2>&1").c_str());
        }
        out_message = "Temporizador en segundo plano desactivado.";
        return true;
    }

    int mins = std::clamp(interval_minutes > 0 ? interval_minutes : 30, 1, 1440);
    std::filesystem::path resolved_exe = exe_path.empty() ? platform::get_executable_path() : exe_path;
    if (resolved_exe.empty()) {
        out_message = "No se pudo localizar el binario de WallFinder.";
        return false;
    }

    std::filesystem::create_directories(unit_dir, ec);
    if (ec) {
        out_message = "No se pudo crear el directorio systemd/user: " + ec.message();
        return false;
    }

    {
        std::ofstream svc(service_path, std::ios::trunc);
        if (!svc.is_open()) {
            out_message = "No se pudo escribir wallfinder-rotate.service.";
            return false;
        }
        svc << "[Unit]\n"
            << "Description=WallFinder - Rotación automática de fondo de pantalla\n"
            << "After=graphical-session.target\n\n"
            << "[Service]\n"
            << "Type=oneshot\n"
            << "ExecStart=\"" << resolved_exe.string() << "\" --apply-random\n";
    }

    {
        std::ofstream tmr(timer_path, std::ios::trunc);
        if (!tmr.is_open()) {
            out_message = "No se pudo escribir wallfinder-rotate.timer.";
            return false;
        }
        tmr << "[Unit]\n"
            << "Description=WallFinder - Temporizador de rotación automática\n\n"
            << "[Timer]\n"
            << "OnBootSec=2min\n"
            << "OnUnitActiveSec=" << mins << "min\n"
            << "Persistent=true\n\n"
            << "[Install]\n"
            << "WantedBy=timers.target\n";
    }

    if (!dry_unit_only) {
        std::string sc = platform::escape_shell_arg(platform::find_executable("systemctl"));
        int rc1 = std::system((sc + " --user daemon-reload >/dev/null 2>&1").c_str());
        int rc2 = std::system((sc + " --user enable --now wallfinder-rotate.timer >/dev/null 2>&1").c_str());
        if (rc1 != 0 || rc2 != 0) {
            out_message = "Unidades creadas, pero systemctl --user devolvió error.";
            return false;
        }
    }

    out_message = "Rotación en segundo plano activada cada " + std::to_string(mins) + " min.";
    return true;
#else
    (void)interval_minutes;
    (void)exe_path;
    (void)enable;
    (void)unit_dir_override;
    out_message = "La integración con systemd --user solo está disponible en Linux con systemd.";
    return false;
#endif
}

std::vector<WallpaperItem> LibraryManager::scan_downloaded_wallpapers(const std::filesystem::path& wallpaper_dir) const {
    std::vector<WallpaperItem> results;
    std::error_code ec;
    if (wallpaper_dir.empty() || !std::filesystem::exists(wallpaper_dir, ec)) {
        return results;
    }

    struct RawFile {
        std::filesystem::path path;
        uint64_t size{0};
        std::filesystem::file_time_type mtime{};
    };
    std::vector<RawFile> files;

    for (const auto& dent : std::filesystem::directory_iterator(wallpaper_dir, ec)) {
        if (ec) break;
        if (!dent.is_regular_file(ec)) continue;
        std::string ext = dent.path().extension().string();
        if (!is_supported_image_ext(ext)) continue;
        auto sz = dent.file_size(ec);
        if (ec || sz == 0) continue;
        auto mt = dent.last_write_time(ec);
        files.push_back(RawFile{dent.path(), sz, mt});
    }

    // Ordenar por fecha de descarga más reciente primero
    std::sort(files.begin(), files.end(), [](const RawFile& a, const RawFile& b) {
        return a.mtime > b.mtime;
    });

    std::unordered_map<std::string, WallpaperItem> fav_lookup;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (const auto& f : favorites_) {
            fav_lookup[f.id] = f;
        }
    }

    results.reserve(files.size());
    for (const auto& rf : files) {
        std::string stem = rf.path.stem().string();
        std::string ext = rf.path.extension().string();
        std::string parsed_id = parse_id_from_stem(stem);

        WallpaperItem item;
        auto fav_it = fav_lookup.find(parsed_id);
        if (fav_it != fav_lookup.end()) {
            item = fav_it->second;
        } else {
            item.id = parsed_id;
            item.source = (stem.rfind("wallhaven", 0) == 0) ? "wallhaven" : "local";
            if (item.source == "wallhaven" && parsed_id.size() >= 4 && parsed_id.size() <= 10) {
                item.web_url = "https://wallhaven.cc/w/" + parsed_id;
            }
        }

        item.local_path = rf.path.string();
        item.file_size = rf.size;
        item.file_type = mime_from_ext(ext);

        if (item.width <= 0 || item.height <= 0) {
            int w = 0, h = 0, comp = 0;
            if (!parse_dims_from_stem(stem, w, h)) {
                (void)stbi_info(rf.path.string().c_str(), &w, &h, &comp);
            }
            item.width = w;
            item.height = h;
        }

        item.populate_display_labels();
        if (!item.cached_ratio_label.empty() && item.aspect_ratio.empty()) {
            item.aspect_ratio = item.cached_ratio_label;
        }
        results.push_back(std::move(item));
    }

    return results;
}

std::vector<WallpaperItem> LibraryManager::filter_items_locally(
    std::vector<WallpaperItem> items,
    const SearchQuery& query) {
    if (items.empty()) return items;

    // 1. Filtrar por resolución
    if (query.resolution != ResolutionFilter::ANY) {
        int req_w = 0, req_h = 0;
        switch (query.resolution) {
            case ResolutionFilter::FHD_1080P:      req_w = 1920; req_h = 1080; break;
            case ResolutionFilter::QHD_1440P:      req_w = 2560; req_h = 1440; break;
            case ResolutionFilter::UHD_4K:         req_w = 3840; req_h = 2160; break;
            case ResolutionFilter::ULTRAWIDE_21_9: req_w = 2560; req_h = 1080; break;
            case ResolutionFilter::CUSTOM: {
                auto xp = query.custom_resolution.find('x');
                if (xp != std::string::npos) {
                    try {
                        req_w = std::stoi(query.custom_resolution.substr(0, xp));
                        req_h = std::stoi(query.custom_resolution.substr(xp + 1));
                    } catch (...) {}
                }
                break;
            }
            default: break;
        }
        if (req_w > 0 && req_h > 0) {
            std::vector<WallpaperItem> kept;
            kept.reserve(items.size());
            for (auto& it : items) {
                bool ok = query.resolution_at_least
                    ? (it.width >= req_w && it.height >= req_h)
                    : (it.width == req_w && it.height == req_h);
                if (ok) kept.push_back(std::move(it));
            }
            items = std::move(kept);
        }
    }

    // 2. Filtrar por relación de aspecto (soporta múltiples separadas por coma, ej. "16x9,16x10")
    if (!query.ratio.empty()) {
        std::vector<std::string> wanted_ratios;
        std::istringstream r_iss(query.ratio);
        std::string r_tok;
        while (std::getline(r_iss, r_tok, ',')) {
            if (r_tok.empty()) continue;
            for (char& c : r_tok) if (c == 'x') c = ':';
            wanted_ratios.push_back(r_tok);
        }
        if (!wanted_ratios.empty()) {
            std::vector<WallpaperItem> kept;
            kept.reserve(items.size());
            for (auto& it : items) {
                bool ok = false;
                for (const auto& want_r : wanted_ratios) {
                    if (want_r == "landscape") {
                        if (it.width >= it.height) { ok = true; break; }
                    } else if (want_r == "portrait") {
                        if (it.height > it.width) { ok = true; break; }
                    } else if (it.cached_ratio_label == want_r || it.aspect_ratio == want_r) {
                        ok = true; break;
                    }
                }
                if (ok) kept.push_back(std::move(it));
            }
            items = std::move(kept);
        }
    }

    // 3. Filtrar por tipo de archivo (PNG / JPG)
    if (!query.file_type.empty()) {
        std::string want_ft = to_lower_ascii(query.file_type);
        std::vector<WallpaperItem> kept;
        for (auto& it : items) {
            std::string ft = to_lower_ascii(it.file_type);
            if (ft.find(want_ft) != std::string::npos || (want_ft == "jpg" && ft.find("jpeg") != std::string::npos)) {
                kept.push_back(std::move(it));
            }
        }
        items = std::move(kept);
    }

    // 4. Filtrar por palabras clave (ID, etiquetas, autor, ruta)
    if (!query.keywords.empty()) {
        std::istringstream iss(to_lower_ascii(query.keywords));
        std::vector<std::string> pos_terms, neg_terms;
        std::string tok;
        while (iss >> tok) {
            while (!tok.empty() && (tok.front() == '"' || tok.front() == '\'')) tok.erase(tok.begin());
            while (!tok.empty() && (tok.back() == '"' || tok.back() == '\'')) tok.pop_back();
            if (tok.empty() || tok.rfind("like:", 0) == 0 || tok.rfind("type:", 0) == 0) continue;
            if (tok[0] == '-' && tok.size() > 1) neg_terms.push_back(tok.substr(1));
            else if (tok[0] == '+' && tok.size() > 1) pos_terms.push_back(tok.substr(1));
            else if (tok[0] == '@' && tok.size() > 1) pos_terms.push_back(tok.substr(1));
            else pos_terms.push_back(tok);
        }

        if (!pos_terms.empty() || !neg_terms.empty()) {
            std::vector<WallpaperItem> kept;
            for (auto& it : items) {
                std::string hay = to_lower_ascii(it.id + " " + it.uploader + " " + it.local_path);
                for (const auto& t : it.tags) hay += " " + to_lower_ascii(t);

                bool match = true;
                for (const auto& p : pos_terms) {
                    if (hay.find(p) == std::string::npos) { match = false; break; }
                }
                if (match) {
                    for (const auto& n : neg_terms) {
                        if (hay.find(n) != std::string::npos) { match = false; break; }
                    }
                }
                if (match) kept.push_back(std::move(it));
            }
            items = std::move(kept);
        }
    }

    // 5. Filtrado cromático perceptual (soporta paleta multi-color 1..5, exclusión, temperatura y luminosidad)
    const bool has_any_color_req =
        !query.color.empty() ||
        !query.palette_colors.empty() ||
        !query.excluded_colors.empty() ||
        !query.color_temperature.empty() ||
        !query.luminance.empty();
    if (has_any_color_req) {
        std::vector<WallpaperItem> with_pal;
        with_pal.reserve(items.size());
        for (auto& it : items) {
            if (!it.colors.empty()) {
                with_pal.push_back(std::move(it));
            }
        }
        const bool single_local = (query.palette_colors.size() == 1) ||
                                  (query.palette_colors.empty() && !query.color.empty() && !query.combine_colors);
        if (single_local) {
            const std::string& target = !query.palette_colors.empty() ? query.palette_colors.front() : query.color;
            std::vector<WallpaperItem> matched;
            for (auto& it : with_pal) {
                if (color::evaluate_single(it.colors, target).accepted) {
                    matched.push_back(std::move(it));
                }
            }
            return WallhavenProvider::apply_color_filters(std::move(matched), query);
        }
        return WallhavenProvider::apply_color_filters(std::move(with_pal), query);
    }

    return items;
}

} // namespace wallpaper
