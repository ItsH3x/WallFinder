#pragma once

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <nlohmann/json.hpp>
#include <string>
#include <string_view>
#include <vector>

namespace wallpaper {

enum class DesktopEnvironment {
    KDE_PLASMA,
    GNOME,
    CINNAMON,
    MATE,
    XFCE,
    LXQT,
    LXDE,
    BUDGIE,
    PANTHEON,
    COSMIC,
    DEEPIN,
    ENLIGHTENMENT,
    TRINITY,
    HYPRLAND,
    SWAY,
    WAYLAND_COMPOSITOR, // Niri, River, Wayfire, Labwc, dwl, Weston, etc.
    X11_GENERIC,        // i3, bspwm, awesome, dwm, openbox, fluxbox, qtile, xmonad, icewm...
    MACOS,
    WINDOWS,
    UNKNOWN
};

enum class ResolutionFilter {
    ANY,
    FHD_1080P,      // 1920x1080
    QHD_1440P,      // 2560x1440
    UHD_4K,         // 3840x2160
    ULTRAWIDE_21_9, // 3440x1440 or 2560x1080
    CUSTOM
};

struct WallpaperItem {
    std::string id;
    std::string preview_url;
    std::string full_url;
    std::string local_path; // Ruta en disco cuando proviene de la pestaña 'Descargados'
    int width{0};
    int height{0};
    std::string aspect_ratio;
    uint64_t file_size{0};
    std::string file_type;
    std::vector<std::string> tags;
    std::vector<std::string> colors;
    std::string source;
    std::string original_source_url;
    std::string uploader;
    std::string web_url;
    int views{0};
    int favorites_count{0};

    // Etiquetas precalculadas para evitar formateos con ostringstream/stof en cada fotograma
    std::string cached_res_label;
    std::string cached_size_label;
    std::string cached_ratio_label;

    void populate_display_labels() {
        if (width > 0 && height > 0) {
            cached_res_label = std::to_string(width) + "x" + std::to_string(height);
        } else {
            cached_res_label.clear();
        }

        if (file_size > 0) {
            char buf[32];
            if (file_size >= 1024ULL * 1024ULL) {
                std::snprintf(buf, sizeof(buf), "%.1f MB", static_cast<double>(file_size) / (1024.0 * 1024.0));
            } else if (file_size >= 1024ULL) {
                std::snprintf(buf, sizeof(buf), "%.1f KB", static_cast<double>(file_size) / 1024.0);
            } else {
                std::snprintf(buf, sizeof(buf), "%llu B", static_cast<unsigned long long>(file_size));
            }
            cached_size_label = buf;
        } else {
            cached_size_label.clear();
        }

        float r = 0.0f;
        if (!aspect_ratio.empty()) {
            try { r = std::stof(aspect_ratio); } catch (...) {}
        }
        if (r <= 0.0f && width > 0 && height > 0) {
            r = static_cast<float>(width) / static_cast<float>(height);
        }

        cached_ratio_label.clear();
        if (r > 0.0f) {
            if (std::abs(r - (16.0f / 9.0f)) < 0.035f) cached_ratio_label = "16:9";
            else if (std::abs(r - (21.0f / 9.0f)) < 0.07f || std::abs(r - 2.37f) < 0.07f) cached_ratio_label = "21:9";
            else if (std::abs(r - (16.0f / 10.0f)) < 0.035f) cached_ratio_label = "16:10";
            else if (std::abs(r - (4.0f / 3.0f)) < 0.035f) cached_ratio_label = "4:3";
            else if (std::abs(r - (9.0f / 16.0f)) < 0.035f) cached_ratio_label = "9:16";
            else if (std::abs(r - 1.0f) < 0.035f) cached_ratio_label = "1:1";
            else if (std::abs(r - (32.0f / 9.0f)) < 0.08f) cached_ratio_label = "32:9";
        }
    }
};

// Helper string conversions
inline std::string to_string(DesktopEnvironment de) {
    switch (de) {
        case DesktopEnvironment::KDE_PLASMA:         return "KDE Plasma";
        case DesktopEnvironment::GNOME:              return "GNOME";
        case DesktopEnvironment::CINNAMON:           return "Cinnamon";
        case DesktopEnvironment::MATE:               return "MATE";
        case DesktopEnvironment::XFCE:               return "XFCE";
        case DesktopEnvironment::LXQT:               return "LXQt";
        case DesktopEnvironment::LXDE:               return "LXDE";
        case DesktopEnvironment::BUDGIE:             return "Budgie";
        case DesktopEnvironment::PANTHEON:           return "Pantheon";
        case DesktopEnvironment::COSMIC:             return "COSMIC";
        case DesktopEnvironment::DEEPIN:             return "Deepin";
        case DesktopEnvironment::ENLIGHTENMENT:      return "Enlightenment";
        case DesktopEnvironment::TRINITY:            return "Trinity (TDE)";
        case DesktopEnvironment::HYPRLAND:           return "Hyprland";
        case DesktopEnvironment::SWAY:               return "Sway";
        case DesktopEnvironment::WAYLAND_COMPOSITOR: return "Wayland Compositor";
        case DesktopEnvironment::X11_GENERIC:        return "X11 Generic";
        case DesktopEnvironment::MACOS:              return "macOS";
        case DesktopEnvironment::WINDOWS:            return "Windows";
        case DesktopEnvironment::UNKNOWN:
        default:                                     return "Unknown";
    }
}

inline DesktopEnvironment desktop_environment_from_string(std::string_view str) {
    std::string lower(str);
    std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });

    if (lower == "kde plasma" || lower == "kde" || lower == "plasma") return DesktopEnvironment::KDE_PLASMA;
    if (lower == "cinnamon" || lower == "x-cinnamon")                 return DesktopEnvironment::CINNAMON;
    if (lower == "mate")                                              return DesktopEnvironment::MATE;
    if (lower == "xfce" || lower == "xfce4")                          return DesktopEnvironment::XFCE;
    if (lower == "lxqt")                                              return DesktopEnvironment::LXQT;
    if (lower == "lxde")                                              return DesktopEnvironment::LXDE;
    if (lower == "budgie" || lower == "budgie:gnome")                 return DesktopEnvironment::BUDGIE;
    if (lower == "pantheon" || lower == "elementary")                 return DesktopEnvironment::PANTHEON;
    if (lower == "cosmic")                                            return DesktopEnvironment::COSMIC;
    if (lower == "deepin" || lower == "dde")                          return DesktopEnvironment::DEEPIN;
    if (lower == "enlightenment" || lower == "moksha" || lower == "e17") return DesktopEnvironment::ENLIGHTENMENT;
    if (lower == "trinity (tde)" || lower == "trinity" || lower == "tde") return DesktopEnvironment::TRINITY;
    if (lower == "gnome" || lower == "ubuntu:gnome")                  return DesktopEnvironment::GNOME;
    if (lower == "hyprland")                                          return DesktopEnvironment::HYPRLAND;
    if (lower == "sway")                                              return DesktopEnvironment::SWAY;
    if (lower == "wayland compositor" || lower == "wayland" ||
        lower == "niri" || lower == "river" || lower == "wayfire" ||
        lower == "labwc" || lower == "dwl" || lower == "weston")      return DesktopEnvironment::WAYLAND_COMPOSITOR;
    if (lower == "x11 generic" || lower == "x11" || lower == "i3" ||
        lower == "bspwm" || lower == "awesome" || lower == "dwm" ||
        lower == "openbox" || lower == "fluxbox" || lower == "qtile" ||
        lower == "xmonad" || lower == "icewm")                        return DesktopEnvironment::X11_GENERIC;
    if (lower == "macos" || lower == "darwin" || lower == "osx")      return DesktopEnvironment::MACOS;
    if (lower == "windows" || lower == "win32")                       return DesktopEnvironment::WINDOWS;
    return DesktopEnvironment::UNKNOWN;
}

