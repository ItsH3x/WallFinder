#include "app/platform.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <system_error>

#if defined(_WIN32) || defined(_WIN64)
    #ifndef WIN32_LEAN_AND_MEAN
        #define WIN32_LEAN_AND_MEAN
    #endif
    #ifndef NOMINMAX
        #define NOMINMAX
    #endif
    #include <windows.h>
    #include <shellapi.h>
#elif defined(__APPLE__)
    #include <mach-o/dyld.h>
    #include <sys/wait.h>
    #include <unistd.h>
#elif defined(__FreeBSD__) || defined(__DragonFly__)
    #include <sys/types.h>
    #include <sys/sysctl.h>
    #include <sys/wait.h>
    #include <unistd.h>
#else
    #include <sys/wait.h>
    #include <unistd.h>
#endif

namespace wallpaper::platform {

namespace {

namespace fs = std::filesystem;

std::string get_env_str(const char* name) {
    const char* val = std::getenv(name);
    return (val && *val != '\0') ? std::string(val) : std::string{};
}

void append_unique_existing_dir(std::vector<fs::path>& list, const fs::path& p) {
    if (p.empty()) return;
    std::error_code ec;
    if (!fs::exists(p, ec) || !fs::is_directory(p, ec)) return;
    if (std::find(list.begin(), list.end(), p) == list.end()) {
        list.push_back(p);
    }
}

void split_colon_paths(std::string_view raw, std::vector<fs::path>& out) {
    size_t start = 0;
    while (start < raw.size()) {
        size_t sep = raw.find(':', start);
        std::string_view tok = (sep == std::string_view::npos)
            ? raw.substr(start)
            : raw.substr(start, sep - start);
        if (!tok.empty()) {
            out.emplace_back(tok);
        }
        if (sep == std::string_view::npos) break;
        start = sep + 1;
    }
}

bool is_http_url(std::string_view s) {
    return s.rfind("http://", 0) == 0 || s.rfind("https://", 0) == 0;
}

} // namespace

fs::path get_executable_path() {
    std::error_code ec;

#if defined(_WIN32) || defined(_WIN64)
    std::wstring buf(MAX_PATH, L'\0');
    while (true) {
        DWORD len = ::GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
        if (len == 0) return {};
        if (len < buf.size() - 1) {
            buf.resize(len);
            return fs::path(buf);
        }
        if (buf.size() >= 32768) return {};
        buf.resize(buf.size() * 2, L'\0');
    }
#elif defined(__APPLE__)
    uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size);
    if (size > 0) {
        std::string buf(size, '\0');
        if (_NSGetExecutablePath(buf.data(), &size) == 0) {
            fs::path p(buf.c_str());
            fs::path canon = fs::weakly_canonical(p, ec);
            return ec ? p : canon;
        }
    }
    return {};
#elif defined(__FreeBSD__) || defined(__DragonFly__)
    int mib[4] = { CTL_KERN, KERN_PROC, KERN_PROC_PATHNAME, -1 };
    size_t cb = 0;
    if (::sysctl(mib, 4, nullptr, &cb, nullptr, 0) == 0 && cb > 0) {
        std::string buf(cb, '\0');
        if (::sysctl(mib, 4, buf.data(), &cb, nullptr, 0) == 0) {
            return fs::path(buf.c_str());
        }
    }
    fs::path proc_fb = fs::read_symlink("/proc/curproc/file", ec);
    if (!ec) return proc_fb;
    return {};
#else
    for (const char* link_path : { "/proc/self/exe", "/proc/curproc/exe", "/proc/curproc/file", "/proc/self/path/a.out" }) {
        fs::path resolved = fs::read_symlink(link_path, ec);
        if (!ec && !resolved.empty()) {
            return resolved;
        }
    }
    return {};
#endif
}

