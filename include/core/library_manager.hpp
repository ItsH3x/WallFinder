#pragma once

#include "core/models.hpp"
#include "net/wallpaper_provider.hpp"

#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace wallpaper {

struct AppliedHistoryEntry {
    std::string path;
    std::string id;
    std::string target_monitor;
};

// Gestor unificado para Favoritos persistentes (favorites.json), Historial de fondos aplicados
// y Biblioteca Local (Descargados), permitiendo exploración offline instantánea y filtrado perceptual.
class LibraryManager {
public:
    LibraryManager();

    static LibraryManager& instance();
    static std::filesystem::path get_default_favorites_path();
    static std::filesystem::path get_default_history_path();

    bool load_favorites(const std::filesystem::path& custom_path = "");
    bool save_favorites(const std::filesystem::path& custom_path = "") const;

    [[nodiscard]] bool is_favorite(std::string_view id) const;
    // Alterna estado de favorito. Devuelve true si quedó añadido, false si se eliminó.
    bool toggle_favorite(const WallpaperItem& item, const std::filesystem::path& custom_path = "");
    void update_favorite_metadata(const WallpaperItem& enriched_item, const std::filesystem::path& custom_path = "");

    [[nodiscard]] std::vector<WallpaperItem> get_favorites() const;
    [[nodiscard]] size_t favorites_count() const;

    // Historial persistente de fondos aplicados (hasta 20) para "Deshacer / Volver al anterior"
    bool load_history(const std::filesystem::path& custom_path = "");
    bool save_history(const std::filesystem::path& custom_path = "") const;
    void record_applied(
        const std::filesystem::path& file_path,
        const std::string& item_id = "",
        const std::string& target_monitor = "",
        const std::filesystem::path& custom_path = ""
    );
    [[nodiscard]] bool can_undo_applied() const;
    [[nodiscard]] std::optional<AppliedHistoryEntry> peek_last_applied() const;
    [[nodiscard]] std::optional<AppliedHistoryEntry> peek_previous_applied() const;
    [[nodiscard]] std::optional<AppliedHistoryEntry> pop_previous_applied(const std::filesystem::path& custom_path = "");
    [[nodiscard]] size_t history_count() const;

    // Elimina de forma segura un archivo dentro de allowed_root_dir (evita salir de la carpeta de fondos)
    static bool delete_local_wallpaper(
        const std::filesystem::path& file_path,
        const std::filesystem::path& allowed_root_dir
    );

    // Asistente de temporizador systemd --user para rotar fondos incluso con WallFinder cerrado
    static bool is_systemd_user_available();
    static bool is_background_rotation_enabled(const std::filesystem::path& unit_dir_override = "");
    static bool configure_background_rotation(
        int interval_minutes,
        const std::filesystem::path& exe_path,
        bool enable,
        std::string& out_message,
        const std::filesystem::path& unit_dir_override = ""
    );

    // Escanea archivos de imagen en la carpeta destino del usuario (sin decodificar píxeles, <0.1ms/archivo)
    [[nodiscard]] std::vector<WallpaperItem> scan_downloaded_wallpapers(const std::filesystem::path& wallpaper_dir) const;

    // Filtra una colección local (Favoritos o Descargados) usando palabras clave, resolución, ratio y color/OLED
    [[nodiscard]] static std::vector<WallpaperItem> filter_items_locally(
        std::vector<WallpaperItem> items,
        const SearchQuery& query
    );

private:
    mutable std::mutex mutex_;
    std::vector<WallpaperItem> favorites_;
    std::unordered_map<std::string, size_t> fav_index_;
    std::vector<AppliedHistoryEntry> applied_history_;

    void rebuild_index_locked();
};

} // namespace wallpaper
