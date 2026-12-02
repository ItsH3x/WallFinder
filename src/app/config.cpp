#include "app/config.hpp"
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <iostream>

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
    theme_atmosphere = 0;
    custom_bg_enabled = false;
    custom_bg_hex = "#141210";
    custom_surface_enabled = false;
    custom_surface_hex = "#1d1a17";
    custom_accent_enabled = false;
    custom_accent_hex = "#7c83ff";
    relaxed_mode = true;
    auto_hide_fullscreen_hud = true;
    target_monitor.clear();
    sync_accent_color = false;
    accent_hook_command.clear();
    auto_rotate_minutes = 0;
    auto_rotate_source = 0;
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

nlohmann::json Config::to_json() const {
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
        {"theme_atmosphere", theme_atmosphere},
        {"custom_bg_enabled", custom_bg_enabled},
        {"custom_bg_hex", custom_bg_hex},
        {"custom_surface_enabled", custom_surface_enabled},
        {"custom_surface_hex", custom_surface_hex},
        {"custom_accent_enabled", custom_accent_enabled},
        {"custom_accent_hex", custom_accent_hex},
        {"relaxed_mode", relaxed_mode},
        {"auto_hide_fullscreen_hud", auto_hide_fullscreen_hud},
        {"target_monitor", target_monitor},
        {"sync_accent_color", sync_accent_color},
        {"accent_hook_command", accent_hook_command},
        {"auto_rotate_minutes", auto_rotate_minutes},
        {"auto_rotate_source", auto_rotate_source}
    };
}

void Config::from_json(const nlohmann::json& j) {
    if (j.contains("wallpaper_dir") && j["wallpaper_dir"].is_string()) {
        wallpaper_dir = std::filesystem::path(j["wallpaper_dir"].get<std::string>());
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
    if (j.contains("theme_atmosphere") && j["theme_atmosphere"].is_number_integer()) {
        theme_atmosphere = std::clamp(j["theme_atmosphere"].get<int>(), 0, 7);
    }
    if (j.contains("custom_bg_enabled") && j["custom_bg_enabled"].is_boolean()) {
        custom_bg_enabled = j["custom_bg_enabled"].get<bool>();
    }
    if (j.contains("custom_bg_hex") && j["custom_bg_hex"].is_string()) {
        custom_bg_hex = j["custom_bg_hex"].get<std::string>();
    }
    if (j.contains("custom_surface_enabled") && j["custom_surface_enabled"].is_boolean()) {
        custom_surface_enabled = j["custom_surface_enabled"].get<bool>();
    }
    if (j.contains("custom_surface_hex") && j["custom_surface_hex"].is_string()) {
        custom_surface_hex = j["custom_surface_hex"].get<std::string>();
    }
    if (j.contains("custom_accent_enabled") && j["custom_accent_enabled"].is_boolean()) {
        custom_accent_enabled = j["custom_accent_enabled"].get<bool>();
    }
    if (j.contains("custom_accent_hex") && j["custom_accent_hex"].is_string()) {
        custom_accent_hex = j["custom_accent_hex"].get<std::string>();
    }
    if (j.contains("relaxed_mode") && j["relaxed_mode"].is_boolean()) {
        relaxed_mode = j["relaxed_mode"].get<bool>();
    }
    if (j.contains("auto_hide_fullscreen_hud") && j["auto_hide_fullscreen_hud"].is_boolean()) {
        auto_hide_fullscreen_hud = j["auto_hide_fullscreen_hud"].get<bool>();
    }
    if (j.contains("target_monitor") && j["target_monitor"].is_string()) {
        target_monitor = j["target_monitor"].get<std::string>();
    }
    if (j.contains("sync_accent_color") && j["sync_accent_color"].is_boolean()) {
        sync_accent_color = j["sync_accent_color"].get<bool>();
    }
    if (j.contains("accent_hook_command") && j["accent_hook_command"].is_string()) {
        accent_hook_command = j["accent_hook_command"].get<std::string>();
    }
    if (j.contains("auto_rotate_minutes") && j["auto_rotate_minutes"].is_number_integer()) {
        auto_rotate_minutes = std::clamp(j["auto_rotate_minutes"].get<int>(), 0, 1440);
    }
    if (j.contains("auto_rotate_source") && j["auto_rotate_source"].is_number_integer()) {
        auto_rotate_source = std::clamp(j["auto_rotate_source"].get<int>(), 0, 2);
    }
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
