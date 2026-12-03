#include "ui/grid_view.hpp"
#include "ui/theme.hpp"
#include "ui/ui_icons.hpp"
#include "app/platform.hpp"
#include "core/color_math.hpp"
#include "core/library_manager.hpp"
#include "core/texture_cache.hpp"

#include <imgui.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>

namespace wallpaper {

namespace {

using theme::FontScope;
using theme::fonts;

std::string fallback_size_short(uint64_t bytes) {
    if (bytes == 0) return "";
    char buf[32];
    if (bytes >= 1024ULL * 1024ULL) {
        std::snprintf(buf, sizeof(buf), "%.1f MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
    } else if (bytes >= 1024ULL) {
        std::snprintf(buf, sizeof(buf), "%.1f KB", static_cast<double>(bytes) / 1024.0);
    } else {
        std::snprintf(buf, sizeof(buf), "%llu B", static_cast<unsigned long long>(bytes));
    }
    return buf;
}

// Mezcla muy suave del color dominante del fondo sobre la superficie oscura para placeholders tranquilos
ImU32 blend_dominant_tint(const WallpaperItem& item, float weight) {
    ImU32 base = theme::kSurface;
    if (item.colors.empty()) return base;
    auto rgb = color::parse_hex(item.colors[0]);
    if (!rgb) return base;
    ImU32 dom = IM_COL32(static_cast<int>(rgb->r), static_cast<int>(rgb->g), static_cast<int>(rgb->b), 255);
    return theme::Lerp(base, dom, std::clamp(weight, 0.0f, 0.35f));
}

} // namespace

GridView::GridView() = default;

void GridView::render(
    const std::vector<WallpaperItem>& items,
    TextureCache& texture_cache,
    float card_target_width,
    bool is_loading,
    bool is_loading_more,
    bool has_more,
    const char* empty_title,
    const char* empty_subtitle,
    const GridCallbacks& callbacks,
    bool relaxed_mode,
    bool keyboard_nav_enabled,
    EmptyStateKind empty_kind
) {
    float avail_w = ImGui::GetContentRegionAvail().x;
    if (avail_w < 100.0f) {
        avail_w = 100.0f;
    }

    float min_card_w = std::clamp(card_target_width, 160.0f, 480.0f);
    const float gap = relaxed_mode ? 18.0f : 14.0f;
    int cols = std::max(1, static_cast<int>((avail_w + gap) / (min_card_w + gap)));
    float total_gaps = static_cast<float>(cols - 1) * gap;
    float card_w = (avail_w - total_gaps) / static_cast<float>(cols);
    float thumb_h = card_w * (9.0f / 16.0f);

    if (items.empty()) {
        focused_index_ = -1;
        scroll_to_focused_ = false;

        if (is_loading) {
            theme::mark_animating();
            // Barra indeterminada discreta en la parte superior de los skeleton cards (sin textos redundantes)
            {
                ImVec2 bar_origin = ImGui::GetCursorScreenPos();
                ImDrawList* dl = ImGui::GetWindowDrawList();
                const float track_w = std::min(164.0f, avail_w * 0.34f);
                const float track_h = 3.0f;
                const float tx0 = std::round(bar_origin.x + (avail_w - track_w) * 0.5f);
                const float ty0 = std::round(bar_origin.y + 5.0f);
                dl->AddRectFilled(ImVec2(tx0, ty0), ImVec2(tx0 + track_w, ty0 + track_h), theme::kSurface2, track_h * 0.5f);

                const float t = static_cast<float>(ImGui::GetTime());
                const float u = 0.5f - 0.5f * std::cos(t * 3.1f);
                const float pill_w = track_w * 0.34f;
                const float px0 = tx0 + (track_w - pill_w) * u;
                dl->AddRectFilled(ImVec2(px0, ty0), ImVec2(px0 + pill_w, ty0 + track_h), theme::kAccent, track_h * 0.5f);
                ImGui::Dummy(ImVec2(avail_w, 16.0f));
            }

            int skeleton_count = std::max(cols * 3, 12);
            for (int s = 0; s < skeleton_count; ++s) {
                if (s % cols != 0) {
                    ImGui::SameLine(0.0f, gap);
                }
                render_skeleton_card(static_cast<size_t>(s), card_w, thumb_h, relaxed_mode);
                if ((s + 1) % cols == 0 && relaxed_mode) {
                    ImGui::Dummy(ImVec2(0.0f, 4.0f));
                }
            }
            return;
        }

        ImVec2 region = ImGui::GetContentRegionAvail();
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + std::max(24.0f, region.y * 0.24f));

        // Emblema circular suave integrado en el lienzo de la galería
        {
            ImVec2 icon_origin = ImGui::GetCursorScreenPos();
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const float emblem_sz = 52.0f;
            ImVec2 ec(std::round(icon_origin.x + avail_w * 0.5f), std::round(icon_origin.y + emblem_sz * 0.5f));
            dl->AddCircleFilled(ec, emblem_sz * 0.5f, theme::kSurface2, 32);
            dl->AddCircle(ec, emblem_sz * 0.5f, theme::kBorder, 32, 1.0f);

            switch (empty_kind) {
                case EmptyStateKind::TooManyFilters:
                    icons::DrawPalette(dl, ec, 22.0f, theme::kAccentHover);
                    break;
                case EmptyStateKind::NetworkError:
                    icons::DrawAlert(dl, ec, 22.0f, theme::kDanger);
                    break;
                case EmptyStateKind::EmptyFavorites:
                    icons::DrawHeartOutline(dl, ec, 21.0f, IM_COL32(244, 63, 94, 230));
                    break;
                case EmptyStateKind::EmptyDownloads:
                    icons::DrawFolder(dl, ec, 22.0f, theme::kWarning);
                    break;
                case EmptyStateKind::NoResults:
                default:
                    icons::DrawSearch(dl, ec, 21.0f, theme::kTextMuted);
                    break;
            }
            ImGui::Dummy(ImVec2(avail_w, 56.0f));
        }

        ImGui::Dummy(ImVec2(0.0f, 6.0f));
        const char* msg1 = (empty_title && empty_title[0]) ? empty_title : "No se encontraron fondos de pantalla";
        const char* msg2 = (empty_subtitle && empty_subtitle[0])
            ? empty_subtitle
            : "Prueba buscando con otros términos o ajustando los filtros activos.";

        {
            FontScope fs(fonts().semibold, theme::kFontTitle);
            float tw1 = ImGui::CalcTextSize(msg1).x;
            ImGui::SetCursorPosX(std::max(12.0f, (avail_w - tw1) * 0.5f));
            ImGui::TextColored(theme::v4(theme::kText), "%s", msg1);
        }

        ImGui::Dummy(ImVec2(0.0f, 4.0f));
        {
            const float max_sub_w = std::max(220.0f, std::min(520.0f, avail_w - 32.0f));
            float tw2 = ImGui::CalcTextSize(msg2).x;
            if (tw2 <= max_sub_w) {
                ImGui::SetCursorPosX(std::max(12.0f, (avail_w - tw2) * 0.5f));
                ImGui::TextColored(theme::v4(theme::kTextMuted), "%s", msg2);
            } else {
                float box_x = std::max(12.0f, (avail_w - max_sub_w) * 0.5f);
                ImGui::SetCursorPosX(box_x);
                ImGui::PushTextWrapPos(box_x + max_sub_w);
                ImGui::TextColored(theme::v4(theme::kTextMuted), "%s", msg2);
                ImGui::PopTextWrapPos();
            }
        }

        const bool has_retry = static_cast<bool>(callbacks.on_retry_search);
        const bool has_relax = static_cast<bool>(callbacks.on_relax_palette);
        const bool has_reset = static_cast<bool>(callbacks.on_reset_filters);
        if (has_retry || has_relax || has_reset) {
            ImGui::Dummy(ImVec2(0.0f, 16.0f));
            const float btn_h = 36.0f;
            const float btn_gap = 10.0f;
            const float retry_w = 132.0f;
            const float relax_w = 166.0f;
            const float reset_w = 166.0f;

            int btn_cnt = (has_retry ? 1 : 0) + (has_relax ? 1 : 0) + (has_reset ? 1 : 0);
            float total_bw = (has_retry ? retry_w : 0.0f) +
                             (has_relax ? relax_w : 0.0f) +
                             (has_reset ? reset_w : 0.0f) +
                             btn_gap * static_cast<float>(std::max(0, btn_cnt - 1));

            ImGui::SetCursorPosX(std::max(12.0f, (avail_w - total_bw) * 0.5f));
            bool placed = false;

            if (has_retry) {
                if (theme::Button("##EmptyRetryBtn", icons::DrawReset, "Reintentar", ImVec2(retry_w, btn_h), theme::ButtonKind::Primary)) {
                    callbacks.on_retry_search();
                }
                placed = true;
            }
            if (has_relax) {
                if (placed) ImGui::SameLine(0.0f, btn_gap);
                theme::ButtonKind rkind = has_retry ? theme::ButtonKind::Secondary : theme::ButtonKind::Primary;
                if (theme::Button("##EmptyRelaxBtn", icons::DrawPalette, "Relajar paleta", ImVec2(relax_w, btn_h), rkind)) {
                    callbacks.on_relax_palette();
                }
                if (ImGui::IsItemHovered() && !callbacks.relax_palette_tooltip.empty()) {
                    ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                    ImGui::SetTooltip("%s", callbacks.relax_palette_tooltip.c_str());
                }
                placed = true;
            }
            if (has_reset) {
                if (placed) ImGui::SameLine(0.0f, btn_gap);
                theme::ButtonKind ckind = (has_retry || has_relax) ? theme::ButtonKind::Secondary : theme::ButtonKind::Primary;
                if (theme::Button("##EmptyResetBtn", icons::DrawReset, "Limpiar filtros", ImVec2(reset_w, btn_h), ckind)) {
                    callbacks.on_reset_filters();
                }
            }
        }
        return;
    }

