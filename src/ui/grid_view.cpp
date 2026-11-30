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
    const GridCallbacks& callbacks
) {
    float avail_w = ImGui::GetContentRegionAvail().x;
    if (avail_w < 100.0f) {
        avail_w = 100.0f;
    }

    float min_card_w = std::clamp(card_target_width, 160.0f, 480.0f);
    const float gap = 14.0f;
    int cols = std::max(1, static_cast<int>((avail_w + gap) / (min_card_w + gap)));
    float total_gaps = static_cast<float>(cols - 1) * gap;
    float card_w = (avail_w - total_gaps) / static_cast<float>(cols);
    float thumb_h = card_w * (9.0f / 16.0f);

    if (items.empty()) {
        if (is_loading) {
            theme::mark_animating();
            int skeleton_count = std::max(cols * 2, 8);
            for (int s = 0; s < skeleton_count; ++s) {
                if (s % cols != 0) {
                    ImGui::SameLine(0.0f, gap);
                }
                render_skeleton_card(static_cast<size_t>(s), card_w, thumb_h);
            }
            return;
        }

        ImVec2 region = ImGui::GetContentRegionAvail();
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + std::max(24.0f, region.y * 0.30f));
        const char* msg1 = (empty_title && empty_title[0]) ? empty_title : "No se encontraron fondos de pantalla";
        const char* msg2 = (empty_subtitle && empty_subtitle[0])
            ? empty_subtitle
            : "Prueba buscando con otros términos o ajustando los filtros activos.";

        {
            FontScope fs(fonts().semibold, theme::kFontTitle);
            float tw1 = ImGui::CalcTextSize(msg1).x;
            ImGui::SetCursorPosX(std::max(8.0f, (avail_w - tw1) * 0.5f));
            ImGui::TextColored(ImVec4(0.9f, 0.92f, 0.96f, 1.0f), "%s", msg1);
        }

        ImGui::Dummy(ImVec2(0.0f, 4.0f));
        float tw2 = ImGui::CalcTextSize(msg2).x;
        ImGui::SetCursorPosX(std::max(8.0f, (avail_w - tw2) * 0.5f));
        ImGui::TextColored(ImVec4(0.55f, 0.60f, 0.70f, 1.0f), "%s", msg2);

        if (callbacks.on_reset_filters) {
            ImGui::Dummy(ImVec2(0.0f, 12.0f));
            float bw = 180.0f;
            ImGui::SetCursorPosX(std::max(8.0f, (avail_w - bw) * 0.5f));
            if (theme::Button("##EmptyResetBtn", icons::DrawReset, "Restablecer filtros", ImVec2(bw, 34.0f), theme::ButtonKind::Secondary)) {
                callbacks.on_reset_filters();
            }
        }
        return;
    }

    for (size_t i = 0; i < items.size(); ++i) {
        if (i % cols != 0) {
            ImGui::SameLine(0.0f, gap);
        }
        render_card(items[i], i, texture_cache, card_w, thumb_h, callbacks);
    }

    if (is_loading_more) {
        theme::mark_animating();
        ImGui::Dummy(ImVec2(0.0f, 10.0f));
        size_t base_idx = items.size();
        for (int s = 0; s < cols; ++s) {
            if (s % cols != 0) {
                ImGui::SameLine(0.0f, gap);
            }
            render_skeleton_card(base_idx + static_cast<size_t>(s), card_w, thumb_h);
        }
    } else if (!has_more && !items.empty()) {
        ImGui::Spacing();
        ImGui::Spacing();
        const char* end_msg = "✓ Has llegado al final de la colección";
        float tw = ImGui::CalcTextSize(end_msg).x;
        ImGui::SetCursorPosX(std::max(8.0f, (avail_w - tw) * 0.5f));
        ImGui::TextColored(ImVec4(0.50f, 0.55f, 0.68f, 0.9f), "%s", end_msg);
        ImGui::Spacing();
    }
}