inline std::string to_string(ResolutionFilter res) {
    switch (res) {
        case ResolutionFilter::FHD_1080P:      return "1080p (FHD)";
        case ResolutionFilter::QHD_1440P:      return "1440p (QHD)";
        case ResolutionFilter::UHD_4K:         return "4K (UHD)";
        case ResolutionFilter::ULTRAWIDE_21_9: return "Ultrawide (21:9)";
        case ResolutionFilter::CUSTOM:         return "Custom";
        case ResolutionFilter::ANY:
        default:                               return "Any";
    }
}

inline ResolutionFilter resolution_filter_from_string(std::string_view str) {
    if (str == "1080p (FHD)" || str == "1080p" || str == "FHD")             return ResolutionFilter::FHD_1080P;
    if (str == "1440p (QHD)" || str == "1440p" || str == "QHD")             return ResolutionFilter::QHD_1440P;
    if (str == "4K (UHD)" || str == "4K" || str == "UHD")                   return ResolutionFilter::UHD_4K;
    if (str == "Ultrawide (21:9)" || str == "Ultrawide" || str == "21:9")    return ResolutionFilter::ULTRAWIDE_21_9;
    if (str == "Custom")                                                    return ResolutionFilter::CUSTOM;
    return ResolutionFilter::ANY;
}

// JSON serialization support
inline void to_json(nlohmann::json& j, const WallpaperItem& item) {
    j = nlohmann::json{
        {"id", item.id},
        {"preview_url", item.preview_url},
        {"full_url", item.full_url},
        {"local_path", item.local_path},
        {"width", item.width},
        {"height", item.height},
        {"aspect_ratio", item.aspect_ratio},
        {"file_size", item.file_size},
        {"file_type", item.file_type},
        {"tags", item.tags},
        {"colors", item.colors},
        {"source", item.source},
        {"original_source_url", item.original_source_url},
        {"uploader", item.uploader},
        {"web_url", item.web_url},
        {"views", item.views},
        {"favorites_count", item.favorites_count}
    };
}

inline void from_json(const nlohmann::json& j, WallpaperItem& item) {
    j.at("id").get_to(item.id);
    item.preview_url = j.value("preview_url", "");
    item.full_url = j.value("full_url", "");
    item.local_path = j.value("local_path", "");
    item.width = j.value("width", 0);
    item.height = j.value("height", 0);
    item.aspect_ratio = j.value("aspect_ratio", "");
    item.file_size = j.value("file_size", static_cast<uint64_t>(0));
    item.file_type = j.value("file_type", "");
    item.tags = j.value("tags", std::vector<std::string>{});
    item.colors = j.value("colors", std::vector<std::string>{});
    item.source = j.value("source", "");
    item.original_source_url = j.value("original_source_url", "");
    item.uploader = j.value("uploader", "");
    item.web_url = j.value("web_url", "");
    item.views = j.value("views", 0);
    item.favorites_count = j.value("favorites_count", 0);
    item.populate_display_labels();
}

} // namespace wallpaper