    const int n_items = static_cast<int>(items.size());
    if (focused_index_ >= n_items) {
        focused_index_ = n_items - 1;
    }

    // --- Navegación fluida con teclado en la cuadrícula (↑↓←→ / WASD / Enter / Shift+Enter / L) ---
    ImGuiIO& io = ImGui::GetIO();
    if (keyboard_nav_enabled && !io.WantTextInput && !io.KeyCtrl && !io.KeyAlt &&
        !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId)) {
        int move_delta = 0;
        if (ImGui::IsKeyPressed(ImGuiKey_RightArrow) || ImGui::IsKeyPressed(ImGuiKey_D)) move_delta = 1;
        else if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow) || ImGui::IsKeyPressed(ImGuiKey_A)) move_delta = -1;
        else if (ImGui::IsKeyPressed(ImGuiKey_DownArrow) || ImGui::IsKeyPressed(ImGuiKey_S)) move_delta = cols;
        else if (ImGui::IsKeyPressed(ImGuiKey_UpArrow) || ImGui::IsKeyPressed(ImGuiKey_W)) move_delta = -cols;

        if (move_delta != 0) {
            if (focused_index_ < 0) {
                focused_index_ = 0;
            } else {
                focused_index_ = std::clamp(focused_index_ + move_delta, 0, n_items - 1);
            }
            scroll_to_focused_ = true;
        }

        if (focused_index_ >= 0 && focused_index_ < n_items) {
            const auto& fitem = items[static_cast<size_t>(focused_index_)];
            if (ImGui::IsKeyPressed(ImGuiKey_Enter, false) ||
                ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false) ||
                ImGui::IsKeyPressed(ImGuiKey_Space, false)) {
                if (io.KeyShift) {
                    if (callbacks.on_quick_apply) callbacks.on_quick_apply(fitem);
                } else {
                    if (callbacks.on_item_click) callbacks.on_item_click(fitem, static_cast<size_t>(focused_index_));
                }
            } else if (ImGui::IsKeyPressed(ImGuiKey_L, false)) {
                if (callbacks.on_toggle_favorite) callbacks.on_toggle_favorite(fitem);
            } else if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
                focused_index_ = -1;
            }
        }
    }

    for (size_t i = 0; i < items.size(); ++i) {
        if (i % static_cast<size_t>(cols) != 0) {
            ImGui::SameLine(0.0f, gap);
        }
        bool is_focused = (focused_index_ == static_cast<int>(i));
        render_card(items[i], i, texture_cache, card_w, thumb_h, relaxed_mode, is_focused, callbacks);
        if ((i + 1) % static_cast<size_t>(cols) == 0 && relaxed_mode && (i + 1) < items.size()) {
            ImGui::Dummy(ImVec2(0.0f, 4.0f));
        }
    }

    if (is_loading_more) {
        theme::mark_animating();
        ImGui::Dummy(ImVec2(0.0f, 10.0f));
        ImVec2 origin = ImGui::GetCursorScreenPos();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const float foot_h = 46.0f;
        const float pill_w = 68.0f;
        const float pill_h = 24.0f;
        const float cx = std::round(origin.x + avail_w * 0.5f);
        const float cy = std::round(origin.y + foot_h * 0.5f);
        ImVec2 pmin(cx - pill_w * 0.5f, cy - pill_h * 0.5f);
        ImVec2 pmax(cx + pill_w * 0.5f, cy + pill_h * 0.5f);
        dl->AddRectFilled(pmin, pmax, theme::kSurface, pill_h * 0.5f);
        dl->AddRect(pmin, pmax, theme::kBorder, pill_h * 0.5f);

        const float t = static_cast<float>(ImGui::GetTime());
        const ImVec4 acc_v4 = theme::v4(theme::kAccentHover);
        for (int d = -1; d <= 1; ++d) {
            float phase = t * 5.2f - static_cast<float>(d + 1) * 0.95f;
            float wave = 0.5f + 0.5f * std::sin(phase);
            float dy = -2.2f * std::max(0.0f, std::sin(phase));
            ImVec4 dc = acc_v4;
            dc.w = 0.35f + 0.65f * wave;
            dl->AddCircleFilled(
                ImVec2(cx + static_cast<float>(d) * 14.0f, cy + dy),
                3.2f,
                ImGui::ColorConvertFloat4ToU32(dc),
                14
            );
        }
        ImGui::Dummy(ImVec2(avail_w, foot_h));
    } else if (!has_more && !items.empty()) {
        ImGui::Dummy(ImVec2(0.0f, 12.0f));
        const char* end_msg = "· Fin de los resultados ·";
        ImVec2 origin = ImGui::GetCursorScreenPos();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const float sep_h = 34.0f;
        const float cy = std::round(origin.y + sep_h * 0.5f);

        ImVec2 tw_sz;
        {
            FontScope fs(fonts().medium, theme::kFontCaption + 0.5f);
            tw_sz = ImGui::CalcTextSize(end_msg);
            const float text_x = std::round(origin.x + (avail_w - tw_sz.x) * 0.5f);
            const float text_y = std::round(cy - tw_sz.y * 0.5f);
            const float line_span = std::min(120.0f, std::max(28.0f, (avail_w - tw_sz.x) * 0.25f));
            if (line_span > 24.0f) {
                dl->AddLine(ImVec2(text_x - 14.0f - line_span, cy), ImVec2(text_x - 14.0f, cy), theme::kBorder, 1.0f);
                dl->AddLine(ImVec2(text_x + tw_sz.x + 14.0f, cy), ImVec2(text_x + tw_sz.x + 14.0f + line_span, cy), theme::kBorder, 1.0f);
            }
            dl->AddText(ImVec2(text_x, text_y), theme::kTextSubtle, end_msg);
        }
        ImGui::Dummy(ImVec2(avail_w, sep_h));

        if (ImGui::GetScrollY() > 280.0f && callbacks.on_scroll_to_top) {
            const float top_w = 100.0f;
            ImGui::SetCursorPosX(std::max(8.0f, (avail_w - top_w) * 0.5f));
            if (theme::Button("##GridBackToTop", icons::DrawChevronUp, "Arriba", ImVec2(top_w, 28.0f), theme::ButtonKind::Secondary)) {
                callbacks.on_scroll_to_top();
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                ImGui::SetTooltip("Volver al inicio de la galería");
            }
        }
        ImGui::Dummy(ImVec2(0.0f, 10.0f));
    } else if (!items.empty()) {
        ImGui::Dummy(ImVec2(0.0f, 8.0f));
    }
}

