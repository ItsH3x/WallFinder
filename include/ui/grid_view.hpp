#pragma once

#include "core/models.hpp"
#include <functional>
#include <string>
#include <vector>

namespace wallpaper {

class TextureCache;

enum class EmptyStateKind {
    NoResults = 0,
    TooManyFilters,
    NetworkError,
    EmptyFavorites,
    EmptyDownloads
};

struct GridCallbacks {
    std::function<void(const WallpaperItem& item, size_t index)> on_item_click;
    std::function<void(const WallpaperItem& item)> on_quick_apply;
    std::function<void(const WallpaperItem& item)> on_quick_save;
    std::function<void(const WallpaperItem& item)> on_toggle_favorite;
    std::function<void(const WallpaperItem& item)> on_find_similar;
    std::function<void(const WallpaperItem& item)> on_delete_local;
    std::function<void()> on_reset_filters;
    std::function<void()> on_relax_palette;
    std::string relax_palette_tooltip;
    std::function<void()> on_retry_search;
    std::function<void()> on_scroll_to_top;
    std::function<bool(const std::string& id)> is_applying_id;
};

class GridView {
public:
    GridView();
    ~GridView() = default;

    void reset_focus() noexcept {
        focused_index_ = -1;
        scroll_to_focused_ = false;
    }

    void render(
        const std::vector<WallpaperItem>& items,
        TextureCache& texture_cache,
        float card_target_width,
        bool is_loading,
        bool is_loading_more,
        bool has_more,
        const char* empty_title,
        const char* empty_subtitle,
        const GridCallbacks& callbacks,
        bool relaxed_mode = true,
        bool keyboard_nav_enabled = true,
        EmptyStateKind empty_kind = EmptyStateKind::NoResults
    );

private:
    int focused_index_{-1};
    bool scroll_to_focused_{false};

    void render_card(
        const WallpaperItem& item,
        size_t item_index,
        TextureCache& texture_cache,
        float card_w,
        float thumb_h,
        bool relaxed_mode,
        bool is_focused,
        const GridCallbacks& callbacks
    );

    void render_skeleton_card(
        size_t index,
        float card_w,
        float thumb_h,
        bool relaxed_mode
    );
};

} // namespace wallpaper
