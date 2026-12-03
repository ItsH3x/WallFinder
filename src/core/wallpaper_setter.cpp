#include "core/wallpaper_setter.hpp"
#include "app/platform.hpp"
#include "core/color_math.hpp"
#include "stb_image.h"

#include <GLFW/glfw3.h>
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>

#if defined(_WIN32) || defined(_WIN64)
    #ifndef WIN32_LEAN_AND_MEAN
        #define WIN32_LEAN_AND_MEAN
    #endif
    #ifndef NOMINMAX
        #define NOMINMAX
    #endif
    #include <windows.h>
#else
    #include <sys/wait.h>
    #include <unistd.h>
#endif

namespace wallpaper {

namespace {

using platform::escape_shell_arg;
using platform::find_executable;
using platform::is_executable_file;

std::string sanitize_wallpaper_id(std::string clean_id) {
    if (clean_id.rfind("wallhaven-", 0) == 0) {
        clean_id = clean_id.substr(10);
    } else if (clean_id.rfind("wallhaven_", 0) == 0) {
        clean_id = clean_id.substr(10);
    }
    if (clean_id.size() > 5 && clean_id.substr(clean_id.size() - 5) == "_full") {
        clean_id = clean_id.substr(0, clean_id.size() - 5);
    }
    for (char& c : clean_id) {
        if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_' && c != '-') {
            c = '_';
        }
    }
    if (clean_id.empty()) {
        clean_id = "unknown";
    }
    return clean_id;
}

std::string expand_custom_command(std::string_view tpl, const std::filesystem::path& abs_path) {
    std::string escaped = escape_shell_arg(abs_path.string());
    std::string out;
    out.reserve(tpl.size() + escaped.size() + 4);
    bool replaced = false;
    for (size_t i = 0; i < tpl.size(); ++i) {
        if (tpl[i] == '%' && i + 1 < tpl.size() && tpl[i + 1] == 'f') {
            out += escaped;
            replaced = true;
            ++i;
        } else {
            out += tpl[i];
        }
    }
    if (!replaced) {
        out += " " + escaped;
    }
    return out;
}

std::string path_to_file_uri(const std::filesystem::path& abs_path) {
    static constexpr char kHex[] = "0123456789ABCDEF";
    const std::string raw = abs_path.string();
    std::string uri;
    uri.reserve(raw.size() + 16);
    uri += "file://";
    for (unsigned char c : raw) {
        bool safe = (c >= 'A' && c <= 'Z') ||
                    (c >= 'a' && c <= 'z') ||
                    (c >= '0' && c <= '9') ||
                    c == '/' || c == '-' || c == '_' || c == '.' || c == '~';
        if (safe) {
            uri += static_cast<char>(c);
        } else {
            uri += '%';
            uri += kHex[(c >> 4) & 0x0F];
            uri += kHex[c & 0x0F];
        }
    }
    return uri;
}

std::string escape_js_str(std::string_view s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (char c : s) {
        if (c == '\\' || c == '"') {
            out += '\\';
            out += c;
        } else if (c == '\n') {
            out += "\\n";
        } else if (c == '\r') {
            out += "\\r";
        } else {
            out += c;
        }
    }
    return out;
}

std::string get_kde_dbus_command(const std::filesystem::path& abs_path, int target_screen_idx = -1) {
    std::string qdbus_tool;
    for (const char* cand : { "qdbus6", "qdbus", "qdbus-qt6", "qdbus-qt5" }) {
        qdbus_tool = find_executable(cand);
        if (!qdbus_tool.empty()) break;
    }

    std::string cond = (target_screen_idx >= 0)
        ? ("if (d.screen == " + std::to_string(target_screen_idx) + ") ")
        : "";

    std::string uri_js = escape_js_str(path_to_file_uri(abs_path));
    std::string js = "var allDesktops = desktops();for (var i=0;i<allDesktops.length;i++) {"
                     "var d = allDesktops[i];" + cond + "{"
                     "d.wallpaperPlugin = \"org.kde.image\";"
                     "d.currentConfigGroup = Array(\"Wallpaper\", \"org.kde.image\", \"General\");"
                     "d.writeConfig(\"Image\", \"" + uri_js + "\");}}";

    if (!qdbus_tool.empty()) {
        return escape_shell_arg(qdbus_tool) + " org.kde.plasmashell /PlasmaShell org.kde.PlasmaShell.evaluateScript " + escape_shell_arg(js);
    }

    std::string gdbus = find_executable("gdbus");
    if (!gdbus.empty()) {
        return escape_shell_arg(gdbus) + " call --session --dest org.kde.plasmashell --object-path /PlasmaShell "
               "--method org.kde.PlasmaShell.evaluateScript " + escape_shell_arg(js);
    }

    std::string dbus_send = find_executable("dbus-send");
    if (!dbus_send.empty()) {
        return escape_shell_arg(dbus_send) + " --session --dest=org.kde.plasmashell --type=method_call "
               "/PlasmaShell org.kde.PlasmaShell.evaluateScript string:" + escape_shell_arg(js);
    }

    return "qdbus org.kde.plasmashell /PlasmaShell org.kde.PlasmaShell.evaluateScript " + escape_shell_arg(js);
}

std::string build_detached_daemon_cmd(std::string_view proc_name,
                                      const std::string& full_daemon_invocation,
                                      const std::string& target_monitor = "") {
    // Compatible con BusyBox/Alpine (sin pkill garantizado) y evita apagar otros monitores al usar swaybg -o <salida>
    std::string stop_part;
    if (!target_monitor.empty() && proc_name == "swaybg") {
        std::string pattern = "swaybg -o " + target_monitor + " ";
        stop_part = "if command -v pkill >/dev/null 2>&1; then pkill -f " + escape_shell_arg(pattern) + " >/dev/null 2>&1 || true; fi";
    } else {
        std::string p = escape_shell_arg(proc_name);
        stop_part = "if command -v pkill >/dev/null 2>&1; then pkill -x " + p +
                    " >/dev/null 2>&1 || true; elif command -v killall >/dev/null 2>&1; then killall " + p +
                    " >/dev/null 2>&1 || true; fi";
    }
    return "(" + stop_part + "; nohup " + full_daemon_invocation + " >/dev/null 2>&1 </dev/null &)";
}

std::string build_swww_cmd(const std::string& tool_name,
                           const std::string& tool_bin,
                           const std::string& mon_arg,
                           const std::string& escaped_path) {
    std::string escaped_bin = escape_shell_arg(tool_bin);
    std::string img_cmd = escaped_bin + " img" + mon_arg + " " + escaped_path;
    std::string daemon_bin = find_executable(tool_name + "-daemon");
    if (!daemon_bin.empty()) {
        return "(" + escaped_bin + " query >/dev/null 2>&1 || (nohup " + escape_shell_arg(daemon_bin) +
               " >/dev/null 2>&1 </dev/null & sleep 0.35)) && " + img_cmd;
    }
    return img_cmd;
}

std::string escape_applescript_str(std::string_view s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (char c : s) {
        if (c == '\\' || c == '"') out += '\\';
        out += c;
    }
    return out;
}

std::string escape_ron_str(std::string_view s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (char c : s) {
        if (c == '\\' || c == '"') out += '\\';
        out += c;
    }
    return out;
}

bool write_cosmic_wallpaper_config(const std::filesystem::path& abs_path) {
    const char* xdg_cfg = std::getenv("XDG_CONFIG_HOME");
    std::filesystem::path cfg_root = (xdg_cfg && *xdg_cfg != '\0')
        ? std::filesystem::path(xdg_cfg)
        : (Config::get_home_directory() / ".config");

    std::filesystem::path cosmic_dir = cfg_root / "cosmic" / "com.system76.CosmicBackground" / "v1";
    std::error_code ec;
    std::filesystem::create_directories(cosmic_dir, ec);
    if (ec) return false;

    std::ofstream ofs(cosmic_dir / "all", std::ios::trunc);
    if (!ofs.is_open()) return false;

    ofs << "(\n"
        << "    output: \"all\",\n"
        << "    source: Path(\"" << escape_ron_str(abs_path.string()) << "\"),\n"
        << "    filter_by_theme: true,\n"
        << "    rotation_frequency: 300,\n"
        << "    filter_method: Lanczos,\n"
        << "    scaling_mode: Zoom,\n"
        << "    sampling_method: Alphanumeric,\n"
        << ")\n";
    return ofs.good();
}

bool safe_link_or_copy(const std::filesystem::path& source, const std::filesystem::path& target) {
    std::error_code ec;
    if (std::filesystem::exists(target, ec) || std::filesystem::is_symlink(target, ec)) {
        std::filesystem::remove(target, ec);
    }
    ec.clear();
    std::filesystem::create_symlink(source, target, ec);
    if (!ec) {
        return true;
    }
    ec.clear();
    return std::filesystem::copy_file(source, target, std::filesystem::copy_options::overwrite_existing, ec);
}

std::string xml_escape(std::string_view str) {
    std::string res;
    res.reserve(str.size());
    for (char c : str) {
        switch (c) {
            case '&':  res += "&amp;"; break;
            case '<':  res += "&lt;"; break;
            case '>':  res += "&gt;"; break;
            case '\"': res += "&quot;"; break;
            case '\'': res += "&apos;"; break;
            default:   res += c; break;
        }
    }
    return res;
}

void write_freedesktop_wp_xml(
    const std::filesystem::path& xml_path,
    std::string_view dtd_name,
    const std::string& clean_id,
    const std::filesystem::path& abs_source) {
    std::ofstream xml_file(xml_path);
    if (!xml_file.is_open()) return;
    xml_file << "<?xml version=\"1.0\"?>\n"
             << "<!DOCTYPE wallpapers SYSTEM \"" << dtd_name << "\">\n"
             << "<wallpapers>\n"
             << "  <wallpaper deleted=\"false\">\n"
             << "    <name>Wallhaven " << clean_id << "</name>\n"
             << "    <filename>" << xml_escape(abs_source.string()) << "</filename>\n"
             << "    <options>zoom</options>\n"
             << "    <pcolor>#000000</pcolor>\n"
             << "    <scolor>#000000</scolor>\n"
             << "  </wallpaper>\n"
             << "</wallpapers>\n";
}

} // namespace

