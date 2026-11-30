#pragma once

#include "core/models.hpp"
#include <functional>
#include <string>
#include <vector>

namespace wallpaper {

class TextureCache;

struct GridCallbacks {
    std::function<void(const WallpaperItem& item, size_t index)> on_item_click;
    std::function<void(const WallpaperItem& item)> on_quick_apply;
    std::function<void(const WallpaperItem& item)> on_quick_save;
    std::function<void(const WallpaperItem& item)> on_toggle_favorite;
    std::function<void(const WallpaperItem& item)> on_find_similar;
    std::function<void()> on_reset_filters;
    std::function<bool(const std::string& id)> is_applying_id;
};

class GridView {
public:
    GridView();
    ~GridView() = default;

    void render(
        const std::vector<WallpaperItem>& items,
        TextureCache& texture_cache,
        float card_target_width,
        bool is_loading,
        bool is_loading_more,
        bool has_more,
        const char* empty_title,
        const char* empty_subtitle,
        const GridCallbacks& callbacks
    );

private:
    void render_card(
        const WallpaperItem& item,
        size_t item_index,
        TextureCache& texture_cache,
        float card_w,
        float thumb_h,
        const GridCallbacks& callbacks
    );

    void render_skeleton_card(
        size_t index,
        float card_w,
        float thumb_h
    );
};

} // namespace wallpaper