void GridView::render_card(
    const WallpaperItem& item,
    size_t item_index,
    TextureCache& texture_cache,
    float card_w,
    float thumb_h,
    const GridCallbacks& callbacks
) {
    ImGui::PushID(static_cast<int>(item_index));
    ImGui::PushID(item.id.c_str());

    float footer_h = 48.0f;
    float card_h = thumb_h + footer_h;

    ImVec2 p0 = ImGui::GetCursorScreenPos();
    ImVec2 p1 = ImVec2(p0.x + card_w, p0.y + card_h);

    bool is_in_view = ImGui::IsRectVisible(
        ImVec2(p0.x, p0.y - 300.0f),
        ImVec2(p1.x, p1.y + 300.0f)
    );

    if (!is_in_view) {
        ImGui::Dummy(ImVec2(card_w, card_h));
        ImGui::PopID();
        ImGui::PopID();
        return;
    }

    ImDrawList* draw_list = ImGui::GetWindowDrawList();

    // Permitir botones superpuestos encima de la tarjeta
    ImGui::SetNextItemAllowOverlap();
    bool card_clicked = ImGui::InvisibleButton("##card_interactive", ImVec2(card_w, card_h));
    bool card_hovered_raw = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenOverlappedByItem);
    bool card_active = ImGui::IsItemActive();

    // Menú contextual de clic derecho sobre la tarjeta
    if (ImGui::BeginPopupContextItem("##card_ctx")) {
        const bool is_fav_ctx = LibraryManager::instance().is_favorite(item.id);
        if (ImGui::MenuItem("Aplicar como fondo ahora") && callbacks.on_quick_apply) {
            callbacks.on_quick_apply(item);
        }
        if (ImGui::MenuItem("Guardar en carpeta") && callbacks.on_quick_save) {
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
        ImGui::EndPopup();
    }

    float t_hov = theme::Animate(ImGui::GetID("##card_hov"), card_hovered_raw ? 1.0f : 0.0f, 16.0f);
    ImU32 card_bg = theme::Lerp(theme::kSurface, theme::kSurface2, t_hov);
    ImU32 border_col = card_active ? theme::kAccentHover
                                   : theme::Lerp(theme::kBorder, theme::kAccentRing, t_hov);

    draw_list->AddRectFilled(p0, p1, card_bg, theme::kRadius);

    ImVec2 thumb_p0 = p0;
    ImVec2 thumb_p1 = ImVec2(p0.x + card_w, p0.y + thumb_h);

    TextureInfo tex = texture_cache.get_texture(item.id);
    if (!tex.loaded && !tex.failed) {
        if (!texture_cache.is_loading(item.id)) {
            texture_cache.request_texture(item.id, item.preview_url, item.local_path);
        }
    }

    ImGuiID fade_id = ImGui::GetID("##fade_anim");
    float fade_t = 0.0f;
    if (tex.loaded && tex.texture_id != 0) {
        fade_t = theme::Animate(fade_id, 1.0f, 6.0f);
    } else {
        ImGui::GetStateStorage()->SetFloat(fade_id, 0.0f);
    }

    if (fade_t < 1.0f && !tex.failed) {
        theme::mark_animating();
        float t = static_cast<float>(ImGui::GetTime());
        float phase = t * 3.6f - static_cast<float>(item_index) * 0.22f;
        float s1 = std::sin(phase);
        float s2 = std::sin(phase * 2.0f);
        float pulse = std::max(0.0f, s1 * 0.7f + s2 * 0.3f);
        pulse = pulse * pulse;

        float remaining = 1.0f - fade_t;
        int alpha = static_cast<int>((18.0f + 36.0f * pulse) * remaining);
        if (alpha > 0) {
            draw_list->AddRectFilled(thumb_p0, thumb_p1, IM_COL32(135, 140, 150, alpha),
                                     theme::kRadius, ImDrawFlags_RoundCornersTop);
            int border_a = static_cast<int>((10.0f + 20.0f * pulse) * remaining);
            if (border_a > 0) {
                draw_list->AddRect(thumb_p0, thumb_p1, IM_COL32(160, 165, 180, border_a),
                                   theme::kRadius, ImDrawFlags_RoundCornersTop, 1.0f);
            }
        }
    }

    if (tex.failed) {
        draw_list->AddRectFilled(thumb_p0, thumb_p1, theme::kSurface2, theme::kRadius, ImDrawFlags_RoundCornersTop);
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
                theme::kRadius,
                ImDrawFlags_RoundCornersTop
            );
        }
    }

    // --- Botones rápidos ergonómicos en la parte superior de la miniatura ---
    bool sub_action_clicked = false;
    const bool is_fav = LibraryManager::instance().is_favorite(item.id);
    const bool is_applying = callbacks.is_applying_id && callbacks.is_applying_id(item.id);
    ImVec2 saved_cursor = ImGui::GetCursorScreenPos();

    // 1. Botón Favorito (♥) en esquina superior izquierda
    if (is_fav || t_hov > 0.02f) {
        float fav_sz = 28.0f;
        ImVec2 fav_min(thumb_p0.x + 8.0f, thumb_p0.y + 8.0f);
        ImVec2 fav_max(fav_min.x + fav_sz, fav_min.y + fav_sz);
        ImGui::SetCursorScreenPos(fav_min);
        bool fav_click = ImGui::InvisibleButton("##fav_btn", ImVec2(fav_sz, fav_sz));
        bool fav_hov = ImGui::IsItemHovered();
        float vis = is_fav ? 1.0f : t_hov;

        draw_list->AddCircleFilled(
            ImVec2(fav_min.x + fav_sz * 0.5f, fav_min.y + fav_sz * 0.5f),
            fav_sz * 0.5f,
            IM_COL32(12, 14, 22, static_cast<int>((fav_hov ? 235.0f : 195.0f) * vis)),
            20
        );
        draw_list->AddCircle(
            ImVec2(fav_min.x + fav_sz * 0.5f, fav_min.y + fav_sz * 0.5f),
            fav_sz * 0.5f,
            is_fav ? IM_COL32(244, 63, 94, static_cast<int>(180.0f * vis))
                   : IM_COL32(255, 255, 255, static_cast<int>(55.0f * vis)),
            20
        );
        ImVec2 fc(fav_min.x + fav_sz * 0.5f, fav_min.y + fav_sz * 0.5f);
        if (is_fav) {
            icons::DrawHeartFilled(draw_list, fc, 14.0f, IM_COL32(244, 63, 94, static_cast<int>(255.0f * vis)));
        } else {
            icons::DrawHeartOutline(draw_list, fc, 14.0f, IM_COL32(235, 240, 250, static_cast<int>(240.0f * vis)));
        }
        if (fav_hov) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            ImGui::SetTooltip(is_fav ? "Quitar de Favoritos" : "Guardar en Favoritos");
        }
        if (fav_click && callbacks.on_toggle_favorite) {
            callbacks.on_toggle_favorite(item);
            sub_action_clicked = true;
        }
    }

    // 2. Botón Aplicar directo en 1 clic (o spinner si está aplicando) en esquina superior derecha
    if (is_applying || t_hov > 0.02f) {
        const char* app_lbl = is_applying ? "Aplicando…" : "Aplicar";
        ImVec2 app_tsz;
        {
            FontScope fs(fonts().semibold, theme::kFontCaption);
            app_tsz = ImGui::CalcTextSize(app_lbl);
        }
        float pill_h = 26.0f;
        float pill_w = 13.0f + 6.0f + app_tsz.x + 18.0f;
        ImVec2 qa_min(thumb_p1.x - pill_w - 8.0f, thumb_p0.y + 8.0f);
        ImVec2 qa_max(thumb_p1.x - 8.0f, qa_min.y + pill_h);
        ImGui::SetCursorScreenPos(qa_min);
        bool qa_click = ImGui::InvisibleButton("##qa_apply", ImVec2(pill_w, pill_h));
        bool qa_hov = ImGui::IsItemHovered();
        float vis = is_applying ? 1.0f : t_hov;

        ImU32 qa_bg = is_applying
            ? IM_COL32(34, 160, 94, 235)
            : (qa_hov ? IM_COL32(124, 131, 255, static_cast<int>(240.0f * vis))
                      : IM_COL32(14, 17, 26, static_cast<int>(215.0f * vis)));
        draw_list->AddRectFilled(qa_min, qa_max, qa_bg, pill_h * 0.5f);
        draw_list->AddRect(qa_min, qa_max, IM_COL32(255, 255, 255, static_cast<int>(65.0f * vis)), pill_h * 0.5f);

        float cy = (qa_min.y + qa_max.y) * 0.5f;
        ImVec2 ic(qa_min.x + 14.0f, cy);
        if (is_applying) {
            theme::mark_animating();
            float ang = static_cast<float>(ImGui::GetTime()) * 7.5f;
            draw_list->PathArcTo(ic, 5.5f, ang, ang + 4.3f, 14);
            draw_list->PathStroke(IM_COL32(255, 255, 255, 255), 0, 1.9f);
        } else {
            icons::DrawDesktop(draw_list, ic, 12.5f, IM_COL32(255, 255, 255, static_cast<int>(245.0f * vis)));
        }
        {
            FontScope fs(fonts().semibold, theme::kFontCaption);
            draw_list->AddText(
                ImVec2(qa_min.x + 25.0f, std::round(cy - app_tsz.y * 0.5f)),
                IM_COL32(255, 255, 255, static_cast<int>(250.0f * vis)),
                app_lbl
            );
        }
        if (qa_hov && !is_applying) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            ImGui::SetTooltip("Aplicar directamente al escritorio en 1 clic");
        }
        if (qa_click && !is_applying && callbacks.on_quick_apply) {
            callbacks.on_quick_apply(item);
            sub_action_clicked = true;
        }
    }

    ImGui::SetCursorScreenPos(saved_cursor);

    // --- Badges inferiores sobre la miniatura ---
    const std::string fallback_res = item.cached_res_label.empty()
        ? (std::to_string(item.width) + "x" + std::to_string(item.height))
        : std::string{};
    const char* res_cstr = item.cached_res_label.empty() ? fallback_res.c_str() : item.cached_res_label.c_str();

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

    // --- Pie de tarjeta con paleta de puntos de color ---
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

    // Mini puntos de la paleta dominante en esquina inferior derecha de la tarjeta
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

    draw_list->AddRect(p0, p1, border_col, theme::kRadius, 0, card_hovered_raw ? 1.5f : 1.0f);

    if (card_clicked && !sub_action_clicked && callbacks.on_item_click) {
        callbacks.on_item_click(item, item_index);
    }

    ImGui::PopID();
    ImGui::PopID();
}

