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

// Gestor unificado para Favoritos persistentes (favorites.json) y Biblioteca Local (Descargados),
// permitiendo exploración offline instantánea y filtrado perceptual CIEDE2000/OLED local.
class LibraryManager {
public:
    LibraryManager();

    static LibraryManager& instance();
    static std::filesystem::path get_default_favorites_path();

    bool load_favorites(const std::filesystem::path& custom_path = "");
    bool save_favorites(const std::filesystem::path& custom_path = "") const;

    [[nodiscard]] bool is_favorite(std::string_view id) const;
    // Alterna estado de favorito. Devuelve true si quedó añadido, false si se eliminó.
    bool toggle_favorite(const WallpaperItem& item, const std::filesystem::path& custom_path = "");
    void update_favorite_metadata(const WallpaperItem& enriched_item, const std::filesystem::path& custom_path = "");

    [[nodiscard]] std::vector<WallpaperItem> get_favorites() const;
    [[nodiscard]] size_t favorites_count() const;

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

    void rebuild_index_locked();
};

} // namespace wallpaper