WallpaperSetter::WallpaperSetter(std::optional<DesktopEnvironment> de) {
    if (de.has_value() && *de != DesktopEnvironment::UNKNOWN) {
        desktop_env_ = *de;
    } else {
        DesktopEnvironment detected = Config::instance().get_desktop_environment();
        if (detected != DesktopEnvironment::UNKNOWN) {
            desktop_env_ = detected;
        } else {
            desktop_env_ = Config::detect_desktop_environment();
        }
    }
}

std::filesystem::path WallpaperSetter::get_preview_cache_path(const std::string& id) {
    return Config::get_cache_directory() / "previews" / ("full_" + sanitize_wallpaper_id(id) + ".bin");
}

std::filesystem::path WallpaperSetter::build_filename(
    const WallpaperItem& item,
    const std::filesystem::path& destination_dir) {

    std::string clean_id = sanitize_wallpaper_id(item.id);

    std::string ext;
    if (!item.full_url.empty()) {
        auto pos = item.full_url.rfind('.');
        if (pos != std::string::npos && pos + 1 < item.full_url.length()) {
            std::string candidate = item.full_url.substr(pos);
            auto qpos = candidate.find('?');
            if (qpos != std::string::npos) {
                candidate = candidate.substr(0, qpos);
            }
            std::transform(candidate.begin(), candidate.end(), candidate.begin(), [](unsigned char c) {
                return static_cast<char>(std::tolower(c));
            });
            if (candidate == ".jpg" || candidate == ".jpeg" || candidate == ".png" ||
                candidate == ".webp" || candidate == ".bmp" || candidate == ".avif" ||
                candidate == ".jxl") {
                ext = candidate;
            }
        }
    }

    if (ext.empty() && !item.file_type.empty()) {
        std::string ft = item.file_type;
        std::transform(ft.begin(), ft.end(), ft.begin(), [](unsigned char c) {
            return static_cast<char>(std::tolower(c));
        });
        if (ft == "image/jpeg" || ft == "image/jpg" || ft == "jpeg" || ft == "jpg") {
            ext = ".jpg";
        } else if (ft == "image/png" || ft == "png") {
            ext = ".png";
        } else if (ft == "image/webp" || ft == "webp") {
            ext = ".webp";
        } else if (ft == "image/bmp" || ft == "bmp") {
            ext = ".bmp";
        } else if (ft == "image/avif" || ft == "avif") {
            ext = ".avif";
        } else if (ft == "image/jxl" || ft == "jxl") {
            ext = ".jxl";
        }
    }

    if (ext.empty()) {
        ext = ".jpg";
    }

    std::string prefix = "wallhaven";
    if (!item.source.empty() && item.source != "wallhaven") {
        prefix = item.source;
    }

    std::string filename = prefix + "_" + clean_id + "_" +
                           std::to_string(item.width) + "x" +
                           std::to_string(item.height) + ext;

    std::filesystem::path dir = destination_dir.empty()
        ? Config::instance().wallpaper_dir
        : destination_dir;

    return dir / filename;
}

std::filesystem::path WallpaperSetter::get_system_data_dir() const {
    if (!system_data_dir_override_.empty()) {
        return system_data_dir_override_;
    }
    const char* xdg_data = std::getenv("XDG_DATA_HOME");
    if (xdg_data && *xdg_data != '\0') {
        return std::filesystem::path(xdg_data);
    }
    return Config::get_home_directory() / ".local" / "share";
}

bool WallpaperSetter::register_in_system_wallpapers(
    const std::filesystem::path& image_path,
    const WallpaperItem& item) {

    std::error_code ec;
    if (!std::filesystem::exists(image_path, ec) || !std::filesystem::is_regular_file(image_path, ec)) {
        return false;
    }

#if defined(_WIN32) || defined(_WIN64) || defined(__APPLE__)
    return true;
#else
    std::filesystem::path abs_source = std::filesystem::absolute(image_path, ec);
    if (ec) {
        abs_source = image_path;
    }

    std::filesystem::path base_share = get_system_data_dir();
    if (base_share.empty()) {
        return false;
    }

    std::string clean_id = sanitize_wallpaper_id(item.id.empty() ? image_path.stem().string() : item.id);
    bool any_success = false;

    // 1. KDE Plasma: no crear paquetes KPlugin duplicados en ~/.local/share/wallpapers/
    try {
        std::string pkg_id = "wallhaven_" + clean_id;
        std::filesystem::path kde_pkg_dir = base_share / "wallpapers" / pkg_id;
        std::error_code rm_ec;
        if (std::filesystem::exists(kde_pkg_dir, rm_ec)) {
            std::filesystem::remove_all(kde_pkg_dir, rm_ec);
        }
        if (std::filesystem::exists(abs_source, rm_ec)) {
            any_success = true;
        }
    } catch (...) {}

    // 2. GNOME / Budgie / Cinnamon / MATE: enlace simbólico ligero en backgrounds/ + descriptores XML
    try {
        std::filesystem::path bg_dir = base_share / "backgrounds";
        std::filesystem::create_directories(bg_dir, ec);
        std::filesystem::path bg_target = bg_dir / image_path.filename();
        if (safe_link_or_copy(abs_source, bg_target)) {
            any_success = true;
        }

        std::filesystem::path gnome_props = base_share / "gnome-background-properties";
        std::filesystem::create_directories(gnome_props, ec);
        write_freedesktop_wp_xml(gnome_props / ("wallhaven-" + clean_id + ".xml"), "gnome-wp-list.dtd", clean_id, abs_source);

        // Si el usuario usa Cinnamon o MATE (o existen sus carpetas), registrar también en sus selectores nativos
        if (desktop_env_ == DesktopEnvironment::CINNAMON || std::filesystem::exists(base_share / "cinnamon-background-properties", ec)) {
            std::filesystem::path cinn_props = base_share / "cinnamon-background-properties";
            std::filesystem::create_directories(cinn_props, ec);
            write_freedesktop_wp_xml(cinn_props / ("wallhaven-" + clean_id + ".xml"), "gnome-wp-list.dtd", clean_id, abs_source);
        }
        if (desktop_env_ == DesktopEnvironment::MATE || std::filesystem::exists(base_share / "mate-background-properties", ec)) {
            std::filesystem::path mate_props = base_share / "mate-background-properties";
            std::filesystem::create_directories(mate_props, ec);
            write_freedesktop_wp_xml(mate_props / ("wallhaven-" + clean_id + ".xml"), "mate-wp-list.dtd", clean_id, abs_source);
        }
        any_success = true;
    } catch (...) {}

    // 3. XFCE: ~/.local/share/xfce4/backdrops/
    try {
        std::filesystem::path xfce_dir = base_share / "xfce4" / "backdrops";
        std::filesystem::create_directories(xfce_dir, ec);
        std::filesystem::path xfce_target = xfce_dir / image_path.filename();
        if (safe_link_or_copy(abs_source, xfce_target)) {
            any_success = true;
        }
    } catch (...) {}

    return any_success;
#endif
}

