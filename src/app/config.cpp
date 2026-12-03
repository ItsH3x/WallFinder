#include "app/config.hpp"
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <vector>

#if !defined(_WIN32) && !defined(_WIN64)
#include <pwd.h>
#include <unistd.h>
#endif

namespace wallpaper {

namespace {

std::string to_lower(std::string_view sv) {
    std::string s(sv);
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return s;
}

std::string get_env_or_empty(const char* name) {
    const char* val = std::getenv(name);
    return (val && *val != '\0') ? std::string(val) : std::string{};
}

bool contains_any(std::string_view haystack, std::initializer_list<std::string_view> needles) {
    for (std::string_view n : needles) {
        if (!n.empty() && haystack.find(n) != std::string_view::npos) {
            return true;
        }
    }
    return false;
}

} // namespace

Config::Config() {
    reset_defaults();
}

Config& Config::instance() {
    static Config inst;
    return inst;
}

void Config::reset_defaults() {
    desktop_environment = detect_desktop_environment();
    wallpaper_dir = get_default_wallpaper_path();
    preferred_resolution = ResolutionFilter::ANY;
    dark_mode = true;
    results_per_page = 24;
    download_concurrency = 4;
    auto_set_wallpaper = true;
    custom_wallpaper_command.clear();
    github_repo = "ItsH3x/WallFinder";
    check_updates_on_startup = true;
    max_vram_cache_mb = 192;
    max_disk_cache_mb = 256;
    resolution_at_least = true;
    hide_ai_art = false;
    card_zoom_width = 220.0f;
    saved_filter_presets.clear();
    theme_preset = 0;
    custom_theme_enabled = false;
    custom_background_hex = "#141210";
    custom_panels_enabled = false;
    custom_panels_hex = "#1d1a17";
    custom_accent_enabled = false;
    custom_accent_hex = "#7c83ff";
    clean_gallery_view = true;
    auto_hide_fullscreen_controls = true;
    pin_filters_panel = false;
    target_monitor.clear();
    sync_desktop_accent = false;
    post_apply_command.clear();
    slideshow_interval_minutes = 0;
    slideshow_source = 0;
}

std::filesystem::path Config::get_home_directory() {
#if defined(_WIN32) || defined(_WIN64)
    std::string user_profile = get_env_or_empty("USERPROFILE");
    if (!user_profile.empty()) {
        return std::filesystem::path(user_profile);
    }
    std::string home_drive = get_env_or_empty("HOMEDRIVE");
    std::string home_path = get_env_or_empty("HOMEPATH");
    if (!home_drive.empty() && !home_path.empty()) {
        return std::filesystem::path(home_drive + home_path);
    }
    return std::filesystem::current_path();
#else
    std::string home = get_env_or_empty("HOME");
    if (!home.empty()) {
        return std::filesystem::path(home);
    }
    // Fallback POSIX cuando $HOME no está definido (cron, servicios systemd mínimos, contenedores)
    long buf_sz = ::sysconf(_SC_GETPW_R_SIZE_MAX);
    if (buf_sz < 1024 || buf_sz > 65536) {
        buf_sz = 4096;
    }
    std::vector<char> pw_buf(static_cast<size_t>(buf_sz));
    struct passwd pwd{};
    struct passwd* pw_res = nullptr;
    if (::getpwuid_r(::getuid(), &pwd, pw_buf.data(), pw_buf.size(), &pw_res) == 0 &&
        pw_res && pw_res->pw_dir && pw_res->pw_dir[0] != '\0') {
        return std::filesystem::path(pw_res->pw_dir);
    }
    return std::filesystem::temp_directory_path();
#endif
}

DesktopEnvironment Config::detect_desktop_environment() {
#if defined(_WIN32) || defined(_WIN64)
    return DesktopEnvironment::WINDOWS;
#elif defined(__APPLE__)
    return DesktopEnvironment::MACOS;
#else
    std::string kde_session = get_env_or_empty("KDE_FULL_SESSION");
    std::string gnome_session_id = get_env_or_empty("GNOME_DESKTOP_SESSION_ID");
    std::string mate_session_id = get_env_or_empty("MATE_DESKTOP_SESSION_ID");
    std::string tde_session = get_env_or_empty("TDE_FULL_SESSION");
    std::string hypr_sig = get_env_or_empty("HYPRLAND_INSTANCE_SIGNATURE");
    std::string sway_sock = get_env_or_empty("SWAYSOCK");
    std::string niri_sock = get_env_or_empty("NIRI_SOCKET");
    std::string i3_sock = get_env_or_empty("I3SOCK");
    std::string e_start = get_env_or_empty("E_START");

    std::string current_desktop = to_lower(get_env_or_empty("XDG_CURRENT_DESKTOP"));
    std::string desktop_session = to_lower(get_env_or_empty("DESKTOP_SESSION"));
    std::string session_desktop = to_lower(get_env_or_empty("XDG_SESSION_DESKTOP"));
    std::string session_type = to_lower(get_env_or_empty("XDG_SESSION_TYPE"));

    std::string combined = current_desktop + ":" + desktop_session + ":" + session_desktop;

    // 1. COSMIC Desktop (System76 Rust/Wayland — verificar antes de GNOME por sesiones híbridas)
    if (contains_any(combined, {"cosmic"})) {
        return DesktopEnvironment::COSMIC;
    }

    // 2. KDE Plasma (5 y 6)
    if (!kde_session.empty() || contains_any(combined, {"kde", "plasma"})) {
        return DesktopEnvironment::KDE_PLASMA;
    }

    // 3. Cinnamon (Linux Mint, Debian Cinnamon, Gentoo — X-Cinnamon)
    if (contains_any(combined, {"cinnamon"})) {
        return DesktopEnvironment::CINNAMON;
    }

    // 4. MATE (Debian MATE, Ubuntu MATE, Gentoo)
    if (!mate_session_id.empty() || contains_any(combined, {"mate"})) {
        return DesktopEnvironment::MATE;
    }

    // 5. Budgie (antes que GNOME porque XDG_CURRENT_DESKTOP suele ser "Budgie:GNOME")
    if (contains_any(combined, {"budgie"})) {
        return DesktopEnvironment::BUDGIE;
    }

    // 6. Pantheon (elementary OS)
    if (contains_any(combined, {"pantheon", "elementary"})) {
        return DesktopEnvironment::PANTHEON;
    }

    // 7. Deepin (DDE)
    if (contains_any(combined, {"deepin", "dde"})) {
        return DesktopEnvironment::DEEPIN;
    }

    // 8. XFCE (4.12 - 4.20+)
    if (contains_any(combined, {"xfce"})) {
        return DesktopEnvironment::XFCE;
    }

    // 9. LXQt (antes que LXDE para no confundir subcadenas)
    if (contains_any(combined, {"lxqt"})) {
        return DesktopEnvironment::LXQT;
    }

    // 10. LXDE
    if (contains_any(combined, {"lxde"})) {
        return DesktopEnvironment::LXDE;
    }

    // 11. Enlightenment / Moksha
    if (!e_start.empty() || contains_any(combined, {"enlightenment", "moksha"})) {
        return DesktopEnvironment::ENLIGHTENMENT;
    }

    // 12. Trinity Desktop (TDE)
    if (!tde_session.empty() || contains_any(combined, {"trinity", "tde"})) {
        return DesktopEnvironment::TRINITY;
    }

    // 13. Hyprland (Wayland)
    if (!hypr_sig.empty() || contains_any(combined, {"hyprland"})) {
        return DesktopEnvironment::HYPRLAND;
    }

    // 14. Sway (Wayland)
    if (!sway_sock.empty() || contains_any(combined, {"sway"})) {
        return DesktopEnvironment::SWAY;
    }

    // 15. Otros compositores Wayland modernos (Niri, River, Wayfire, Labwc, dwl, Hikari, Weston)
    if (!niri_sock.empty() ||
        contains_any(combined, {"niri", "river", "wayfire", "labwc", "dwl", "hikari", "weston", "cage"})) {
        return DesktopEnvironment::WAYLAND_COMPOSITOR;
    }

    // 16. GNOME (Estándar, Classic, Ubuntu)
    if (!gnome_session_id.empty() || contains_any(combined, {"gnome", "unity"})) {
        return DesktopEnvironment::GNOME;
    }

    // 17. Gestores de ventanas X11 explícitos (i3, bspwm, awesome, dwm, openbox, fluxbox, qtile, xmonad, icewm...)
    if (!i3_sock.empty() ||
        contains_any(combined, {"i3", "bspwm", "awesome", "dwm", "openbox", "fluxbox",
                                "qtile", "xmonad", "herbstluftwm", "icewm", "jwm", "fvwm", "windowmaker"})) {
        return DesktopEnvironment::X11_GENERIC;
    }

    // 18. Fallbacks por tipo de servidor gráfico activo
    if (session_type == "wayland" || !get_env_or_empty("WAYLAND_DISPLAY").empty()) {
        return DesktopEnvironment::WAYLAND_COMPOSITOR;
    }

    if (session_type == "x11" || !get_env_or_empty("DISPLAY").empty()) {
        return DesktopEnvironment::X11_GENERIC;
    }

    return DesktopEnvironment::UNKNOWN;
#endif
}

std::filesystem::path Config::detect_pictures_directory() {
    std::filesystem::path home = get_home_directory();
    std::error_code ec;

#if !defined(_WIN32) && !defined(_WIN64) && !defined(__APPLE__)
    std::string xdg_cfg_env = get_env_or_empty("XDG_CONFIG_HOME");
    std::filesystem::path cfg_base = xdg_cfg_env.empty()
        ? (home / ".config")
        : std::filesystem::path(xdg_cfg_env);

    std::filesystem::path user_dirs_file = cfg_base / "user-dirs.dirs";
    if (std::filesystem::exists(user_dirs_file, ec)) {
        std::ifstream file(user_dirs_file);
        std::string line;
        while (std::getline(file, line)) {
            auto start = line.find_first_not_of(" \t");
            if (start == std::string::npos || line[start] == '#') {
                continue;
            }
            std::string trimmed = line.substr(start);
            if (trimmed.rfind("XDG_PICTURES_DIR", 0) == 0) {
                auto eq_pos = trimmed.find('=');
                if (eq_pos != std::string::npos) {
                    std::string val = trimmed.substr(eq_pos + 1);
                    auto val_start = val.find_first_not_of(" \t\"'");
                    auto val_end = val.find_last_not_of(" \t\r\n\"'");
                    if (val_start != std::string::npos && val_end != std::string::npos) {
                        val = val.substr(val_start, val_end - val_start + 1);
                    }

                    if (val.rfind("$HOME", 0) == 0) {
                        val = home.string() + val.substr(5);
                    } else if (val.rfind("${HOME}", 0) == 0) {
                        val = home.string() + val.substr(7);
                    } else if (val.rfind("~", 0) == 0) {
                        val = home.string() + val.substr(1);
                    }

                    if (!val.empty()) {
                        return std::filesystem::path(val);
                    }
                }
            }
        }
    }
#endif

    for (const char* localized : { "Pictures", "Imágenes", "Images", "Bilder", "Imagens", "Immagini" }) {
        std::filesystem::path cand = home / localized;
        if (std::filesystem::exists(cand, ec) && std::filesystem::is_directory(cand, ec)) {
            return cand;
        }
    }

    return home / "Pictures";
}

std::filesystem::path Config::get_default_wallpaper_path() {
    std::filesystem::path pic_dir = detect_pictures_directory();
    std::filesystem::path wall_dir = pic_dir / "Wallpapers";

    std::error_code ec;
    std::filesystem::create_directories(wall_dir, ec);

    return wall_dir;
}

std::filesystem::path Config::get_default_config_path() {
#if defined(_WIN32) || defined(_WIN64)
    std::string appdata = get_env_or_empty("APPDATA");
    if (!appdata.empty()) {
        return std::filesystem::path(appdata) / "WallFinder" / "config.json";
    }
    return get_home_directory() / "AppData" / "Roaming" / "WallFinder" / "config.json";
#elif defined(__APPLE__)
    return get_home_directory() / "Library" / "Application Support" / "WallFinder" / "config.json";
#else
    std::string xdg_cfg = get_env_or_empty("XDG_CONFIG_HOME");
    if (!xdg_cfg.empty()) {
        return std::filesystem::path(xdg_cfg) / "wallpaper-finder" / "config.json";
    }
    return get_home_directory() / ".config" / "wallpaper-finder" / "config.json";
#endif
}

std::filesystem::path Config::get_cache_directory() {
    std::filesystem::path cache_dir;
#if defined(_WIN32) || defined(_WIN64)
    std::string local_appdata = get_env_or_empty("LOCALAPPDATA");
    if (!local_appdata.empty()) {
        cache_dir = std::filesystem::path(local_appdata) / "WallFinder" / "Cache";
    } else {
        cache_dir = get_home_directory() / "AppData" / "Local" / "WallFinder" / "Cache";
    }
#elif defined(__APPLE__)
    cache_dir = get_home_directory() / "Library" / "Caches" / "WallFinder";
#else
    std::string xdg_cache = get_env_or_empty("XDG_CACHE_HOME");
    if (!xdg_cache.empty()) {
        cache_dir = std::filesystem::path(xdg_cache) / "wallpaper-finder";
    } else {
        cache_dir = get_home_directory() / ".cache" / "wallpaper-finder";
    }
#endif
    std::error_code ec;
    std::filesystem::create_directories(cache_dir, ec);
    return cache_dir;
}

std::filesystem::path Config::expand_user_path(std::string_view raw_input) {
    auto trim_ws = [](std::string_view s) -> std::string_view {
        while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r' || s.front() == '\n')) {
            s.remove_prefix(1);
        }
        while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r' || s.back() == '\n')) {
            s.remove_suffix(1);
        }
        return s;
    };

    std::string_view sv = trim_ws(raw_input);
    if (sv.size() >= 2 &&
        ((sv.front() == '"' && sv.back() == '"') || (sv.front() == '\'' && sv.back() == '\''))) {
        sv.remove_prefix(1);
        sv.remove_suffix(1);
        sv = trim_ws(sv);
    }
    if (sv.empty()) {
        return {};
    }

    std::string expanded;
    const std::string home_str = get_home_directory().string();
    if (sv == "~") {
        expanded = home_str;
    } else if (sv.size() >= 2 && sv[0] == '~' && (sv[1] == '/' || sv[1] == '\\')) {
        expanded = home_str + std::string(sv.substr(1));
    } else if (sv == "$HOME") {
        expanded = home_str;
    } else if (sv.size() >= 6 && sv.rfind("$HOME/", 0) == 0) {
        expanded = home_str + std::string(sv.substr(5));
    } else if (sv == "${HOME}") {
        expanded = home_str;
    } else if (sv.size() >= 8 && sv.rfind("${HOME}/", 0) == 0) {
        expanded = home_str + std::string(sv.substr(7));
    } else {
        expanded = std::string(sv);
    }

    std::filesystem::path norm = std::filesystem::path(expanded).lexically_normal();
    std::string s = norm.string();
    while (s.size() > 1 && (s.back() == '/' || s.back() == '\\')) {
        s.pop_back();
    }
    return std::filesystem::path(s);
}