void GridView::render_card(
    const WallpaperItem& item,
    size_t item_index,
    TextureCache& texture_cache,
    float card_w,
    float thumb_h,
    bool relaxed_mode,
    bool is_focused,
    const GridCallbacks& callbacks
) {
    ImGui::PushID(static_cast<int>(item_index));
    ImGui::PushID(item.id.c_str());

    const float footer_h = relaxed_mode ? 0.0f : 48.0f;
    const float card_h = thumb_h + footer_h;
    const float card_r = relaxed_mode ? 14.0f : theme::kRadius;

    ImVec2 p0 = ImGui::GetCursorScreenPos();
    ImVec2 p1 = ImVec2(p0.x + card_w, p0.y + card_h);

    if (is_focused && scroll_to_focused_) {
        ImGui::SetScrollHereY(0.38f);
        scroll_to_focused_ = false;
    }

    bool is_in_view = ImGui::IsRectVisible(
        ImVec2(p0.x, p0.y - 320.0f),
        ImVec2(p1.x, p1.y + 320.0f)
    );

    if (!is_in_view) {
        ImGui::Dummy(ImVec2(card_w, card_h));
        ImGui::PopID();
        ImGui::PopID();
        return;
    }

    ImDrawList* draw_list = ImGui::GetWindowDrawList();

    ImGui::BeginGroup();

    ImGui::SetNextItemAllowOverlap();
    bool card_clicked = ImGui::InvisibleButton("##card_interactive", ImVec2(card_w, card_h));
    bool card_hovered_raw = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenOverlappedByItem);
    bool card_active = ImGui::IsItemActive();

    if (card_hovered_raw && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        focused_index_ = static_cast<int>(item_index);
    }

    // Menú contextual con clic derecho
    if (ImGui::BeginPopupContextItem("##card_ctx")) {
        const bool is_fav_ctx = LibraryManager::instance().is_favorite(item.id);
        if (ImGui::MenuItem("Aplicar como fondo ahora") && callbacks.on_quick_apply) {
            callbacks.on_quick_apply(item);
        }
        if (item.local_path.empty() && ImGui::MenuItem("Guardar en carpeta") && callbacks.on_quick_save) {
            callbacks.on_quick_save(item);
        }
        if (ImGui::MenuItem(is_fav_ctx ? "Quitar de Favoritos" : "Añadir a Favoritos") && callbacks.on_toggle_favorite) {
            callbacks.on_toggle_favorite(item);
        }
        if ((item.source == "wallhaven" || item.source.empty()) && !item.id.empty()) {
            ImGui::Separator();
            if (ImGui::MenuItem("Buscar fondos similares") && callbacks.on_find_similar) {
                callbacks.on_find_similar(item);
            }
            if (ImGui::MenuItem("Abrir en Wallhaven")) {
                std::string u = item.web_url.empty() ? ("https://wallhaven.cc/w/" + item.id) : item.web_url;
                platform::open_external(u);
            }
        }
        if (!item.local_path.empty()) {
            ImGui::Separator();
            if (ImGui::MenuItem("Abrir carpeta contenedora")) {
                std::filesystem::path p(item.local_path);
                platform::open_external(p.has_parent_path() ? p.parent_path().string() : item.local_path);
            }
            if (callbacks.on_delete_local) {
                ImGui::PushStyleColor(ImGuiCol_Text, theme::v4(theme::kDanger));
                if (ImGui::MenuItem("Eliminar archivo del disco…")) {
                    callbacks.on_delete_local(item);
                }
                ImGui::PopStyleColor();
            }
        }
        ImGui::EndPopup();
    }

    const bool reveal_ui = card_hovered_raw || is_focused;
    float t_hov = theme::Animate(ImGui::GetID("##card_hov"), reveal_ui ? 1.0f : 0.0f, 12.0f);
    ImU32 card_bg = theme::Lerp(theme::kSurface, theme::kSurface2, t_hov);
    ImU32 border_col = (card_active || is_focused)
        ? theme::kAccentHover
        : theme::Lerp(theme::kBorder, theme::kAccentRing, t_hov);

    draw_list->AddRectFilled(p0, p1, card_bg, card_r);

    ImVec2 thumb_p0 = p0;
    ImVec2 thumb_p1 = ImVec2(p0.x + card_w, p0.y + thumb_h);
    const ImDrawFlags thumb_round_flags = relaxed_mode ? ImDrawFlags_RoundCornersAll : ImDrawFlags_RoundCornersTop;

    TextureInfo tex = texture_cache.get_texture(item.id);
    if (!tex.loaded && !tex.failed) {
        if (!texture_cache.is_loading(item.id)) {
            texture_cache.request_texture(item.id, item.preview_url, item.local_path);
        }
    }

    ImGuiID fade_id = ImGui::GetID("##fade_anim");
    float fade_t = 0.0f;
    if (tex.loaded && tex.texture_id != 0) {
        fade_t = theme::Animate(fade_id, 1.0f, 5.5f);
    } else {
        ImGui::GetStateStorage()->SetFloat(fade_id, 0.0f);
    }

    // Placeholder calmado tintado suavemente con el color dominante del fondo antes de que cargue
    if (fade_t < 1.0f && !tex.failed) {
        theme::mark_animating();
        float t = static_cast<float>(ImGui::GetTime());
        float phase = t * 2.1f - static_cast<float>(item_index) * 0.25f;
        float pulse = 0.5f + 0.5f * std::sin(phase);
        float remaining = 1.0f - fade_t;

        ImU32 dom_bg = blend_dominant_tint(item, 0.20f + 0.08f * pulse);
        ImVec4 dv = theme::v4(dom_bg);
        dv.w = remaining;
        draw_list->AddRectFilled(thumb_p0, thumb_p1, ImGui::ColorConvertFloat4ToU32(dv), card_r, thumb_round_flags);

        int shimmer_a = static_cast<int>((8.0f + 16.0f * pulse) * remaining);
        if (shimmer_a > 0) {
            draw_list->AddRectFilled(thumb_p0, thumb_p1, IM_COL32(255, 255, 255, shimmer_a), card_r, thumb_round_flags);
        }
    }

    if (tex.failed) {
        draw_list->AddRectFilled(thumb_p0, thumb_p1, theme::kSurface2, card_r, thumb_round_flags);
        const char* fail_txt = "Vista previa no disponible";
        ImVec2 ft_sz = ImGui::CalcTextSize(fail_txt);
        draw_list->AddText(ImVec2(thumb_p0.x + (card_w - ft_sz.x) * 0.5f, thumb_p0.y + (thumb_h - ft_sz.y) * 0.5f),
                           theme::kTextSubtle, fail_txt);
    } else if (tex.loaded && tex.texture_id != 0) {
        int img_alpha = static_cast<int>(fade_t * 255.0f);
        if (img_alpha > 0) {
            ImVec2 uv0(0.0f, 0.0f), uv1(1.0f, 1.0f);
            if (tex.width > 0 && tex.height > 0 && thumb_h > 0.0f) {
                float box_aspect = card_w / thumb_h;
                float tex_aspect = static_cast<float>(tex.width) / static_cast<float>(tex.height);
                if (tex_aspect > box_aspect) {
                    float vis_w = box_aspect / tex_aspect;
                    uv0.x = (1.0f - vis_w) * 0.5f;
                    uv1.x = 1.0f - uv0.x;
                } else if (tex_aspect < box_aspect) {
                    float vis_h = tex_aspect / box_aspect;
                    uv0.y = (1.0f - vis_h) * 0.5f;
                    uv1.y = 1.0f - uv0.y;
                }
            }

            ImTextureRef tex_ref(static_cast<ImTextureID>(tex.texture_id));
            draw_list->AddImageRounded(
                tex_ref,
                thumb_p0, thumb_p1,
                uv0, uv1,
                IM_COL32(255, 255, 255, img_alpha),
                card_r,
                thumb_round_flags
            );
        }
    }

    // En Modo Relajado: velo degradado sutil abajo que solo aparece al pasar el ratón o enfocar con teclado
    if (relaxed_mode && t_hov > 0.02f) {
        float scrim_h = std::min(58.0f, thumb_h * 0.42f);
        ImVec2 sc0(thumb_p0.x, thumb_p1.y - scrim_h);
        ImU32 c_top = IM_COL32(8, 10, 16, 0);
        ImU32 c_bot = IM_COL32(8, 10, 16, static_cast<int>(210.0f * t_hov));
        draw_list->AddRectFilledMultiColor(sc0, thumb_p1, c_top, c_top, c_bot, c_bot);
    }

    // --- Botones rápidos ergonómicos en la parte superior de la miniatura ---
    bool sub_action_clicked = false;
    const bool is_fav = LibraryManager::instance().is_favorite(item.id);
    const bool is_applying = callbacks.is_applying_id && callbacks.is_applying_id(item.id);

    // 1. Botón Favorito (♥) en esquina superior izquierda
    if (is_fav || t_hov > 0.02f) {
        float fav_sz = 28.0f;
        ImVec2 fav_min(thumb_p0.x + 9.0f, thumb_p0.y + 9.0f);
        ImGui::SetCursorScreenPos(fav_min);
        bool fav_click = ImGui::InvisibleButton("##fav_btn", ImVec2(fav_sz, fav_sz));
        bool fav_hov = ImGui::IsItemHovered();
        float vis = is_fav ? (relaxed_mode ? std::max(0.72f, t_hov) : 1.0f) : t_hov;

        ImVec2 fc(fav_min.x + fav_sz * 0.5f, fav_min.y + fav_sz * 0.5f);
        draw_list->AddCircleFilled(fc, fav_sz * 0.5f, IM_COL32(10, 12, 20, static_cast<int>((fav_hov ? 235.0f : 185.0f) * vis)), 22);
        draw_list->AddCircle(
            fc,
            fav_sz * 0.5f,
            is_fav ? IM_COL32(244, 63, 94, static_cast<int>(185.0f * vis))
                   : IM_COL32(255, 255, 255, static_cast<int>(55.0f * vis)),
            22
        );
        if (is_fav) {
            icons::DrawHeartFilled(draw_list, fc, 14.0f, IM_COL32(244, 63, 94, static_cast<int>(255.0f * vis)));
        } else {
            icons::DrawHeartOutline(draw_list, fc, 14.0f, IM_COL32(235, 240, 250, static_cast<int>(240.0f * vis)));
        }
        if (fav_hov) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            ImGui::SetTooltip(is_fav ? "Quitar de Favoritos (L)" : "Guardar en Favoritos (L)");
        }
        if (fav_click && callbacks.on_toggle_favorite) {
            callbacks.on_toggle_favorite(item);
            sub_action_clicked = true;
        }
    }

    // 2. Botón Aplicar directo en 1 clic (o spinner si está aplicando)
    if (is_applying || t_hov > 0.02f) {
        const char* app_lbl = is_applying ? "Aplicando…" : "Aplicar";
        ImVec2 app_tsz;
        {
            FontScope fs(fonts().semibold, theme::kFontCaption);
            app_tsz = ImGui::CalcTextSize(app_lbl);
        }
        float pill_h = 26.0f;
        float pill_w = 13.0f + 6.0f + app_tsz.x + 18.0f;
        ImVec2 qa_min(thumb_p1.x - pill_w - 9.0f, thumb_p0.y + 9.0f);
        ImVec2 qa_max(thumb_p1.x - 9.0f, qa_min.y + pill_h);
        ImGui::SetCursorScreenPos(qa_min);
        bool qa_click = ImGui::InvisibleButton("##qa_apply", ImVec2(pill_w, pill_h));
        bool qa_hov = ImGui::IsItemHovered();
        float vis = is_applying ? 1.0f : t_hov;

        ImU32 qa_bg = is_applying
            ? IM_COL32(34, 160, 94, 235)
            : (qa_hov ? theme::kAccent : IM_COL32(12, 15, 24, static_cast<int>(210.0f * vis)));
        draw_list->AddRectFilled(qa_min, qa_max, qa_bg, pill_h * 0.5f);
        draw_list->AddRect(qa_min, qa_max, IM_COL32(255, 255, 255, static_cast<int>(65.0f * vis)), pill_h * 0.5f);

        float cy = (qa_min.y + qa_max.y) * 0.5f;
        ImVec2 ic(qa_min.x + 14.0f, cy);
        ImU32 qa_fg = (!is_applying && qa_hov)
            ? theme::kAccentText
            : IM_COL32(255, 255, 255, static_cast<int>(248.0f * vis));
        if (is_applying) {
            theme::mark_animating();
            float ang = static_cast<float>(ImGui::GetTime()) * 7.5f;
            draw_list->PathArcTo(ic, 5.5f, ang, ang + 4.3f, 14);
            draw_list->PathStroke(IM_COL32(255, 255, 255, 255), 0, 1.9f);
        } else {
            icons::DrawDesktop(draw_list, ic, 12.5f, qa_fg);
        }
        {
            FontScope fs(fonts().semibold, theme::kFontCaption);
            draw_list->AddText(
                ImVec2(qa_min.x + 25.0f, std::round(cy - app_tsz.y * 0.5f)),
                qa_fg,
                app_lbl
            );
        }
        if (qa_hov && !is_applying) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            ImGui::SetTooltip("Aplicar directamente al escritorio (Shift+Enter)");
        }
        if (qa_click && !is_applying && callbacks.on_quick_apply) {
            callbacks.on_quick_apply(item);
            sub_action_clicked = true;
        }
    }

    ImGui::EndGroup();

    const std::string fallback_res = item.cached_res_label.empty()
        ? (std::to_string(item.width) + "x" + std::to_string(item.height))
        : std::string{};
    const char* res_cstr = item.cached_res_label.empty() ? fallback_res.c_str() : item.cached_res_label.c_str();

    if (relaxed_mode) {
        // En Modo Relajado, los metadatos y la paleta se revelan suavemente solo en hover/foco
        if (t_hov > 0.04f) {
            const float pad_x = 11.0f;
            const float bot_y = thumb_p1.y - 10.0f;
            if (item.width > 0 && item.height > 0) {
                std::string meta_txt = res_cstr;
                if (!item.cached_ratio_label.empty()) {
                    meta_txt += " · " + item.cached_ratio_label;
                }
                FontScope fs(fonts().medium, theme::kFontCaption);
                ImVec2 msz = ImGui::CalcTextSize(meta_txt.c_str());
                draw_list->AddText(
                    ImVec2(thumb_p0.x + pad_x, bot_y - msz.y),
                    IM_COL32(242, 245, 252, static_cast<int>(240.0f * t_hov)),
                    meta_txt.c_str()
                );
            }
            if (!item.colors.empty()) {
                size_t n_dots = std::min<size_t>(item.colors.size(), 4);
                float dot_r = 4.0f;
                float dot_step = 11.0f;
                float start_dx = thumb_p1.x - pad_x - dot_r - static_cast<float>(n_dots - 1) * dot_step;
                float dot_cy = bot_y - 6.0f;
                for (size_t d = 0; d < n_dots; ++d) {
                    if (auto rgb = color::parse_hex(item.colors[d])) {
                        ImU32 dc = IM_COL32(static_cast<int>(rgb->r), static_cast<int>(rgb->g), static_cast<int>(rgb->b),
                                            static_cast<int>(245.0f * t_hov));
                        ImVec2 dc_pos(start_dx + static_cast<float>(d) * dot_step, dot_cy);
                        draw_list->AddCircleFilled(dc_pos, dot_r, dc, 12);
                        draw_list->AddCircle(dc_pos, dot_r, IM_COL32(255, 255, 255, static_cast<int>(75.0f * t_hov)), 12, 1.0f);
                    }
                }
            }
        }
    } else {
        // Modo Detallado clásico (badges siempre visibles + pie de tarjeta completo)
        if (fade_t > 0.05f && item.width > 0 && item.height > 0) {
            float badge_pad_x = 8.0f;
            float badge_pad_y = 3.5f;
            float badge_margin = 7.0f;

            ImVec2 badge_sz;
            {
                FontScope fs(fonts().medium, theme::kFontCaption);
                badge_sz = ImGui::CalcTextSize(res_cstr);
            }
            ImVec2 b_min = ImVec2(thumb_p1.x - badge_sz.x - badge_pad_x * 2.0f - badge_margin, thumb_p1.y - badge_sz.y - badge_pad_y * 2.0f - badge_margin);
            ImVec2 b_max = ImVec2(thumb_p1.x - badge_margin, thumb_p1.y - badge_margin);
            float res_pill_r = (b_max.y - b_min.y) * 0.5f;
            draw_list->AddRectFilled(b_min, b_max, IM_COL32(10, 12, 18, static_cast<int>(225.0f * fade_t)), res_pill_r);
            draw_list->AddRect(b_min, b_max, IM_COL32(80, 85, 105, static_cast<int>(180.0f * fade_t)), res_pill_r);
            {
                FontScope fs(fonts().medium, theme::kFontCaption);
                draw_list->AddText(ImVec2(b_min.x + badge_pad_x, b_min.y + badge_pad_y),
                                   IM_COL32(255, 255, 255, static_cast<int>(255.0f * fade_t)), res_cstr);
            }

            if (!item.cached_ratio_label.empty()) {
                ImVec2 r_sz;
                {
                    FontScope fs(fonts().medium, theme::kFontCaption);
                    r_sz = ImGui::CalcTextSize(item.cached_ratio_label.c_str());
                }
                ImVec2 rb_min = ImVec2(thumb_p0.x + badge_margin, thumb_p1.y - r_sz.y - badge_pad_y * 2.0f - badge_margin);
                ImVec2 rb_max = ImVec2(thumb_p0.x + badge_margin + r_sz.x + badge_pad_x * 2.0f, thumb_p1.y - badge_margin);
                float ratio_pill_r = (rb_max.y - rb_min.y) * 0.5f;
                draw_list->AddRectFilled(rb_min, rb_max, IM_COL32(10, 12, 18, static_cast<int>(215.0f * fade_t)), ratio_pill_r);
                draw_list->AddRect(rb_min, rb_max, IM_COL32(80, 85, 105, static_cast<int>(180.0f * fade_t)), ratio_pill_r);
                {
                    FontScope fs(fonts().medium, theme::kFontCaption);
                    draw_list->AddText(ImVec2(rb_min.x + badge_pad_x, rb_min.y + badge_pad_y),
                                       IM_COL32(180, 190, 210, static_cast<int>(230.0f * fade_t)), item.cached_ratio_label.c_str());
                }
            }
        }

        float footer_y = thumb_p1.y + 7.0f;
        float footer_x = p0.x + 10.0f;

        char title_buf[64];
        std::snprintf(title_buf, sizeof(title_buf), "#%s", item.id.c_str());
        {
            FontScope fs(fonts().semibold, theme::kFontSmall + 1.0f);
            draw_list->AddText(ImVec2(footer_x, footer_y), theme::kText, title_buf);
        }

        const std::string fb_sz = (item.cached_size_label.empty() && item.file_size > 0)
            ? fallback_size_short(item.file_size)
            : std::string{};
        const char* sz_cstr = !item.cached_size_label.empty() ? item.cached_size_label.c_str() : fb_sz.c_str();
        if (sz_cstr[0] != '\0') {
            FontScope fs(fonts().medium, theme::kFontCaption);
            ImVec2 sz_dim = ImGui::CalcTextSize(sz_cstr);
            draw_list->AddText(ImVec2(p1.x - sz_dim.x - 10.0f, footer_y + 1.0f), theme::kTextMuted, sz_cstr);
        }

        float sub_y = footer_y + 19.0f;
        if (!item.tags.empty()) {
            char tag_buf[64];
            std::snprintf(tag_buf, sizeof(tag_buf), "#%s", item.tags[0].c_str());
            FontScope fs(fonts().regular, theme::kFontCaption);
            draw_list->AddText(ImVec2(footer_x, sub_y), theme::kTextSubtle, tag_buf);
        } else {
            const char* src_cstr = !item.local_path.empty() ? "En carpeta local" : (item.source.empty() ? "Wallhaven" : item.source.c_str());
            FontScope fs(fonts().regular, theme::kFontCaption);
            draw_list->AddText(ImVec2(footer_x, sub_y), theme::kTextSubtle, src_cstr);
        }

        if (!item.colors.empty()) {
            size_t n_dots = std::min<size_t>(item.colors.size(), 4);
            float dot_r = 3.8f;
            float dot_step = 10.5f;
            float start_dx = p1.x - 11.0f - static_cast<float>(n_dots - 1) * dot_step;
            float dot_cy = sub_y + 6.5f;
            for (size_t d = 0; d < n_dots; ++d) {
                if (auto rgb = color::parse_hex(item.colors[d])) {
                    ImU32 dc = IM_COL32(static_cast<int>(rgb->r), static_cast<int>(rgb->g), static_cast<int>(rgb->b), 245);
                    ImVec2 dc_pos(start_dx + static_cast<float>(d) * dot_step, dot_cy);
                    draw_list->AddCircleFilled(dc_pos, dot_r, dc, 12);
                    draw_list->AddCircle(dc_pos, dot_r, IM_COL32(255, 255, 255, 45), 12, 1.0f);
                }
            }
        }
    }

    draw_list->AddRect(p0, p1, border_col, card_r, 0, is_focused ? 2.2f : (card_hovered_raw ? 1.5f : 1.0f));

    if (card_clicked && !sub_action_clicked && callbacks.on_item_click) {
        callbacks.on_item_click(item, item_index);
    }

    ImGui::PopID();
    ImGui::PopID();
}