std::string WallpaperSetter::get_command_for(
    const std::filesystem::path& image_path,
    const std::string& target_monitor) const {
    return get_command_for(image_path, desktop_env_, target_monitor);
}

std::string WallpaperSetter::get_command_for(
    const std::filesystem::path& image_path,
    DesktopEnvironment de,
    const std::string& target_monitor) const {

    std::error_code ec;
    std::filesystem::path abs_path = std::filesystem::absolute(image_path, ec);
    if (ec) {
        abs_path = image_path;
    }

    const std::string& active_custom = !custom_command_.empty()
        ? custom_command_
        : Config::instance().custom_wallpaper_command;
    if (!active_custom.empty() && de == desktop_env_) {
        return expand_custom_command(active_custom, abs_path);
    }

    const std::string escaped_path = escape_shell_arg(abs_path.string());
    const std::string escaped_uri = escape_shell_arg(path_to_file_uri(abs_path));

    auto resolve_or = [](std::string_view tool_name) -> std::string {
        std::string found = find_executable(tool_name);
        return found.empty() ? std::string(tool_name) : escape_shell_arg(found);
    };

    switch (de) {
        case DesktopEnvironment::KDE_PLASMA: {
            // Si el usuario seleccionó un monitor específico, usar evaluación JS por índice de pantalla en PlasmaShell
            if (!target_monitor.empty()) {
                int screen_idx = 0;
                auto mons = detect_monitors();
                bool found_idx = false;
                for (const auto& m : mons) {
                    if (m.name == target_monitor) {
                        screen_idx = m.index;
                        found_idx = true;
                        break;
                    }
                }
                if (!found_idx && target_monitor.rfind("Screen-", 0) == 0) {
                    try { screen_idx = std::stoi(target_monitor.substr(7)); found_idx = true; } catch (...) {}
                }
                if (found_idx) {
                    return get_kde_dbus_command(abs_path, screen_idx);
                }
            }

            std::string plasma_tool = find_executable("plasma-apply-wallpaperimage");
            if (!plasma_tool.empty()) {
                return escape_shell_arg(plasma_tool) + " " + escaped_path;
            }
            return get_kde_dbus_command(abs_path);
        }

        case DesktopEnvironment::GNOME:
        case DesktopEnvironment::BUDGIE: {
            std::string gsettings = resolve_or("gsettings");
            return gsettings + " set org.gnome.desktop.background picture-uri " + escaped_uri +
                   " && " + gsettings + " set org.gnome.desktop.background picture-uri-dark " + escaped_uri +
                   " && " + gsettings + " set org.gnome.desktop.background picture-options 'zoom'";
        }

        case DesktopEnvironment::CINNAMON: {
            std::string gsettings = resolve_or("gsettings");
            return gsettings + " set org.cinnamon.desktop.background picture-uri " + escaped_uri +
                   " && " + gsettings + " set org.cinnamon.desktop.background picture-options 'zoom'";
        }

        case DesktopEnvironment::MATE: {
            std::string gsettings = find_executable("gsettings");
            if (!gsettings.empty()) {
                return escape_shell_arg(gsettings) + " set org.mate.background picture-filename " + escaped_path +
                       " && " + escape_shell_arg(gsettings) + " set org.mate.background picture-options 'zoom'";
            }
            std::string dconf = resolve_or("dconf");
            return dconf + " write /org/mate/desktop/background/picture-filename " + escape_shell_arg("'" + abs_path.string() + "'");
        }

        case DesktopEnvironment::XFCE: {
            std::string xfconf = resolve_or("xfconf-query");
            if (!target_monitor.empty()) {
                std::string safe_mon;
                for (char c : target_monitor) {
                    if (std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_') safe_mon += c;
                }
                return "props=$(" + xfconf + " -c xfce4-desktop -l 2>/dev/null | grep 'monitor" + safe_mon + "/' | grep -E '/(last-image|image-path)$' || true); "
                       "if [ -n \"$props\" ]; then "
                       "printf '%s\\n' \"$props\" | while IFS= read -r p; do [ -n \"$p\" ] && " + xfconf + " -c xfce4-desktop -p \"$p\" -s " + escaped_path + "; done; "
                       "else " + xfconf + " -c xfce4-desktop -p /backdrop/screen0/monitor" + safe_mon + "/workspace0/last-image -s " + escaped_path + "; fi";
            }
            return "props=$(" + xfconf + " -c xfce4-desktop -l 2>/dev/null | grep -E '/(last-image|image-path)$' || true); "
                   "if [ -n \"$props\" ]; then "
                   "printf '%s\\n' \"$props\" | while IFS= read -r p; do [ -n \"$p\" ] && " + xfconf + " -c xfce4-desktop -p \"$p\" -s " + escaped_path + "; done; "
                   "else " + xfconf + " -c xfce4-desktop -p /backdrop/screen0/monitor0/workspace0/last-image -s " + escaped_path + "; fi";
        }

        case DesktopEnvironment::LXQT: {
            std::string pcmanfm_qt = find_executable("pcmanfm-qt");
            if (!pcmanfm_qt.empty()) {
                return escape_shell_arg(pcmanfm_qt) + " --set-wallpaper " + escaped_path + " --wallpaper-mode=zoom";
            }
            return "pcmanfm-qt --set-wallpaper " + escaped_path + " --wallpaper-mode=zoom";
        }

        case DesktopEnvironment::LXDE: {
            std::string pcmanfm = find_executable("pcmanfm");
            if (!pcmanfm.empty()) {
                return escape_shell_arg(pcmanfm) + " --set-wallpaper " + escaped_path + " --wallpaper-mode=crop";
            }
            return "pcmanfm --set-wallpaper " + escaped_path + " --wallpaper-mode=crop";
        }

        case DesktopEnvironment::PANTHEON: {
            for (const char* tool : { "set-wallpaper", "io.elementary.contract.set-wallpaper" }) {
                if (std::string bin = find_executable(tool); !bin.empty()) {
                    return escape_shell_arg(bin) + " " + escaped_path;
                }
            }
            std::string gsettings = resolve_or("gsettings");
            return gsettings + " set org.gnome.desktop.background picture-uri " + escaped_uri +
                   " && " + gsettings + " set org.gnome.desktop.background picture-uri-dark " + escaped_uri;
        }

        case DesktopEnvironment::COSMIC: {
            // cosmic-bg recarga automáticamente ~/.config/cosmic/com.system76.CosmicBackground/v1/all
            const char* xdg_cfg = std::getenv("XDG_CONFIG_HOME");
            std::filesystem::path cfg_root = (xdg_cfg && *xdg_cfg != '\0')
                ? std::filesystem::path(xdg_cfg)
                : (Config::get_home_directory() / ".config");
            std::filesystem::path cosmic_all = cfg_root / "cosmic" / "com.system76.CosmicBackground" / "v1" / "all";
            return "mkdir -p " + escape_shell_arg(cosmic_all.parent_path().string()) +
                   " && printf '%s\\n' '(\n    output: \"all\",\n    source: Path(\"" +
                   escape_ron_str(abs_path.string()) +
                   "\"),\n    scaling_mode: Zoom,\n)' > " + escape_shell_arg(cosmic_all.string());
        }

        case DesktopEnvironment::DEEPIN: {
            std::string dbus_send = find_executable("dbus-send");
            if (!dbus_send.empty()) {
                return escape_shell_arg(dbus_send) +
                       " --session --print-reply --dest=org.deepin.dde.Appearance1 /org/deepin/dde/Appearance1 "
                       "org.deepin.dde.Appearance1.Set string:'background' string:" + escaped_uri +
                       " 2>/dev/null || " + escape_shell_arg(dbus_send) +
                       " --session --print-reply --dest=com.deepin.daemon.Appearance /com/deepin/daemon/Appearance "
                       "com.deepin.daemon.Appearance.Set string:'background' string:" + escaped_path;
            }
            std::string gsettings = resolve_or("gsettings");
            return gsettings + " set com.deepin.wrap.gnome.desktop.background picture-uri " + escaped_uri;
        }

        case DesktopEnvironment::ENLIGHTENMENT: {
            std::string eremote = resolve_or("enlightenment_remote");
            return eremote + " -desktop-bg-add 0 0 0 0 " + escaped_path;
        }

        case DesktopEnvironment::TRINITY: {
            std::string dcop = resolve_or("dcop");
            return dcop + " kdesktop KBackgroundIface setWallpaper " + escaped_path + " 6";
        }

        case DesktopEnvironment::HYPRLAND: {
            std::string mon_arg = !target_monitor.empty() ? (" -o " + escape_shell_arg(target_monitor)) : "";
            for (const char* www : { "awww", "swww" }) {
                if (std::string bin = find_executable(www); !bin.empty()) {
                    return build_swww_cmd(www, bin, mon_arg, escaped_path);
                }
            }
            if (std::string hyprctl = find_executable("hyprctl"); !hyprctl.empty()) {
                std::string hc = escape_shell_arg(hyprctl);
                std::string mon_prefix = target_monitor + ",";
                return hc + " hyprpaper reload " + escape_shell_arg(mon_prefix + abs_path.string()) +
                       " 2>/dev/null || (" + hc + " hyprpaper preload " + escaped_path +
                       " && " + hc + " hyprpaper wallpaper " + escape_shell_arg(mon_prefix + abs_path.string()) + ")";
            }
            if (std::string swaybg = find_executable("swaybg"); !swaybg.empty()) {
                std::string out_flag = !target_monitor.empty() ? (" -o " + escape_shell_arg(target_monitor)) : "";
                return build_detached_daemon_cmd("swaybg", escape_shell_arg(swaybg) + out_flag + " -i " + escaped_path + " -m fill", target_monitor);
            }
            return "swww img" + mon_arg + " " + escaped_path;
        }

        case DesktopEnvironment::SWAY: {
            std::string out_target = target_monitor.empty() ? std::string("'*'") : escape_shell_arg(target_monitor);
            std::string swaymsg = find_executable("swaymsg");
            std::string swaybg = find_executable("swaybg");
            if (!swaymsg.empty()) {
                std::string out_flag = !target_monitor.empty() ? (" -o " + escape_shell_arg(target_monitor)) : "";
                std::string bg_fallback = !swaybg.empty()
                    ? build_detached_daemon_cmd("swaybg", escape_shell_arg(swaybg) + out_flag + " -i " + escaped_path + " -m fill", target_monitor)
                    : build_detached_daemon_cmd("swaybg", "swaybg" + out_flag + " -i " + escaped_path + " -m fill", target_monitor);
                return escape_shell_arg(swaymsg) + " output " + out_target + " bg " + escaped_path + " fill 2>/dev/null || " + bg_fallback;
            }
            std::string mon_arg = !target_monitor.empty() ? (" -o " + escape_shell_arg(target_monitor)) : "";
            for (const char* www : { "awww", "swww" }) {
                if (std::string bin = find_executable(www); !bin.empty()) {
                    return build_swww_cmd(www, bin, mon_arg, escaped_path);
                }
            }
            std::string bg_bin = swaybg.empty() ? std::string("swaybg") : escape_shell_arg(swaybg);
            return build_detached_daemon_cmd("swaybg", bg_bin + mon_arg + " -i " + escaped_path + " -m fill", target_monitor);
        }

        case DesktopEnvironment::WAYLAND_COMPOSITOR: {
            std::string mon_arg = !target_monitor.empty() ? (" -o " + escape_shell_arg(target_monitor)) : "";
            for (const char* www : { "awww", "swww" }) {
                if (std::string bin = find_executable(www); !bin.empty()) {
                    return build_swww_cmd(www, bin, mon_arg, escaped_path);
                }
            }
            if (std::string wbg = find_executable("wbg"); !wbg.empty()) {
                return build_detached_daemon_cmd("wbg", escape_shell_arg(wbg) + " " + escaped_path);
            }
            if (std::string swaybg = find_executable("swaybg"); !swaybg.empty()) {
                return build_detached_daemon_cmd("swaybg", escape_shell_arg(swaybg) + mon_arg + " -i " + escaped_path + " -m fill", target_monitor);
            }
            return build_detached_daemon_cmd("swaybg", "swaybg" + mon_arg + " -i " + escaped_path + " -m fill", target_monitor);
        }

        case DesktopEnvironment::X11_GENERIC: {
            if (!target_monitor.empty()) {
                if (std::string xwall = find_executable("xwallpaper"); !xwall.empty()) {
                    return escape_shell_arg(xwall) + " --output " + escape_shell_arg(target_monitor) + " --zoom " + escaped_path;
                }
            }
            if (std::string feh = find_executable("feh"); !feh.empty()) {
                return escape_shell_arg(feh) + " --bg-fill " + escaped_path;
            }
            if (std::string nitrogen = find_executable("nitrogen"); !nitrogen.empty()) {
                return escape_shell_arg(nitrogen) + " --set-zoom-fill --save " + escaped_path;
            }
            if (std::string xwall = find_executable("xwallpaper"); !xwall.empty()) {
                return escape_shell_arg(xwall) + " --zoom " + escaped_path;
            }
            if (std::string hsetroot = find_executable("hsetroot"); !hsetroot.empty()) {
                return escape_shell_arg(hsetroot) + " -cover " + escaped_path;
            }
            if (std::string fbsetbg = find_executable("fbsetbg"); !fbsetbg.empty()) {
                return escape_shell_arg(fbsetbg) + " -f " + escaped_path;
            }
            return "feh --bg-fill " + escaped_path;
        }

        case DesktopEnvironment::MACOS: {
            std::string script = "tell application \"System Events\" to tell every desktop to set picture to POSIX file \"" +
                                 escape_applescript_str(abs_path.string()) + "\"";
            return "osascript -e " + escape_shell_arg(script);
        }

        case DesktopEnvironment::WINDOWS: {
            std::string win_escaped;
            for (char c : abs_path.string()) {
                if (c == '\'') win_escaped += "''";
                else win_escaped += c;
            }
            return "powershell -NoProfile -NonInteractive -Command \""
                   "Add-Type -TypeDefinition 'using System.Runtime.InteropServices; "
                   "public class W { [DllImport(\\\"user32.dll\\\", CharSet=CharSet.Unicode)] "
                   "public static extern int SystemParametersInfo(int u, int p, string l, int f); }'; "
                   "[W]::SystemParametersInfo(20, 0, '" + win_escaped + "', 3)\"";
        }

        case DesktopEnvironment::UNKNOWN:
        default: {
            if (!find_executable("plasma-apply-wallpaperimage").empty()) {
                return get_command_for(abs_path, DesktopEnvironment::KDE_PLASMA);
            }
            if (!find_executable("awww").empty() || !find_executable("swww").empty() ||
                !find_executable("swaybg").empty() || !find_executable("wbg").empty()) {
                if (std::getenv("WAYLAND_DISPLAY") != nullptr) {
                    return get_command_for(abs_path, DesktopEnvironment::WAYLAND_COMPOSITOR);
                }
            }
            if (!find_executable("feh").empty() || !find_executable("nitrogen").empty() ||
                !find_executable("xwallpaper").empty() || !find_executable("hsetroot").empty()) {
                return get_command_for(abs_path, DesktopEnvironment::X11_GENERIC);
            }
            if (!find_executable("pcmanfm-qt").empty()) {
                return get_command_for(abs_path, DesktopEnvironment::LXQT);
            }
            if (!find_executable("pcmanfm").empty()) {
                return get_command_for(abs_path, DesktopEnvironment::LXDE);
            }
            if (!find_executable("xfconf-query").empty()) {
                return get_command_for(abs_path, DesktopEnvironment::XFCE);
            }
            if (!find_executable("gsettings").empty()) {
                return get_command_for(abs_path, DesktopEnvironment::GNOME);
            }
            return "feh --bg-fill " + escaped_path;
        }
    }
}

int WallpaperSetter::execute_command(const std::string& cmd, std::string& output) const {
    if (command_runner_) {
        return command_runner_(cmd, output);
    }

#if !defined(_WIN32) && !defined(_WIN64)
    std::string full_cmd = cmd + " 2>&1";
    FILE* pipe = ::popen(full_cmd.c_str(), "r");
    if (!pipe) {
        output = "popen() failed to run command: " + cmd;
        return -1;
    }

    char buffer[512];
    while (::fgets(buffer, sizeof(buffer), pipe) != nullptr) {
        output += buffer;
    }

    int status = ::pclose(pipe);
    if (WIFEXITED(status)) {
        return WEXITSTATUS(status);
    }
    return status;
#else
    return ::system(cmd.c_str());
#endif
}

std::vector<MonitorInfo> WallpaperSetter::detect_monitors() const {
    std::vector<MonitorInfo> monitors;

#if !defined(_WIN32) && !defined(_WIN64) && !defined(__APPLE__)
    // 1. KDE Plasma (Wayland / X11) mediante kscreen-doctor -j (reporta conectores reales DP-1/HDMI-A-1, pos y sizeMM)
    if (desktop_env_ == DesktopEnvironment::KDE_PLASMA) {
        std::string ks_bin = find_executable("kscreen-doctor");
        if (ks_bin.empty() && command_runner_) {
            ks_bin = "kscreen-doctor";
        }
        if (!ks_bin.empty()) {
            std::string out;
            if (execute_command(escape_shell_arg(ks_bin) + " -j 2>/dev/null", out) == 0 && !out.empty()) {
                try {
                    auto pos_json = out.find('{');
                    if (pos_json != std::string::npos) {
                        auto j = nlohmann::json::parse(out.substr(pos_json));
                        if (j.contains("outputs") && j["outputs"].is_array()) {
                            std::string active_out = detect_active_monitor_name();
                            int idx = 0;
                            for (const auto& o : j["outputs"]) {
                                if (!o.value("connected", false) || !o.value("enabled", false)) continue;
                                MonitorInfo mi;
                                mi.name = o.value("name", "");
                                if (mi.name.empty()) continue;

                                if (o.contains("pos") && o["pos"].is_object()) {
                                    mi.x = o["pos"].value("x", 0);
                                    mi.y = o["pos"].value("y", 0);
                                }
                                if (o.contains("size") && o["size"].is_object()) {
                                    mi.width = o["size"].value("width", 0);
                                    mi.height = o["size"].value("height", 0);
                                }
                                // Preferir la resolución física real del modo activo (independiente del escalado fraccional)
                                std::string cur_mode_id = o.value("currentModeId", "");
                                if (!cur_mode_id.empty() && o.contains("modes") && o["modes"].is_array()) {
                                    for (const auto& md : o["modes"]) {
                                        if (md.value("id", "") == cur_mode_id && md.contains("size") && md["size"].is_object()) {
                                            int mw = md["size"].value("width", 0);
                                            int mh = md["size"].value("height", 0);
                                            if (mw > 0 && mh > 0) {
                                                mi.width = mw;
                                                mi.height = mh;
                                            }
                                            break;
                                        }
                                    }
                                }
                                if (o.contains("sizeMM") && o["sizeMM"].is_object()) {
                                    mi.mm_width = o["sizeMM"].value("width", 0);
                                    mi.mm_height = o["sizeMM"].value("height", 0);
                                }
                                mi.index = idx;
                                mi.primary = (o.value("priority", 0) == 1) || o.value("primary", false);
                                mi.focused = (!active_out.empty() && mi.name == active_out);
                                mi.label = mi.name + (mi.width > 0 ? (" · " + std::to_string(mi.width) + "x" + std::to_string(mi.height)) : "");
                                monitors.push_back(std::move(mi));
                                ++idx;
                            }
                            if (!monitors.empty()) return monitors;
                        }
                    }
                } catch (...) {}
            }
        }
    }

    // 2. Hyprland JSON IPC
    if (desktop_env_ == DesktopEnvironment::HYPRLAND && !find_executable("hyprctl").empty()) {
        std::string out;
        if (execute_command("hyprctl monitors -j 2>/dev/null", out) == 0 && !out.empty()) {
            try {
                auto j = nlohmann::json::parse(out);
                if (j.is_array()) {
                    int idx = 0;
                    for (const auto& m : j) {
                        MonitorInfo mi;
                        mi.name = m.value("name", "");
                        mi.model = m.value("model", "");
                        mi.width = m.value("width", 0);
                        mi.height = m.value("height", 0);
                        mi.x = m.value("x", 0);
                        mi.y = m.value("y", 0);
                        mi.index = m.value("id", idx);
                        mi.focused = m.value("focused", false);
                        mi.primary = (idx == 0);
                        if (!mi.name.empty()) {
                            mi.label = mi.name + (mi.width > 0 ? (" · " + std::to_string(mi.width) + "x" + std::to_string(mi.height)) : "");
                            monitors.push_back(std::move(mi));
                            ++idx;
                        }
                    }
                    if (!monitors.empty()) return monitors;
                }
            } catch (...) {}
        }
    }

    // 3. Sway JSON IPC
    if (desktop_env_ == DesktopEnvironment::SWAY && !find_executable("swaymsg").empty()) {
        std::string out;
        if (execute_command("swaymsg -t get_outputs -r 2>/dev/null", out) == 0 && !out.empty()) {
            try {
                auto j = nlohmann::json::parse(out);
                if (j.is_array()) {
                    int idx = 0;
                    for (const auto& m : j) {
                        if (!m.value("active", true)) continue;
                        MonitorInfo mi;
                        mi.name = m.value("name", "");
                        mi.model = m.value("model", "");
                        mi.focused = m.value("focused", false);
                        if (m.contains("rect") && m["rect"].is_object()) {
                            mi.x = m["rect"].value("x", 0);
                            mi.y = m["rect"].value("y", 0);
                            mi.width = m["rect"].value("width", 0);
                            mi.height = m["rect"].value("height", 0);
                        }
                        if (m.contains("current_mode") && m["current_mode"].is_object()) {
                            mi.width = m["current_mode"].value("width", mi.width);
                            mi.height = m["current_mode"].value("height", mi.height);
                        }
                        mi.index = idx;
                        mi.primary = (idx == 0);
                        if (!mi.name.empty()) {
                            mi.label = mi.name + (mi.width > 0 ? (" · " + std::to_string(mi.width) + "x" + std::to_string(mi.height)) : "");
                            monitors.push_back(std::move(mi));
                            ++idx;
                        }
                    }
                    if (!monitors.empty()) return monitors;
                }
            } catch (...) {}
        }
    }

    // 3b. Niri JSON IPC (Wayland)
    if (std::getenv("NIRI_SOCKET") != nullptr && !find_executable("niri").empty()) {
        std::string out;
        if (execute_command("niri msg -j outputs 2>/dev/null", out) == 0 && !out.empty()) {
            try {
                auto j = nlohmann::json::parse(out);
                if (j.is_object()) {
                    std::string active_out = detect_active_monitor_name();
                    int idx = 0;
                    for (auto& [key, o] : j.items()) {
                        if (!o.is_object()) continue;
                        MonitorInfo mi;
                        mi.name = o.value("name", key);
                        if (mi.name.empty()) continue;
                        mi.model = o.value("model", "");
                        if (o.contains("logical") && o["logical"].is_object()) {
                            mi.x = o["logical"].value("x", 0);
                            mi.y = o["logical"].value("y", 0);
                            mi.width = o["logical"].value("width", 0);
                            mi.height = o["logical"].value("height", 0);
                        }
                        if (o.contains("current_mode") && o["current_mode"].is_number_unsigned() &&
                            o.contains("modes") && o["modes"].is_array()) {
                            size_t cm = o["current_mode"].get<size_t>();
                            if (cm < o["modes"].size() && o["modes"][cm].is_object()) {
                                int mw = o["modes"][cm].value("width", 0);
                                int mh = o["modes"][cm].value("height", 0);
                                if (mw > 0 && mh > 0) { mi.width = mw; mi.height = mh; }
                            }
                        }
                        if (o.contains("physical_size") && o["physical_size"].is_array() && o["physical_size"].size() >= 2) {
                            mi.mm_width = o["physical_size"][0].get<int>();
                            mi.mm_height = o["physical_size"][1].get<int>();
                        }
                        mi.index = idx;
                        mi.primary = (idx == 0);
                        mi.focused = (!active_out.empty() && mi.name == active_out);
                        mi.label = mi.name + (mi.width > 0 ? (" · " + std::to_string(mi.width) + "x" + std::to_string(mi.height)) : "");
                        monitors.push_back(std::move(mi));
                        ++idx;
                    }
                    if (!monitors.empty()) return monitors;
                }
            } catch (...) {}
        }
    }

    // 3c. wlroots genérico (River, Labwc, Wayfire, Cage, Hikari) mediante wlr-randr --json
    if (std::getenv("WAYLAND_DISPLAY") != nullptr && !find_executable("wlr-randr").empty()) {
        std::string out;
        if (execute_command("wlr-randr --json 2>/dev/null", out) == 0 && !out.empty()) {
            try {
                auto j = nlohmann::json::parse(out);
                if (j.is_array()) {
                    int idx = 0;
                    for (const auto& o : j) {
                        if (!o.is_object() || !o.value("enabled", true)) continue;
                        MonitorInfo mi;
                        mi.name = o.value("name", "");
                        if (mi.name.empty()) continue;
                        mi.model = o.value("model", "");
                        if (o.contains("position") && o["position"].is_object()) {
                            mi.x = o["position"].value("x", 0);
                            mi.y = o["position"].value("y", 0);
                        }
                        if (o.contains("modes") && o["modes"].is_array()) {
                            for (const auto& md : o["modes"]) {
                                if (md.is_object() && md.value("current", false)) {
                                    mi.width = md.value("width", 0);
                                    mi.height = md.value("height", 0);
                                    break;
                                }
                            }
                        }
                        if (o.contains("physical_size") && o["physical_size"].is_object()) {
                            mi.mm_width = o["physical_size"].value("width", 0);
                            mi.mm_height = o["physical_size"].value("height", 0);
                        }
                        mi.index = idx;
                        mi.primary = (idx == 0);
                        mi.label = mi.name + (mi.width > 0 ? (" · " + std::to_string(mi.width) + "x" + std::to_string(mi.height)) : "");
                        monitors.push_back(std::move(mi));
                        ++idx;
                    }
                    if (!monitors.empty()) return monitors;
                }
            } catch (...) {}
        }
    }

    // 4. xrandr --listmonitors (X11 y XWayland en GNOME/XFCE/Cinnamon/MATE/i3/bspwm)
    if (!find_executable("xrandr").empty() && std::getenv("DISPLAY") != nullptr) {
        std::string out;
        if (execute_command("xrandr --listmonitors 2>/dev/null", out) == 0 && !out.empty()) {
            std::istringstream iss(out);
            std::string line;
            while (std::getline(iss, line)) {
                auto colon = line.find(':');
                if (colon == std::string::npos || line.rfind("Monitors:", 0) == 0) continue;
                int idx = 0;
                try { idx = std::stoi(line.substr(0, colon)); } catch (...) { continue; }
                std::istringstream ls(line.substr(colon + 1));
                std::string flags_tok, geom_tok, name_tok;
                if (!(ls >> flags_tok >> geom_tok)) continue;
                if (!(ls >> name_tok)) {
                    name_tok = flags_tok;
                    while (!name_tok.empty() && (name_tok[0] == '+' || name_tok[0] == '*')) name_tok.erase(name_tok.begin());
                }
                int w = 0, h = 0, mm_w = 0, mm_h = 0, mx = 0, my = 0;
                auto slash1 = geom_tok.find('/');
                auto xpos = geom_tok.find('x');
                if (slash1 != std::string::npos && xpos != std::string::npos && slash1 < xpos) {
                    auto slash2 = geom_tok.find('/', xpos);
                    try {
                        w = std::stoi(geom_tok.substr(0, slash1));
                        mm_w = std::stoi(geom_tok.substr(slash1 + 1, xpos - slash1 - 1));
                        h = std::stoi(geom_tok.substr(xpos + 1, slash2 != std::string::npos ? (slash2 - xpos - 1) : std::string::npos));
                        if (slash2 != std::string::npos) {
                            auto sign1 = geom_tok.find_first_of("+-", slash2 + 1);
                            if (sign1 != std::string::npos) {
                                mm_h = std::stoi(geom_tok.substr(slash2 + 1, sign1 - slash2 - 1));
                                auto sign2 = geom_tok.find_first_of("+-", sign1 + 1);
                                if (sign2 != std::string::npos) {
                                    mx = std::stoi(geom_tok.substr(sign1, sign2 - sign1));
                                    my = std::stoi(geom_tok.substr(sign2));
                                }
                            } else {
                                mm_h = std::stoi(geom_tok.substr(slash2 + 1));
                            }
                        }
                    } catch (...) {}
                }
                if (!name_tok.empty()) {
                    MonitorInfo mi;
                    mi.name = name_tok;
                    mi.width = w;
                    mi.height = h;
                    mi.mm_width = mm_w;
                    mi.mm_height = mm_h;
                    mi.x = mx;
                    mi.y = my;
                    mi.index = idx;
                    mi.primary = (flags_tok.find('*') != std::string::npos);
                    mi.label = mi.name + (w > 0 ? (" · " + std::to_string(w) + "x" + std::to_string(h)) : "");
                    monitors.push_back(std::move(mi));
                }
            }
            if (!monitors.empty()) return monitors;
        }
    }
#endif

    // 5. Fallback universal mediante GLFW cuando hay ventana gráfica activa (Wayland genérico, macOS, Windows, FreeBSD)
    if (glfwGetCurrentContext() != nullptr) {
        int count = 0;
        GLFWmonitor** glfw_mons = glfwGetMonitors(&count);
        if (glfw_mons && count > 0) {
            GLFWmonitor* prim = glfwGetPrimaryMonitor();
            for (int i = 0; i < count; ++i) {
                const char* raw_name = glfwGetMonitorName(glfw_mons[i]);
                const GLFWvidmode* mode = glfwGetVideoMode(glfw_mons[i]);
                int gx = 0, gy = 0, gmm_w = 0, gmm_h = 0;
                glfwGetMonitorPos(glfw_mons[i], &gx, &gy);
                glfwGetMonitorPhysicalSize(glfw_mons[i], &gmm_w, &gmm_h);
                MonitorInfo mi;
                mi.index = i;
                mi.name = (raw_name && *raw_name) ? std::string(raw_name) : ("Screen-" + std::to_string(i));
                mi.width = mode ? mode->width : 0;
                mi.height = mode ? mode->height : 0;
                mi.x = gx;
                mi.y = gy;
                mi.mm_width = gmm_w;
                mi.mm_height = gmm_h;
                mi.primary = (glfw_mons[i] == prim);
                mi.label = mi.name + (mi.width > 0 ? (" · " + std::to_string(mi.width) + "x" + std::to_string(mi.height)) : "");
                monitors.push_back(std::move(mi));
            }
        }
    }

    return monitors;
}

std::string WallpaperSetter::detect_active_monitor_name() const {
#if !defined(_WIN32) && !defined(_WIN64) && !defined(__APPLE__)
    auto clean_reply = [](std::string s) {
        while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.pop_back();
        while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.erase(s.begin());
        if (s.size() >= 2 && s.front() == '(' && s.back() == ')') {
            s = s.substr(1, s.size() - 2);
            while (!s.empty() && (s.back() == ',' || std::isspace(static_cast<unsigned char>(s.back())))) s.pop_back();
            while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.erase(s.begin());
        }
        if (s.size() >= 2 && ((s.front() == '\'' && s.back() == '\'') || (s.front() == '"' && s.back() == '"'))) {
            s = s.substr(1, s.size() - 2);
        }
        return s;
    };

    // 1. KDE Plasma (KWin DBus activeOutputName: devuelve el monitor exacto de la ventana/cursor activo)
    if (desktop_env_ == DesktopEnvironment::KDE_PLASMA) {
        for (const char* tool : { "qdbus6", "qdbus", "qdbus-qt6", "qdbus-qt5" }) {
            std::string bin = find_executable(tool);
            if (!bin.empty()) {
                std::string out;
                std::string cmd = escape_shell_arg(bin) + " org.kde.KWin /KWin org.kde.KWin.activeOutputName 2>/dev/null";
                if (execute_command(cmd, out) == 0) {
                    std::string clean = clean_reply(out);
                    if (!clean.empty()) return clean;
                }
            }
        }
        std::string gdbus = find_executable("gdbus");
        if (gdbus.empty() && command_runner_) {
            gdbus = "gdbus";
        }
        if (!gdbus.empty()) {
            std::string out;
            std::string cmd = escape_shell_arg(gdbus) +
                              " call --session --dest org.kde.KWin --object-path /KWin "
                              "--method org.kde.KWin.activeOutputName 2>/dev/null";
            if (execute_command(cmd, out) == 0) {
                std::string clean = clean_reply(out);
                if (!clean.empty()) return clean;
            }
        }
    }

    // 2. Hyprland (monitor con foco actual)
    if (desktop_env_ == DesktopEnvironment::HYPRLAND && !find_executable("hyprctl").empty()) {
        std::string out;
        if (execute_command("hyprctl monitors -j 2>/dev/null", out) == 0 && !out.empty()) {
            try {
                auto j = nlohmann::json::parse(out);
                if (j.is_array()) {
                    for (const auto& m : j) {
                        if (m.value("focused", false)) return m.value("name", "");
                    }
                }
            } catch (...) {}
        }
    }

    // 3. Sway (salida con foco actual)
    if (desktop_env_ == DesktopEnvironment::SWAY && !find_executable("swaymsg").empty()) {
        std::string out;
        if (execute_command("swaymsg -t get_outputs -r 2>/dev/null", out) == 0 && !out.empty()) {
            try {
                auto j = nlohmann::json::parse(out);
                if (j.is_array()) {
                    for (const auto& m : j) {
                        if (m.value("focused", false)) return m.value("name", "");
                    }
                }
            } catch (...) {}
        }
    }

    // 4. Niri / compositores Wayland con IPC
    if (!find_executable("niri").empty() && std::getenv("NIRI_SOCKET") != nullptr) {
        std::string out;
        if (execute_command("niri msg -j focused-output 2>/dev/null", out) == 0 && !out.empty()) {
            try {
                auto j = nlohmann::json::parse(out);
                if (j.is_object() && j.contains("name")) return j.value("name", "");
            } catch (...) {}
        }
    }
#endif
    return {};
}

bool WallpaperSetter::apply_accent_color(const WallpaperItem& item, const std::filesystem::path& image_path) {
    if (dry_run_) return true;

    std::vector<std::string> pal = item.colors;
    // Si es un archivo local sin paleta de Wallhaven, muestrear píxeles representativos con stb_image
    if (pal.empty() && !image_path.empty()) {
        int w = 0, h = 0, comp = 0;
        unsigned char* px = stbi_load(image_path.string().c_str(), &w, &h, &comp, 3);
        if (px && w > 0 && h > 0) {
            long long sr = 0, sg = 0, sb = 0, samples = 0;
            int step_x = std::max(1, w / 16);
            int step_y = std::max(1, h / 16);
            for (int y = h / 6; y < (h * 5) / 6; y += step_y) {
                for (int x = w / 6; x < (w * 5) / 6; x += step_x) {
                    const unsigned char* p = px + (static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)) * 3;
                    sr += p[0]; sg += p[1]; sb += p[2];
                    ++samples;
                }
            }
            stbi_image_free(px);
            if (samples > 0) {
                char hex_buf[16];
                std::snprintf(hex_buf, sizeof(hex_buf), "#%02x%02x%02x",
                              static_cast<int>(sr / samples),
                              static_cast<int>(sg / samples),
                              static_cast<int>(sb / samples));
                pal.emplace_back(hex_buf);
            }
        } else if (px) {
            stbi_image_free(px);
        }
    }

    auto accent = color::pick_best_accent_rgb(pal);
    int r = accent ? std::clamp(static_cast<int>(accent->r + 0.5f), 0, 255) : 124;
    int g = accent ? std::clamp(static_cast<int>(accent->g + 0.5f), 0, 255) : 131;
    int b = accent ? std::clamp(static_cast<int>(accent->b + 0.5f), 0, 255) : 255;

    char hex_str[16];
    std::snprintf(hex_str, sizeof(hex_str), "#%02x%02x%02x", r, g, b);
    std::string rgb_csv = std::to_string(r) + "," + std::to_string(g) + "," + std::to_string(b);

    bool any_ok = false;

    // 1. KDE Plasma 6 / 5 nativo
    if (desktop_env_ == DesktopEnvironment::KDE_PLASMA) {
        if (std::string pac = find_executable("plasma-apply-colorscheme"); !pac.empty()) {
            std::string cmd = escape_shell_arg(pac) + " --accent-color " + escape_shell_arg(hex_str);
            std::string out;
            if (execute_command(cmd, out) == 0) {
                any_ok = true;
            }
        }
        if (!any_ok) {
            for (const char* kw : { "kwriteconfig6", "kwriteconfig5" }) {
                if (std::string bin = find_executable(kw); !bin.empty()) {
                    std::string cmd = escape_shell_arg(bin) + " --file kdeglobals --group General --key AccentColor " + escape_shell_arg(rgb_csv);
                    std::string out;
                    if (execute_command(cmd, out) == 0) {
                        any_ok = true;
                        break;
                    }
                }
            }
        }
    }

    // 2. Hook personalizado (matugen, pywal, wallust, etc.) si el usuario lo configuró
    const std::string& hook = Config::instance().post_apply_command;
    if (!hook.empty() && !image_path.empty()) {
        std::string cmd = expand_custom_command(hook, image_path);
        // También soportar marcador %c para el código HEX del color extraído
        size_t cpos = 0;
        std::string hex_esc = escape_shell_arg(hex_str);
        while ((cpos = cmd.find("%c", cpos)) != std::string::npos) {
            cmd.replace(cpos, 2, hex_esc);
            cpos += hex_esc.size();
        }
        std::string out;
        if (execute_command(cmd, out) == 0) {
            any_ok = true;
        }
    }

    return any_ok;
}