std::vector<fs::path> get_system_data_dirs() {
    std::vector<fs::path> dirs;

#if defined(_WIN32) || defined(_WIN64)
    std::string local_app = get_env_str("LOCALAPPDATA");
    std::string roam_app = get_env_str("APPDATA");
    if (!local_app.empty()) dirs.emplace_back(local_app);
    if (!roam_app.empty()) dirs.emplace_back(roam_app);
#elif defined(__APPLE__)
    std::string home = get_env_str("HOME");
    if (!home.empty()) {
        dirs.push_back(fs::path(home) / "Library" / "Application Support");
    }
    dirs.emplace_back("/opt/homebrew/share");
    dirs.emplace_back("/usr/local/share");
    dirs.emplace_back("/Library/Application Support");
#else
    std::string home = get_env_str("HOME");
    std::string xdg_data_home = get_env_str("XDG_DATA_HOME");
    if (!xdg_data_home.empty()) {
        dirs.emplace_back(xdg_data_home);
    } else if (!home.empty()) {
        dirs.push_back(fs::path(home) / ".local" / "share");
    }

    std::string xdg_data_dirs = get_env_str("XDG_DATA_DIRS");
    if (!xdg_data_dirs.empty()) {
        split_colon_paths(xdg_data_dirs, dirs);
    }

    if (!home.empty()) {
        dirs.push_back(fs::path(home) / ".nix-profile" / "share");
    }
    dirs.emplace_back("/run/current-system/sw/share");
    dirs.emplace_back("/usr/local/share");
    dirs.emplace_back("/usr/pkg/share");
    dirs.emplace_back("/usr/share");
#endif

    return dirs;
}

fs::path find_assets_directory() {
    std::vector<fs::path> candidates;
    std::error_code ec;

    fs::path exe = get_executable_path();
    if (!exe.empty()) {
        fs::path exe_dir = exe.parent_path();
        candidates.push_back(exe_dir / "assets");
        candidates.push_back(exe_dir.parent_path() / "assets");
        candidates.push_back(exe_dir.parent_path() / "share" / "wallpaper-finder" / "assets");
        candidates.push_back(exe_dir.parent_path() / "Resources" / "assets"); // macOS .app bundle
    }

#ifdef WF_INSTALL_DATADIR
    candidates.push_back(fs::path(WF_INSTALL_DATADIR) / "assets");
#endif
#ifdef WF_ASSETS_DIR
    candidates.emplace_back(WF_ASSETS_DIR);
#endif

    for (const auto& d : get_system_data_dirs()) {
        candidates.push_back(d / "wallpaper-finder" / "assets");
    }

    fs::path cwd = fs::current_path(ec);
    if (!ec && !cwd.empty()) {
        candidates.push_back(cwd / "assets");
    }

    for (const auto& c : candidates) {
        if (fs::exists(c / "fonts" / "Inter-Regular.ttf", ec) || fs::exists(c / "wallfinder.png", ec)) {
            return c;
        }
    }
    return {};
}

std::vector<fs::path> get_font_search_directories() {
    std::vector<fs::path> dirs;

#if defined(_WIN32) || defined(_WIN64)
    std::string windir = get_env_str("WINDIR");
    if (!windir.empty()) {
        append_unique_existing_dir(dirs, fs::path(windir) / "Fonts");
    }
    append_unique_existing_dir(dirs, "C:/Windows/Fonts");
    std::string local_app = get_env_str("LOCALAPPDATA");
    if (!local_app.empty()) {
        append_unique_existing_dir(dirs, fs::path(local_app) / "Microsoft" / "Windows" / "Fonts");
    }
#elif defined(__APPLE__)
    std::string home = get_env_str("HOME");
    if (!home.empty()) {
        append_unique_existing_dir(dirs, fs::path(home) / "Library" / "Fonts");
    }
    append_unique_existing_dir(dirs, "/Library/Fonts");
    append_unique_existing_dir(dirs, "/System/Library/Fonts");
    append_unique_existing_dir(dirs, "/System/Library/Fonts/Supplemental");
#else
    std::string home = get_env_str("HOME");
    if (!home.empty()) {
        append_unique_existing_dir(dirs, fs::path(home) / ".local" / "share" / "fonts");
        append_unique_existing_dir(dirs, fs::path(home) / ".fonts");
    }

    // XDG_DATA_DIRS (crucial para NixOS, Guix, Flatpak y Gentoo Prefix)
    for (const auto& base : get_system_data_dirs()) {
        fs::path froot = base / "fonts";
        append_unique_existing_dir(dirs, froot);
        for (const char* sub : {
            "TTF", "OTF", "truetype", "opentype",
            "dejavu", "noto", "liberation-fonts", "urw-fonts", "corefonts", // Gentoo / Alpine / Void
            "truetype/dejavu", "truetype/noto", "opentype/noto", "truetype/liberation", "truetype/freefont", // Debian / Ubuntu
            "google-noto", "google-noto-vf", "dejavu-sans-fonts", "liberation-sans", // Fedora / RHEL / openSUSE
            "cantarell"
        }) {
            append_unique_existing_dir(dirs, froot / sub);
        }
    }

    // Rutas adicionales de FreeBSD, OpenBSD y NetBSD
    for (const char* bsd_dir : {
        "/usr/local/share/fonts/dejavu",
        "/usr/local/share/fonts/noto",
        "/usr/local/share/fonts/TTF",
        "/usr/X11R6/lib/X11/fonts/TTF",
        "/usr/pkg/share/fonts/X11/TTF"
    }) {
        append_unique_existing_dir(dirs, bsd_dir);
    }
#endif

    return dirs;
}

