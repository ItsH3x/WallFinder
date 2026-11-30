#pragma once

#include "app/config.hpp"
#include "core/models.hpp"
#include "net/http_client.hpp"

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace wallpaper {

struct MonitorInfo {
    std::string name;   // Conector o identificador (ej. "DP-1", "HDMI-A-1", "eDP-1")
    std::string label;  // Etiqueta legible (ej. "DP-1 · 2560x1440")
    std::string model;  // Fabricante/modelo si el compositor lo reporta
    int width{0};
    int height{0};
    int x{0};
    int y{0};
    int mm_width{0};
    int mm_height{0};
    int index{0};
    bool primary{false};
    bool focused{false};
};

struct WallpaperSetResult {
    bool success{false};
    std::string message;
    std::filesystem::path saved_path;
    std::string command_used;
};

class WallpaperSetter {
public:
    explicit WallpaperSetter(std::optional<DesktopEnvironment> de = std::nullopt);

    // Aplica el fondo desde una ruta local (opcionalmente en un monitor individual específico)
    WallpaperSetResult set_wallpaper(
        const std::filesystem::path& image_path,
        const std::string& target_monitor = ""
    );

    // Descarga (o reutiliza caché) y aplica el fondo (y sincroniza color de acento si está activo)
    WallpaperSetResult download_and_set(
        const WallpaperItem& item,
        const std::filesystem::path& destination_dir,
        std::function<void(size_t, size_t)> progress_cb = nullptr,
        const std::string& target_monitor = ""
    );

    // Guarda el fondo en destination_dir reutilizando la caché de vista previa si existe
    bool save_to_directory(
        const WallpaperItem& item,
        const std::filesystem::path& destination_dir,
        std::filesystem::path& out_saved_path,
        std::function<void(size_t, size_t)> progress_cb = nullptr
    );

    // Sincroniza el color de acento del escritorio (KDE Plasma 6 / hooks matugen o pywal)
    bool apply_accent_color(const WallpaperItem& item, const std::filesystem::path& image_path);

    // Detecta los monitores conectados con sus nombres de conector, geometría y resoluciones reales
    [[nodiscard]] std::vector<MonitorInfo> detect_monitors() const;

    // Detecta el conector del monitor donde se encuentra la ventana activa / foco actual (Wayland/X11)
    [[nodiscard]] std::string detect_active_monitor_name() const;

    std::filesystem::path build_filename(
        const WallpaperItem& item,
        const std::filesystem::path& destination_dir
    );

    static std::filesystem::path get_preview_cache_path(const std::string& id);

    bool register_in_system_wallpapers(
        const std::filesystem::path& image_path,
        const WallpaperItem& item
    );

    void set_system_data_dir_override(const std::filesystem::path& dir) { system_data_dir_override_ = dir; }
    [[nodiscard]] std::filesystem::path get_system_data_dir() const;

    void set_custom_command(std::string cmd) { custom_command_ = std::move(cmd); }
    [[nodiscard]] const std::string& get_custom_command() const noexcept { return custom_command_; }

    [[nodiscard]] std::string get_command_for(
        const std::filesystem::path& image_path,
        const std::string& target_monitor = ""
    ) const;
    [[nodiscard]] std::string get_command_for(
        const std::filesystem::path& image_path,
        DesktopEnvironment de,
        const std::string& target_monitor = ""
    ) const;

    [[nodiscard]] DesktopEnvironment get_desktop_environment() const noexcept { return desktop_env_; }
    void set_desktop_environment(DesktopEnvironment de) noexcept { desktop_env_ = de; }

    [[nodiscard]] bool is_dry_run() const noexcept { return dry_run_; }
    void set_dry_run(bool dry_run) noexcept { dry_run_ = dry_run; }

    using CommandRunner = std::function<int(const std::string& command, std::string& output)>;
    void set_command_runner(CommandRunner runner) { command_runner_ = std::move(runner); }
    void reset_command_runner() { command_runner_ = nullptr; }

    HttpClient& get_http_client() noexcept { return http_client_; }
    const HttpClient& get_http_client() const noexcept { return http_client_; }

private:
    DesktopEnvironment desktop_env_{DesktopEnvironment::UNKNOWN};
    HttpClient http_client_;
    bool dry_run_{false};
    CommandRunner command_runner_{nullptr};
    std::filesystem::path system_data_dir_override_;
    std::string custom_command_;

    int execute_command(const std::string& cmd, std::string& output) const;
};

} // namespace wallpaper