WallpaperSetResult WallpaperSetter::set_wallpaper(
    const std::filesystem::path& image_path,
    const std::string& target_monitor) {
    WallpaperSetResult result;
    result.saved_path = image_path;

    std::error_code ec;
    if (!std::filesystem::exists(image_path, ec)) {
        result.success = false;
        result.message = "File does not exist: " + image_path.string();
        return result;
    }

    if (!std::filesystem::is_regular_file(image_path, ec)) {
        result.success = false;
        result.message = "Path is not a regular file: " + image_path.string();
        return result;
    }

    std::filesystem::path abs_path = std::filesystem::absolute(image_path, ec);
    if (ec) {
        abs_path = image_path;
    }
    result.saved_path = abs_path;

    const std::string effective_mon = !target_monitor.empty() ? target_monitor : Config::instance().target_monitor;
    std::string cmd = get_command_for(abs_path, desktop_env_, effective_mon);
    result.command_used = cmd;

    if (cmd.empty()) {
        result.success = false;
        result.message = "No wallpaper command available for " + to_string(desktop_env_);
        return result;
    }

    if (dry_run_) {
        result.success = true;
        result.message = "Dry-run: wallpaper command generated successfully";
        return result;
    }

#if defined(_WIN32) || defined(_WIN64)
    const std::string& active_custom = !custom_command_.empty()
        ? custom_command_
        : Config::instance().custom_wallpaper_command;
    if (!command_runner_ && active_custom.empty() && desktop_env_ == DesktopEnvironment::WINDOWS) {
        std::wstring wpath = abs_path.wstring();
        BOOL ok = ::SystemParametersInfoW(
            SPI_SETDESKWALLPAPER,
            0,
            const_cast<wchar_t*>(wpath.c_str()),
            SPIF_UPDATEINIFILE | SPIF_SENDWININICHANGE
        );
        result.success = (ok != FALSE);
        result.command_used = "Win32::SystemParametersInfoW(SPI_SETDESKWALLPAPER)";
        result.message = result.success
            ? "Wallpaper applied successfully via Win32 API"
            : "SystemParametersInfoW failed (error " + std::to_string(::GetLastError()) + ")";
        return result;
    }
#endif

    if (!command_runner_ && custom_command_.empty() && Config::instance().custom_wallpaper_command.empty() &&
        desktop_env_ == DesktopEnvironment::COSMIC && effective_mon.empty()) {
        if (write_cosmic_wallpaper_config(abs_path)) {
            result.success = true;
            result.message = "Wallpaper applied successfully to COSMIC Desktop";
            return result;
        }
    }

    std::string output;
    int exit_code = execute_command(cmd, output);

    if (exit_code != 0 && desktop_env_ == DesktopEnvironment::KDE_PLASMA) {
        if (cmd.find("plasma-apply-wallpaperimage") != std::string::npos) {
            std::string fallback_cmd = get_kde_dbus_command(abs_path);
            if (!fallback_cmd.empty() && fallback_cmd != cmd) {
                std::string fallback_output;
                int fb_code = execute_command(fallback_cmd, fallback_output);
                if (fb_code == 0) {
                    result.success = true;
                    result.command_used = fallback_cmd;
                    result.message = "Wallpaper applied using KDE DBus fallback: " + fallback_cmd;
                    return result;
                }
            }
        }
    }

    result.success = (exit_code == 0);
    if (result.success) {
        result.message = "Wallpaper applied successfully";
    } else {
        while (!output.empty() && (output.back() == '\n' || output.back() == '\r')) {
            output.pop_back();
        }
        result.message = "Failed to apply wallpaper (exit code " + std::to_string(exit_code) + ")";
        if (!output.empty()) {
            result.message += ": " + output;
        }
    }

    return result;
}