void GridView::render_skeleton_card(size_t index, float card_w, float thumb_h) {
    float footer_h = 48.0f;
    float card_h = thumb_h + footer_h;
    ImVec2 p0 = ImGui::GetCursorScreenPos();
    ImVec2 p1 = ImVec2(p0.x + card_w, p0.y + card_h);

    ImDrawList* dl = ImGui::GetWindowDrawList();

    dl->AddRectFilled(p0, p1, theme::kSurface, theme::kRadius);

    float t = static_cast<float>(ImGui::GetTime());
    float phase = t * 3.6f - static_cast<float>(index) * 0.22f;
    float s1 = std::sin(phase);
    float s2 = std::sin(phase * 2.0f);
    float pulse = std::max(0.0f, s1 * 0.7f + s2 * 0.3f);
    pulse = pulse * pulse;

    int alpha = static_cast<int>(18.0f + 36.0f * pulse);
    ImVec2 thumb_p1 = ImVec2(p0.x + card_w, p0.y + thumb_h);
    dl->AddRectFilled(p0, thumb_p1, IM_COL32(135, 140, 150, alpha), theme::kRadius, ImDrawFlags_RoundCornersTop);

    int border_a = static_cast<int>(10.0f + 20.0f * pulse);
    dl->AddRect(p0, thumb_p1, IM_COL32(160, 165, 180, border_a), theme::kRadius, ImDrawFlags_RoundCornersTop, 1.0f);

    float f_alpha = 14.0f + 22.0f * pulse;
    dl->AddRectFilled(ImVec2(p0.x + 10.0f, thumb_p1.y + 10.0f),
                      ImVec2(p0.x + card_w * 0.45f, thumb_p1.y + 20.0f),
                      IM_COL32(135, 140, 150, static_cast<int>(f_alpha)), 4.0f);
    dl->AddRectFilled(ImVec2(p0.x + 10.0f, thumb_p1.y + 26.0f),
                      ImVec2(p0.x + card_w * 0.28f, thumb_p1.y + 34.0f),
                      IM_COL32(135, 140, 150, static_cast<int>(f_alpha * 0.65f)), 3.0f);

    dl->AddRect(p0, p1, theme::kBorder, theme::kRadius);

    ImGui::Dummy(ImVec2(card_w, card_h));
}

} // namespace wallpaper