void GridView::render_skeleton_card(size_t index, float card_w, float thumb_h, bool relaxed_mode) {
    const float footer_h = relaxed_mode ? 0.0f : 48.0f;
    const float card_h = thumb_h + footer_h;
    const float card_r = relaxed_mode ? 14.0f : theme::kRadius;
    ImVec2 p0 = ImGui::GetCursorScreenPos();
    ImVec2 p1 = ImVec2(p0.x + card_w, p0.y + card_h);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p0, p1, theme::kSurface, card_r);

    float t = static_cast<float>(ImGui::GetTime());
    float phase = t * 2.1f - static_cast<float>(index) * 0.25f;
    float pulse = 0.5f + 0.5f * std::sin(phase);

    int alpha = static_cast<int>(10.0f + 18.0f * pulse);
    ImU32 pulse_col = theme::is_light_theme()
        ? IM_COL32(28, 32, 42, alpha)
        : IM_COL32(255, 255, 255, alpha);
    ImVec2 thumb_p1 = ImVec2(p0.x + card_w, p0.y + thumb_h);
    dl->AddRectFilled(p0, thumb_p1, pulse_col, card_r,
                      relaxed_mode ? ImDrawFlags_RoundCornersAll : ImDrawFlags_RoundCornersTop);

    if (!relaxed_mode) {
        float f_alpha = 14.0f + 18.0f * pulse;
        dl->AddRectFilled(ImVec2(p0.x + 10.0f, thumb_p1.y + 10.0f),
                          ImVec2(p0.x + card_w * 0.45f, thumb_p1.y + 20.0f),
                          IM_COL32(135, 140, 150, static_cast<int>(f_alpha)), 4.0f);
        dl->AddRectFilled(ImVec2(p0.x + 10.0f, thumb_p1.y + 26.0f),
                          ImVec2(p0.x + card_w * 0.28f, thumb_p1.y + 34.0f),
                          IM_COL32(135, 140, 150, static_cast<int>(f_alpha * 0.65f)), 3.0f);
    }

    dl->AddRect(p0, p1, theme::kBorder, card_r);
    ImGui::Dummy(ImVec2(card_w, card_h));
}

} // namespace wallpaper