bool WallpaperSetter::save_to_directory(
    const WallpaperItem& item,
    const std::filesystem::path& destination_dir,
    std::filesystem::path& out_saved_path,
    std::function<void(size_t, size_t)> progress_cb) {

    std::filesystem::path target_dir = destination_dir.empty()
        ? Config::instance().wallpaper_dir
        : destination_dir;

    std::error_code ec;
    std::filesystem::create_directories(target_dir, ec);
    if (ec) {
        out_saved_path = target_dir;
        return false;
    }

    std::filesystem::path target_file = build_filename(item, target_dir);
    out_saved_path = target_file;

    // 1. Si ya existe descargado en destino, reutilizar instantáneamente
    if (std::filesystem::exists(target_file, ec)) {
        auto sz = std::filesystem::file_size(target_file, ec);
        if (!ec && sz > 0) {
            if (progress_cb) progress_cb(static_cast<size_t>(sz), static_cast<size_t>(sz));
            register_in_system_wallpapers(target_file, item);
            return true;
        }
    }

    // 2. Si la vista previa HD ya descargó el archivo original en la caché de disco, copiarlo en 0ms sin red
    if (!item.id.empty()) {
        std::filesystem::path cached_preview = get_preview_cache_path(item.id);
        if (std::filesystem::exists(cached_preview, ec)) {
            auto sz = std::filesystem::file_size(cached_preview, ec);
            if (!ec && sz > 0) {
                std::filesystem::copy_file(
                    cached_preview,
                    target_file,
                    std::filesystem::copy_options::overwrite_existing,
                    ec
                );
                if (!ec) {
                    if (progress_cb) progress_cb(static_cast<size_t>(sz), static_cast<size_t>(sz));
                    register_in_system_wallpapers(target_file, item);
                    return true;
                }
            }
        }
    }

    // 3. Descargar desde la red
    if (item.full_url.empty()) {
        return false;
    }

    bool dl_ok = http_client_.download_file(item.full_url, target_file, progress_cb);
    if (dl_ok) {
        register_in_system_wallpapers(target_file, item);
    }
    return dl_ok;
}

