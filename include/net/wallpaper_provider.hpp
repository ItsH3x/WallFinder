#pragma once

#include "core/models.hpp"

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace wallpaper {

using CancelPredicate = std::function<bool()>;

struct SearchQuery {
    std::string keywords;
    ResolutionFilter resolution = ResolutionFilter::ANY;
    bool resolution_at_least = false;   // true -> usa atleast=WxH; false -> usa resolutions=WxH
    std::string custom_resolution;
    std::string ratio;                  // "16x9", "21x9", "landscape", "portrait", etc.
    std::string categories = "111";     // General, Anime, People (binary flags)
    std::string purity = "110";         // Pureza Wallhaven ("100" SFW, "110" SFW+Sketchy, "111" con API key)
    std::string sorting = "toplist";    // "toplist", "hot", "views", "date_added", "favorites", "relevance", "random"
    std::string order = "desc";         // "desc" o "asc"
    std::string top_range = "1y";       // "1d", "3d", "1w", "1M", "3M", "6M", "1y"
    std::string random_seed;            // Semilla de 6 caracteres para paginar sorting=random sin duplicados
    bool hide_ai_art = false;           // true -> ai_art_filter=1
    std::string file_type;              // "", "png", "jpg" (se inyecta como type:png / type:jpg en q=)
    std::string color;                  // Hex sin '#' (ej. "cc0000", "0066cc")
    std::string color_secondary;        // Segundo color (compatibilidad bicolor clásica)
    bool combine_colors = false;        // true: busca varios colores en el mismo fondo
    std::vector<std::string> palette_colors;  // Paleta multi-color (1 a 5 hex sin '#') ordenados por prioridad
    std::vector<std::string> excluded_colors; // Colores excluidos explícitamente (hex sin '#')
    bool palette_strict = true;         // true: Precisa (todos los colores), false: Armónica (mejor afinidad)
    std::string color_temperature;      // "", "warm", "cool", "mono"
    std::string luminance;              // "", "dark" (OLED), "bright"
    int page = 1;
};

struct SearchPage {
    std::vector<WallpaperItem> items;
    int next_page = 2;
    bool has_more = true;
    int http_status = 200;
    std::string random_seed;            // Semilla devuelta por meta.seed en búsquedas aleatorias
    std::string error_message;
};

class IWallpaperProvider {
public:
    virtual ~IWallpaperProvider() = default;

    [[nodiscard]] virtual std::string get_name() const = 0;
    [[nodiscard]] virtual std::vector<WallpaperItem> search(const SearchQuery& query) = 0;

    [[nodiscard]] virtual SearchPage search_page(const SearchQuery& query, CancelPredicate is_cancelled = nullptr) {
        SearchPage page;
        if (is_cancelled && is_cancelled()) {
            page.has_more = false;
            return page;
        }
        page.items = search(query);
        page.next_page = query.page + 1;
        page.has_more = !page.items.empty();
        return page;
    }
    [[nodiscard]] virtual std::optional<WallpaperItem> get_details(const std::string& id) = 0;
};

} // namespace wallpaper