bool Config::validate_and_resolve_wallpaper_dir(
    std::string_view raw_input,
    std::filesystem::path& out_resolved,
    std::string& out_error,
    bool create_if_missing
) {
    std::filesystem::path resolved = expand_user_path(raw_input);
    if (resolved.empty()) {
        out_error = "La ruta de la carpeta no puede estar vacía.";
        return false;
    }
    if (!resolved.is_absolute()) {
        out_error = "Usa una ruta absoluta (ej. ~/Imágenes/Wallpapers).";
        return false;
    }

    std::error_code ec;
    if (std::filesystem::exists(resolved, ec)) {
        if (!std::filesystem::is_directory(resolved, ec)) {
            out_error = "La ruta indicada es un archivo, no una carpeta.";
            return false;
        }
#if !defined(_WIN32) && !defined(_WIN64)
        if (::access(resolved.c_str(), W_OK | X_OK) != 0) {
            out_error = "Sin permisos de escritura en esta carpeta.";
            return false;
        }
#endif
    } else {
        if (create_if_missing) {
            std::filesystem::create_directories(resolved, ec);
            if (ec || !std::filesystem::exists(resolved, ec) || !std::filesystem::is_directory(resolved, ec)) {
                out_error = "No se pudo crear la carpeta (revisa la ruta o permisos).";
                return false;
            }
#if !defined(_WIN32) && !defined(_WIN64)
            if (::access(resolved.c_str(), W_OK | X_OK) != 0) {
                out_error = "Sin permisos de escritura en esta carpeta.";
                return false;
            }
#endif
        } else {
            std::filesystem::path anc = resolved.parent_path();
            while (!anc.empty() && !std::filesystem::exists(anc, ec)) {
                std::filesystem::path parent = anc.parent_path();
                if (parent == anc) break;
                anc = parent;
            }
            if (anc.empty() || !std::filesystem::exists(anc, ec) || !std::filesystem::is_directory(anc, ec)) {
                out_error = "Sin permisos de escritura en la carpeta padre.";
                return false;
            }
#if !defined(_WIN32) && !defined(_WIN64)
            if (::access(anc.c_str(), W_OK | X_OK) != 0) {
                out_error = "Sin permisos de escritura en la carpeta padre.";
                return false;
            }
#endif
        }
    }

    out_resolved = resolved;
    out_error.clear();
    return true;
}