WallpaperSetResult WallpaperSetter::download_and_set(
    const WallpaperItem& item,
    const std::filesystem::path& destination_dir,
    std::function<void(size_t, size_t)> progress_cb,
    const std::string& target_monitor) {

    // Si es un fondo local ya existente en disco (pestaña Descargados), aplicarlo directamente
    std::error_code ec;
    if (!item.local_path.empty() && std::filesystem::exists(item.local_path, ec)) {
        WallpaperSetResult set_res = set_wallpaper(item.local_path, target_monitor);
        if (set_res.success && Config::instance().sync_desktop_accent) {
            (void)apply_accent_color(item, item.local_path);
        }
        return set_res;
    }

    std::filesystem::path target_dir = destination_dir.empty()
        ? Config::instance().wallpaper_dir
        : destination_dir;

    std::filesystem::create_directories(target_dir, ec);
    if (ec) {
        WallpaperSetResult res;
        res.success = false;
        res.message = "Failed to create destination directory " + target_dir.string() + ": " + ec.message();
        res.saved_path = target_dir;
        return res;
    }

    std::filesystem::path target_file = build_filename(item, target_dir);
    bool was_already_in_dest = std::filesystem::exists(target_file, ec) && !ec &&
                               (std::filesystem::file_size(target_file, ec) > 0) && !ec;

    std::filesystem::path saved_path;
    if (!save_to_directory(item, target_dir, saved_path, progress_cb)) {
        WallpaperSetResult res;
        res.success = false;
        res.message = item.full_url.empty()
            ? "Wallpaper item has no full_url to download"
            : ("Failed to download wallpaper from " + item.full_url);
        res.saved_path = saved_path;
        return res;
    }

    WallpaperSetResult set_res = set_wallpaper(saved_path, target_monitor);
    set_res.saved_path = saved_path;
    if (was_already_in_dest && set_res.success) {
        set_res.message = "Wallpaper cached; applied successfully: " + saved_path.string();
    }
    if (set_res.success && Config::instance().sync_desktop_accent) {
        (void)apply_accent_color(item, saved_path);
    }

    return set_res;
}

} // namespace wallpaper