fs::path find_system_font(const std::vector<std::string_view>& filenames) {
    std::error_code ec;
    const auto font_dirs = get_font_search_directories();
    for (std::string_view name : filenames) {
        for (const auto& dir : font_dirs) {
            fs::path cand = dir / name;
            if (fs::exists(cand, ec) && fs::is_regular_file(cand, ec)) {
                return cand;
            }
        }
    }
    return {};
}

bool is_executable_file(const fs::path& p) {
    std::error_code ec;
    if (!fs::exists(p, ec) || !fs::is_regular_file(p, ec)) {
        return false;
    }
#if defined(_WIN32) || defined(_WIN64)
    return true;
#else
    return ::access(p.c_str(), X_OK) == 0;
#endif
}

std::string find_executable(std::string_view name) {
    if (name.empty()) return {};

    fs::path direct(name);
    if (direct.is_absolute() && is_executable_file(direct)) {
        return direct.string();
    }

#if defined(_WIN32) || defined(_WIN64)
    const char sep = ';';
    const std::initializer_list<const char*> exts = { "", ".exe", ".cmd", ".bat" };
#else
    const char sep = ':';
    const std::initializer_list<const char*> exts = { "" };
#endif

    std::string path_env = get_env_str("PATH");
    if (!path_env.empty()) {
        std::string_view view(path_env);
        size_t start = 0;
        while (start < view.size()) {
            size_t end = view.find(sep, start);
            std::string_view dir = (end == std::string_view::npos)
                ? view.substr(start)
                : view.substr(start, end - start);
            if (!dir.empty()) {
                for (const char* ext : exts) {
                    fs::path cand = fs::path(dir) / (std::string(name) + ext);
                    if (is_executable_file(cand)) {
                        return cand.string();
                    }
                }
            }
            if (end == std::string_view::npos) break;
            start = end + 1;
        }
    }

#if !defined(_WIN32) && !defined(_WIN64)
    std::string home = get_env_str("HOME");
    if (!home.empty()) {
        for (const char* rel : { ".local/bin", ".nix-profile/bin" }) {
            fs::path cand = fs::path(home) / rel / name;
            if (is_executable_file(cand)) return cand.string();
        }
    }

    for (const char* fallback_dir : {
        "/run/current-system/sw/bin",
        "/opt/homebrew/bin",
        "/usr/local/bin",
        "/usr/pkg/bin",
        "/usr/bin",
        "/bin"
    }) {
        fs::path cand = fs::path(fallback_dir) / name;
        if (is_executable_file(cand)) {
            return cand.string();
        }
    }
#endif

    return {};
}

std::string escape_shell_arg(std::string_view arg) {
    std::string result = "'";
    result.reserve(arg.size() + 2);
    for (char c : arg) {
        if (c == '\'') {
            result += "'\\''";
        } else {
            result += c;
        }
    }
    result += "'";
    return result;
}