std::string Config::format_display_path(const std::filesystem::path& path) {
    if (path.empty()) return {};
    std::string p = path.string();
    std::string home = get_home_directory().string();
    while (home.size() > 1 && (home.back() == '/' || home.back() == '\\')) {
        home.pop_back();
    }
    if (!home.empty() && home != "/" && p.rfind(home, 0) == 0) {
        if (p.size() == home.size()) {
            return "~";
        }
        if (p[home.size()] == '/' || p[home.size()] == '\\') {
            return "~" + p.substr(home.size());
        }
    }
    return p;
}

nlohmann::json Config::to_json() const {
    nlohmann::json presets_arr = nlohmann::json::array();
    for (const auto& p : saved_filter_presets) {
        presets_arr.push_back(nlohmann::json{
            {"name", p.name},
            {"keywords", p.keywords},
            {"resolution_idx", p.resolution_idx},
            {"resolution_at_least", p.resolution_at_least},
            {"custom_resolution", p.custom_resolution},
            {"ratios", p.ratios},
            {"hide_ai_art", p.hide_ai_art},
            {"only_png", p.only_png},
            {"cat_general", p.cat_general},
            {"cat_anime", p.cat_anime},
            {"cat_people", p.cat_people},
            {"cat_sketchy", p.cat_sketchy},
            {"thematic_tags", p.thematic_tags},
            {"sort_idx", p.sort_idx},
            {"top_range_idx", p.top_range_idx},
            {"palette_colors", p.palette_colors},
            {"excluded_colors", p.excluded_colors},
            {"palette_strict", p.palette_strict},
            {"temperature_idx", p.temperature_idx},
            {"luminance_idx", p.luminance_idx}
        });
    }

    return nlohmann::json{
        {"wallpaper_dir", wallpaper_dir.string()},
        {"preferred_resolution", to_string(preferred_resolution)},
        {"dark_mode", dark_mode},
        {"results_per_page", results_per_page},
        {"download_concurrency", download_concurrency},
        {"auto_set_wallpaper", auto_set_wallpaper},
        {"desktop_environment", to_string(desktop_environment)},
        {"custom_wallpaper_command", custom_wallpaper_command},
        {"github_repo", github_repo},
        {"check_updates_on_startup", check_updates_on_startup},
        {"max_vram_cache_mb", max_vram_cache_mb},
        {"max_disk_cache_mb", max_disk_cache_mb},
        {"resolution_at_least", resolution_at_least},
        {"hide_ai_art", hide_ai_art},
        {"card_zoom_width", card_zoom_width},
        {"saved_filter_presets", presets_arr},
        {"theme_preset", theme_preset},
        {"custom_theme_enabled", custom_theme_enabled},
        {"custom_background_hex", custom_background_hex},
        {"custom_panels_enabled", custom_panels_enabled},
        {"custom_panels_hex", custom_panels_hex},
        {"custom_accent_enabled", custom_accent_enabled},
        {"custom_accent_hex", custom_accent_hex},
        {"clean_gallery_view", clean_gallery_view},
        {"auto_hide_fullscreen_controls", auto_hide_fullscreen_controls},
        {"pin_filters_panel", pin_filters_panel},
        {"target_monitor", target_monitor},
        {"sync_desktop_accent", sync_desktop_accent},
        {"post_apply_command", post_apply_command},
        {"slideshow_interval_minutes", slideshow_interval_minutes},
        {"slideshow_source", slideshow_source}
    };
}

void Config::from_json(const nlohmann::json& j) {
    if (j.contains("wallpaper_dir") && j["wallpaper_dir"].is_string()) {
        std::string raw_dir = j["wallpaper_dir"].get<std::string>();
        std::filesystem::path expanded = expand_user_path(raw_dir);
        if (!expanded.empty()) {
            wallpaper_dir = std::move(expanded);
        }
    }
    if (j.contains("preferred_resolution") && j["preferred_resolution"].is_string()) {
        preferred_resolution = resolution_filter_from_string(j["preferred_resolution"].get<std::string>());
    }
    if (j.contains("dark_mode") && j["dark_mode"].is_boolean()) {
        dark_mode = j["dark_mode"].get<bool>();
    }
    if (j.contains("results_per_page") && j["results_per_page"].is_number_integer()) {
        results_per_page = std::clamp(j["results_per_page"].get<int>(), 1, 200);
    }
    if (j.contains("download_concurrency") && j["download_concurrency"].is_number_integer()) {
        download_concurrency = std::clamp(j["download_concurrency"].get<int>(), 1, 16);
    }
    if (j.contains("auto_set_wallpaper") && j["auto_set_wallpaper"].is_boolean()) {
        auto_set_wallpaper = j["auto_set_wallpaper"].get<bool>();
    }
    if (j.contains("desktop_environment") && j["desktop_environment"].is_string()) {
        desktop_environment = desktop_environment_from_string(j["desktop_environment"].get<std::string>());
    }
    if (j.contains("custom_wallpaper_command") && j["custom_wallpaper_command"].is_string()) {
        custom_wallpaper_command = j["custom_wallpaper_command"].get<std::string>();
    }
    if (j.contains("github_repo") && j["github_repo"].is_string()) {
        github_repo = j["github_repo"].get<std::string>();
    }
    if (j.contains("check_updates_on_startup") && j["check_updates_on_startup"].is_boolean()) {
        check_updates_on_startup = j["check_updates_on_startup"].get<bool>();
    }
    if (j.contains("max_vram_cache_mb") && j["max_vram_cache_mb"].is_number_unsigned()) {
        max_vram_cache_mb = std::clamp<size_t>(j["max_vram_cache_mb"].get<size_t>(), 64, 2048);
    }
    if (j.contains("max_disk_cache_mb") && j["max_disk_cache_mb"].is_number_unsigned()) {
        max_disk_cache_mb = std::clamp<size_t>(j["max_disk_cache_mb"].get<size_t>(), 32, 4096);
    }
    if (j.contains("resolution_at_least") && j["resolution_at_least"].is_boolean()) {
        resolution_at_least = j["resolution_at_least"].get<bool>();
    }
    if (j.contains("hide_ai_art") && j["hide_ai_art"].is_boolean()) {
        hide_ai_art = j["hide_ai_art"].get<bool>();
    }
    if (j.contains("card_zoom_width") && j["card_zoom_width"].is_number()) {
        card_zoom_width = std::clamp(j["card_zoom_width"].get<float>(), 160.0f, 480.0f);
    }

    // Presets personales de filtros
    if (j.contains("saved_filter_presets") && j["saved_filter_presets"].is_array()) {
        saved_filter_presets.clear();
        for (const auto& el : j["saved_filter_presets"]) {
            if (!el.is_object()) continue;
            SavedFilterPreset p;
            p.name = el.value("name", "");
            if (p.name.empty()) continue;
            p.keywords = el.value("keywords", "");
            p.resolution_idx = std::clamp(el.value("resolution_idx", 0), 0, 6);
            p.resolution_at_least = el.value("resolution_at_least", true);
            p.custom_resolution = el.value("custom_resolution", "");
            p.ratios = el.value("ratios", std::vector<std::string>{});
            p.hide_ai_art = el.value("hide_ai_art", false);
            p.only_png = el.value("only_png", false);
            p.cat_general = el.value("cat_general", true);
            p.cat_anime = el.value("cat_anime", true);
            p.cat_people = el.value("cat_people", true);
            p.cat_sketchy = el.value("cat_sketchy", false);
            p.thematic_tags = el.value("thematic_tags", std::vector<std::string>{});
            p.sort_idx = std::clamp(el.value("sort_idx", 0), 0, 6);
            p.top_range_idx = std::clamp(el.value("top_range_idx", 5), 0, 5);
            p.palette_colors = el.value("palette_colors", std::vector<std::string>{});
            if (p.palette_colors.size() > 5) p.palette_colors.resize(5);
            p.excluded_colors = el.value("excluded_colors", std::vector<std::string>{});
            if (p.excluded_colors.size() > 5) p.excluded_colors.resize(5);
            p.palette_strict = el.value("palette_strict", true);
            p.temperature_idx = std::clamp(el.value("temperature_idx", 0), 0, 3);
            p.luminance_idx = std::clamp(el.value("luminance_idx", 0), 0, 2);
            saved_filter_presets.push_back(std::move(p));
            if (saved_filter_presets.size() >= 12) break;
        }
    }

    // Lectura con compatibilidad retroactiva total frente a nombres de claves anteriores
    auto read_int = [&](const char* key, const char* legacy_key, int& dst, int lo, int hi) {
        if (j.contains(key) && j[key].is_number_integer()) {
            dst = std::clamp(j[key].get<int>(), lo, hi);
        } else if (legacy_key && j.contains(legacy_key) && j[legacy_key].is_number_integer()) {
            dst = std::clamp(j[legacy_key].get<int>(), lo, hi);
        }
    };
    auto read_bool = [&](const char* key, const char* legacy_key, bool& dst) {
        if (j.contains(key) && j[key].is_boolean()) {
            dst = j[key].get<bool>();
        } else if (legacy_key && j.contains(legacy_key) && j[legacy_key].is_boolean()) {
            dst = j[legacy_key].get<bool>();
        }
    };
    auto read_str = [&](const char* key, const char* legacy_key, std::string& dst) {
        if (j.contains(key) && j[key].is_string()) {
            dst = j[key].get<std::string>();
        } else if (legacy_key && j.contains(legacy_key) && j[legacy_key].is_string()) {
            dst = j[legacy_key].get<std::string>();
        }
    };

    read_int("theme_preset", "theme_atmosphere", theme_preset, 0, 7);
    read_bool("custom_theme_enabled", "custom_bg_enabled", custom_theme_enabled);
    read_str("custom_background_hex", "custom_bg_hex", custom_background_hex);
    read_bool("custom_panels_enabled", "custom_surface_enabled", custom_panels_enabled);
    read_str("custom_panels_hex", "custom_surface_hex", custom_panels_hex);
    read_bool("custom_accent_enabled", nullptr, custom_accent_enabled);
    read_str("custom_accent_hex", nullptr, custom_accent_hex);
    read_bool("clean_gallery_view", "relaxed_mode", clean_gallery_view);
    read_bool("auto_hide_fullscreen_controls", "auto_hide_fullscreen_hud", auto_hide_fullscreen_controls);
    read_bool("pin_filters_panel", nullptr, pin_filters_panel);
    read_str("target_monitor", nullptr, target_monitor);
    read_bool("sync_desktop_accent", "sync_accent_color", sync_desktop_accent);
    read_str("post_apply_command", "accent_hook_command", post_apply_command);
    read_int("slideshow_interval_minutes", "auto_rotate_minutes", slideshow_interval_minutes, 0, 1440);
    read_int("slideshow_source", "auto_rotate_source", slideshow_source, 0, 2);
}

bool Config::load(const std::filesystem::path& custom_path) {
    std::filesystem::path path = custom_path.empty() ? get_default_config_path() : custom_path;
    std::error_code ec;
    if (!std::filesystem::exists(path, ec)) {
        return false;
    }

    try {
        std::ifstream file(path);
        if (!file.is_open()) {
            return false;
        }
        nlohmann::json j;
        file >> j;
        from_json(j);
        return true;
    } catch (const std::exception& e) {
        std::cerr << "Error loading config from " << path << ": " << e.what() << '\n';
        return false;
    }
}

bool Config::save(const std::filesystem::path& custom_path) const {
    std::filesystem::path path = custom_path.empty() ? get_default_config_path() : custom_path;
    try {
        std::error_code ec;
        if (path.has_parent_path()) {
            std::filesystem::create_directories(path.parent_path(), ec);
        }

        std::ofstream file(path);
        if (!file.is_open()) {
            return false;
        }

        nlohmann::json j = to_json();
        file << j.dump(4) << '\n';
        return true;
    } catch (const std::exception& e) {
        std::cerr << "Error saving config to " << path << ": " << e.what() << '\n';
        return false;
    }
}

} // namespace wallpaper