std::string detect_ca_bundle_path() {
#if defined(_WIN32) || defined(_WIN64) || defined(__APPLE__)
    return {}; // Schannel / SecureTransport o bundle nativo del sistema
#else
    std::error_code ec;
    std::string env_cert = get_env_str("SSL_CERT_FILE");
    if (!env_cert.empty() && fs::exists(env_cert, ec)) {
        return env_cert;
    }

    // Ordenado cubriendo Debian/Ubuntu/Gentoo/Arch, Fedora/RHEL, openSUSE, Alpine y FreeBSD/OpenBSD
    for (const char* ca : {
        "/etc/ssl/certs/ca-certificates.crt",
        "/etc/pki/tls/certs/ca-bundle.crt",
        "/etc/ssl/ca-bundle.pem",
        "/etc/pki/tls/cacert.pem",
        "/etc/pki/ca-trust/extracted/pem/tls-ca-bundle.pem",
        "/usr/local/share/certs/ca-root-nss.crt",
        "/etc/ssl/cert.pem"
    }) {
        if (fs::exists(ca, ec) && (fs::is_regular_file(ca, ec) || fs::is_symlink(ca, ec))) {
            return ca;
        }
    }
    return {};
#endif
}

bool open_external(const std::string& target) {
    if (target.empty()) return false;

#if defined(_WIN32) || defined(_WIN64)
    int wlen = ::MultiByteToWideChar(CP_UTF8, 0, target.data(), static_cast<int>(target.size()), nullptr, 0);
    if (wlen <= 0) return false;
    std::wstring wtarget(static_cast<size_t>(wlen), L'\0');
    ::MultiByteToWideChar(CP_UTF8, 0, target.data(), static_cast<int>(target.size()), wtarget.data(), wlen);
    HINSTANCE res = ::ShellExecuteW(nullptr, L"open", wtarget.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    return reinterpret_cast<intptr_t>(res) > 32;
#elif defined(__APPLE__)
    std::string cmd = "/usr/bin/open " + escape_shell_arg(target) + " >/dev/null 2>&1 &";
    return std::system(cmd.c_str()) == 0;
#else
    std::string quoted = escape_shell_arg(target);
    bool is_url = is_http_url(target);

    auto launch_detached = [](const std::string& invocation) -> bool {
        std::string cmd = "nohup " + invocation + " </dev/null >/dev/null 2>&1 &";
        return std::system(cmd.c_str()) == 0;
    };

    // 1. Herramientas estándar freedesktop / DE
    if (std::string xdg = find_executable("xdg-open"); !xdg.empty()) {
        return launch_detached(escape_shell_arg(xdg) + " " + quoted);
    }
    if (std::string gio = find_executable("gio"); !gio.empty()) {
        return launch_detached(escape_shell_arg(gio) + " open " + quoted);
    }
    for (const char* kio : { "kioclient", "kioclient5" }) {
        if (std::string bin = find_executable(kio); !bin.empty()) {
            return launch_detached(escape_shell_arg(bin) + " exec " + quoted);
        }
    }
    if (std::string exo = find_executable("exo-open"); !exo.empty()) {
        return launch_detached(escape_shell_arg(exo) + " " + quoted);
    }

    // 2. Fallbacks directos para instalaciones mínimas (Gentoo/Void/Alpine/WMs sin xdg-utils)
    if (is_url) {
        // $BROWSER según convención POSIX puede contener múltiples candidatos separados por ':'
        std::string env_browser = get_env_str("BROWSER");
        size_t pos = 0;
        while (pos < env_browser.size()) {
            size_t next = env_browser.find(':', pos);
            std::string entry = (next == std::string::npos)
                ? env_browser.substr(pos)
                : env_browser.substr(pos, next - pos);
            pos = (next == std::string::npos) ? env_browser.size() : (next + 1);
            if (entry.empty()) continue;

            // Extraer ejecutable base (soporta entradas simples como "firefox" o "/usr/bin/chromium")
            size_t sp = entry.find(' ');
            std::string exe_tok = (sp == std::string::npos) ? entry : entry.substr(0, sp);
            if (std::string b = find_executable(exe_tok); !b.empty()) {
                return launch_detached(escape_shell_arg(b) + " " + quoted);
            }
        }
        for (const char* br : { "firefox", "librewolf", "chromium", "google-chrome-stable", "brave", "qutebrowser", "epiphany", "falkon" }) {
            if (std::string bin = find_executable(br); !bin.empty()) {
                return launch_detached(escape_shell_arg(bin) + " " + quoted);
            }
        }
    } else {
        for (const char* fm : { "dolphin", "thunar", "pcmanfm-qt", "pcmanfm", "nemo", "caja", "nautilus", "spacefm" }) {
            if (std::string bin = find_executable(fm); !bin.empty()) {
                return launch_detached(escape_shell_arg(bin) + " " + quoted);
            }
        }
    }

    return false;
#endif
}

bool has_directory_picker() {
#if defined(_WIN32) || defined(_WIN64) || defined(__APPLE__)
    return false;
#else
    return !find_executable("kdialog").empty() ||
           !find_executable("zenity").empty() ||
           !find_executable("qarma").empty();
#endif
}

bool pick_directory_dialog(const std::filesystem::path& initial_dir, std::string& out_selected_path) {
    out_selected_path.clear();
#if defined(_WIN32) || defined(_WIN64) || defined(__APPLE__)
    (void)initial_dir;
    return false;
#else
    auto is_kde_session = []() -> bool {
        if (!get_env_str("KDE_FULL_SESSION").empty()) return true;
        std::string cur = get_env_str("XDG_CURRENT_DESKTOP");
        std::transform(cur.begin(), cur.end(), cur.begin(), [](unsigned char c) {
            return static_cast<char>(std::tolower(c));
        });
        return cur.find("kde") != std::string::npos || cur.find("plasma") != std::string::npos;
    };

    const bool prefer_kde = is_kde_session();
    const char* candidates_kde[3]   = { "kdialog", "zenity", "qarma" };
    const char* candidates_other[3] = { "zenity", "kdialog", "qarma" };
    const char* const* order = prefer_kde ? candidates_kde : candidates_other;

    std::string tool_name;
    std::string tool_bin;
    for (int i = 0; i < 3; ++i) {
        std::string bin = find_executable(order[i]);
        if (!bin.empty()) {
            tool_name = order[i];
            tool_bin = std::move(bin);
            break;
        }
    }
    if (tool_bin.empty()) {
        return false;
    }

    std::error_code ec;
    fs::path start_dir = initial_dir;
    if (start_dir.empty() || !fs::exists(start_dir, ec) || !fs::is_directory(start_dir, ec)) {
        std::string home = get_env_str("HOME");
        start_dir = home.empty() ? fs::current_path(ec) : fs::path(home);
    }

    std::string cmd;
    if (tool_name == "kdialog") {
        cmd = escape_shell_arg(tool_bin) + " --getexistingdirectory " +
              escape_shell_arg(start_dir.string()) +
              " --title 'Carpeta de fondos — WallFinder' 2>/dev/null";
    } else {
        std::string start_str = start_dir.string();
        if (!start_str.empty() && start_str.back() != '/') {
            start_str.push_back('/');
        }
        cmd = escape_shell_arg(tool_bin) + " --file-selection --directory --filename=" +
              escape_shell_arg(start_str) +
              " --title='Carpeta de fondos — WallFinder' 2>/dev/null";
    }

    FILE* pipe = ::popen(cmd.c_str(), "r");
    if (!pipe) {
        return false;
    }

    std::string result;
    char buf[512];
    while (std::fgets(buf, sizeof(buf), pipe) != nullptr) {
        result += buf;
    }
    int status = ::pclose(pipe);

    while (!result.empty() && (result.back() == '\n' || result.back() == '\r')) {
        result.pop_back();
    }

    if (status == -1 || !WIFEXITED(status) || WEXITSTATUS(status) != 0 || result.empty()) {
        return false;
    }

    out_selected_path = std::move(result);
    return true;
#endif
}

} // namespace wallpaper::platform
