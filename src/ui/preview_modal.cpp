#include "ui/preview_modal.hpp"
#include "ui/theme.hpp"
#include "ui/ui_icons.hpp"
#include "app/config.hpp"
#include "app/platform.hpp"
#include "app/thread_pool.hpp"
#include "core/color_math.hpp"
#include "core/library_manager.hpp"
#include "core/texture_cache.hpp"
#include "core/wallpaper_setter.hpp"
#include "net/wallhaven_provider.hpp"

#include <GLFW/glfw3.h>
#include <imgui.h>
#include <algorithm>
#include <cstdio>
#include <iomanip>
#include <sstream>

namespace wallpaper {

namespace {

using theme::FontScope;
using theme::fonts;

std::string format_size(uint64_t bytes) {
    if (bytes == 0) return "Desconocido";
    std::ostringstream ss;
    ss << std::fixed << std::setprecision(1);
    if (bytes >= 1024 * 1024) {
        ss << (static_cast<double>(bytes) / (1024.0 * 1024.0)) << " MB";
    } else if (bytes >= 1024) {
        ss << (static_cast<double>(bytes) / 1024.0) << " KB";
    } else {
        ss << bytes << " B";
    }
    return ss.str();
}

bool DrawNavArrowOverlay(ImDrawList* dl, const char* id, ImVec2 center, bool is_left, float alpha_mul) {
    float r = 20.0f;
    ImVec2 bmin(center.x - r, center.y - r);
    ImVec2 bmax(center.x + r, center.y + r);
    ImGui::SetCursorScreenPos(bmin);
    bool clicked = ImGui::InvisibleButton(id, ImVec2(r * 2.0f, r * 2.0f));
    bool hov = ImGui::IsItemHovered();
    float a = std::clamp(alpha_mul * (hov ? 1.0f : 0.82f), 0.0f, 1.0f);
    if (a > 0.02f) {
        dl->AddCircleFilled(center, r, IM_COL32(12, 15, 24, static_cast<int>(225.0f * a)), 24);
        dl->AddCircle(center, r, hov ? theme::kAccentRing : IM_COL32(255, 255, 255, static_cast<int>(65.0f * a)), 24, 1.4f);
        ImU32 ic = hov ? IM_COL32(255, 255, 255, 255) : IM_COL32(220, 228, 245, static_cast<int>(240.0f * a));
        if (is_left) icons::DrawChevronLeft(dl, center, 16.0f, ic);
        else icons::DrawChevronRight(dl, center, 16.0f, ic);
    }
    if (hov) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        ImGui::SetTooltip(is_left ? "Fondo anterior (←)" : "Siguiente fondo (→)");
    }
    return clicked;
}

} // namespace

PreviewModal::PreviewModal()
    : action_state_(std::make_shared<ActionState>()) {}

bool PreviewModal::is_busy() const noexcept {
    return action_state_ && action_state_->in_progress.load(std::memory_order_relaxed);
}

void PreviewModal::open(const WallpaperItem& item,
                        std::shared_ptr<const std::vector<WallpaperItem>> gallery_items,
                        size_t index,
                        std::shared_ptr<WallhavenProvider> provider,
                        std::shared_ptr<ThreadPool> api_pool) {
    gallery_ = std::move(gallery_items);
    provider_ = std::move(provider);
    api_pool_ = std::move(api_pool);

    if (gallery_ && index < gallery_->size()) {
        current_index_ = index;
        item_ = (*gallery_)[index];
    } else {
        current_index_ = 0;
        item_ = item;
    }

    is_open_ = true;
    request_open_ = true;
    just_opened_ = true;
    is_fullscreen_ = false;
    is_fullscreen_just_opened_ = false;

    action_state_ = std::make_shared<ActionState>();
    action_state_->item_id = item_.id;

    sync_enriched_details();
    request_details_if_needed();
}

void PreviewModal::select_item_at(size_t new_index, TextureCache* texture_cache) {
    if (!gallery_ || new_index >= gallery_->size()) return;
    current_index_ = new_index;
    item_ = (*gallery_)[new_index];

    if (texture_cache) {
        texture_cache->evict_full_previews_except(item_.id + "_full");
    }

    action_state_ = std::make_shared<ActionState>();
    action_state_->item_id = item_.id;

    sync_enriched_details();
    request_details_if_needed();
}

void PreviewModal::sync_enriched_details() {
    std::lock_guard<std::mutex> lock(details_mutex_);
    auto it = details_cache_.find(item_.id);
    if (it == details_cache_.end()) return;
    const auto& det = it->second;
    if (!det.tags.empty()) item_.tags = det.tags;
    if (!det.colors.empty() && item_.colors.empty()) item_.colors = det.colors;
    if (!det.uploader.empty()) item_.uploader = det.uploader;
    if (!det.web_url.empty()) item_.web_url = det.web_url;
    if (!det.original_source_url.empty()) item_.original_source_url = det.original_source_url;
    if (det.views > 0) item_.views = det.views;
    if (det.favorites_count > 0) item_.favorites_count = det.favorites_count;
}

void PreviewModal::request_details_if_needed() {
    if (item_.id.empty() || (!item_.tags.empty() && !item_.uploader.empty())) return;
    if (item_.source == "local") return;
    if (!provider_ || !api_pool_) return;

    {
        std::lock_guard<std::mutex> lock(details_mutex_);
        if (details_cache_.find(item_.id) != details_cache_.end() ||
            details_in_flight_.find(item_.id) != details_in_flight_.end()) {
            return;
        }
        details_in_flight_.insert(item_.id);
    }

    std::string target_id = item_.id;
    auto prov = provider_;
    api_pool_->enqueue_priority(TaskPriority::High, true, [this, target_id, prov]() {
        auto det_opt = prov->get_details(target_id);
        {
            std::lock_guard<std::mutex> lock(details_mutex_);
            details_in_flight_.erase(target_id);
            if (det_opt.has_value()) {
                details_cache_[target_id] = *det_opt;
            }
        }
        if (det_opt.has_value()) {
            LibraryManager::instance().update_favorite_metadata(*det_opt);
        }
        glfwPostEmptyEvent();
    });
}

void PreviewModal::close(TextureCache* texture_cache) {
    is_open_ = false;
    request_open_ = false;
    just_opened_ = false;
    is_fullscreen_ = false;
    is_fullscreen_just_opened_ = false;

    if (texture_cache) {
        texture_cache->evict_full_previews_except();
    }
}

void PreviewModal::render(
    TextureCache& texture_cache,
    WallpaperSetter& wallpaper_setter,
    ThreadPool& thread_pool,
    const ModalCallbacks& callbacks
) {
    if (!is_open_) {
        return;
    }

    sync_enriched_details();

    if (is_fullscreen_) {
        render_fullscreen_overlay(texture_cache, wallpaper_setter);
        return;
    }

    if (request_open_) {
        ImGui::OpenPopup("Detalle del Fondo de Pantalla");
        request_open_ = false;
    }

    ImVec2 viewport_sz = ImGui::GetMainViewport()->WorkSize;
    ImVec2 center = ImGui::GetMainViewport()->GetCenter();
    float modal_w = std::clamp(viewport_sz.x * 0.90f, 520.0f, 980.0f);
    ImGui::SetNextWindowPos(center, ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSizeConstraints(ImVec2(modal_w, 0.0f), ImVec2(modal_w, viewport_sz.y * 0.94f));

    if (ImGui::BeginPopupModal("Detalle del Fondo de Pantalla", &is_open_, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_AlwaysAutoResize)) {
        if (!is_open_) {
            close(&texture_cache);
            ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
            return;
        }

        const bool has_prev = gallery_ && current_index_ > 0;
        const bool has_next = gallery_ && (current_index_ + 1 < gallery_->size());

        // Atajos de teclado ergonómicos dentro del visor
        if (!ImGui::GetIO().WantTextInput) {
            if (ImGui::IsKeyPressed(ImGuiKey_Escape)) {
                close(&texture_cache);
                ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
                return;
            }
            if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow) && has_prev) {
                select_item_at(current_index_ - 1, &texture_cache);
            }
            if (ImGui::IsKeyPressed(ImGuiKey_RightArrow) && has_next) {
                select_item_at(current_index_ + 1, &texture_cache);
            }
            if (ImGui::IsKeyPressed(ImGuiKey_F, false)) {
                is_fullscreen_ = true;
                is_fullscreen_just_opened_ = true;
                ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
                return;
            }
            if (ImGui::IsKeyPressed(ImGuiKey_L, false) && callbacks.on_toggle_favorite) {
                callbacks.on_toggle_favorite(item_);
            }
        }

        // Cerrar al hacer clic fuera del modal
        if (just_opened_) {
            just_opened_ = false;
        } else if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            ImVec2 mpos = ImGui::GetIO().MousePos;
            ImVec2 wmin = ImGui::GetWindowPos();
            ImVec2 wmax = ImVec2(wmin.x + ImGui::GetWindowSize().x, wmin.y + ImGui::GetWindowSize().y);
            if (mpos.x < wmin.x || mpos.x > wmax.x || mpos.y < wmin.y || mpos.y > wmax.y) {
                close(&texture_cache);
                ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
                return;
            }
        }

        ImVec2 content_avail = ImGui::GetContentRegionAvail();

        std::string full_key = item_.id + "_full";
        texture_cache.evict_full_previews_except(full_key);

        TextureInfo full_tex = texture_cache.get_texture(full_key);
        TextureInfo thumb_tex = texture_cache.get_texture(item_.id);

        if (!full_tex.loaded && !full_tex.failed && !texture_cache.is_loading(full_key)) {
            std::filesystem::path local_candidate = !item_.local_path.empty()
                ? std::filesystem::path(item_.local_path)
                : wallpaper_setter.build_filename(item_, Config::instance().wallpaper_dir);
            if (!item_.full_url.empty() || !item_.local_path.empty()) {
                texture_cache.request_texture(full_key, item_.full_url, local_candidate);
            }
        }
        if (!thumb_tex.loaded && !thumb_tex.failed && !texture_cache.is_loading(item_.id)) {
            if (!item_.preview_url.empty() || !item_.local_path.empty()) {
                texture_cache.request_texture(item_.id, item_.preview_url, item_.local_path);
            }
        }

        bool is_full_res = (full_tex.loaded && full_tex.texture_id != 0);
        TextureInfo active_tex = is_full_res ? full_tex : thumb_tex;

        float max_preview_w = content_avail.x;
        float max_preview_h = std::clamp(viewport_sz.y * 0.48f, 220.0f, 450.0f);
        float aspect = 16.0f / 9.0f;
        if (item_.width > 0 && item_.height > 0) {
            aspect = static_cast<float>(item_.width) / static_cast<float>(item_.height);
        }

        float preview_w = max_preview_w;
        float preview_h = preview_w / aspect;
        if (preview_h > max_preview_h) {
            preview_h = max_preview_h;
            preview_w = preview_h * aspect;
        }

        float offset_x = (content_avail.x - preview_w) * 0.5f;
        if (offset_x > 0.0f) {
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + offset_x);
        }

        ImVec2 p0 = ImGui::GetCursorScreenPos();
        ImVec2 p1 = ImVec2(p0.x + preview_w, p0.y + preview_h);
        ImDrawList* draw_list = ImGui::GetWindowDrawList();

        ImGui::SetNextItemAllowOverlap();
        if (active_tex.loaded && active_tex.texture_id != 0) {
            ImTextureRef tex_ref(static_cast<ImTextureID>(active_tex.texture_id));
            ImGui::Image(tex_ref, ImVec2(preview_w, preview_h));
        } else {
            draw_list->AddRectFilled(p0, p1, IM_COL32(28, 30, 40, 255), 8.0f);
            draw_list->AddRect(p0, p1, IM_COL32(50, 54, 72, 255), 8.0f);
            const char* loading_text = "Cargando vista previa en alta definición...";
            ImVec2 text_size = ImGui::CalcTextSize(loading_text);
            draw_list->AddText(
                ImVec2(p0.x + (preview_w - text_size.x) * 0.5f, p0.y + (preview_h - text_size.y) * 0.5f),
                IM_COL32(160, 165, 185, 255),
                loading_text
            );
            ImGui::Dummy(ImVec2(preview_w, preview_h));
        }

        bool img_hovered = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenOverlappedByItem);
        bool img_clicked = ImGui::IsItemClicked(ImGuiMouseButton_Left);
        ImVec2 after_img_cursor = ImGui::GetCursorScreenPos();

        // Botones flotantes < y > sobre los laterales para navegar sin cerrar el visor
        bool nav_clicked = false;
        float nav_vis = theme::Animate(ImGui::GetID("##nav_alpha"), img_hovered ? 1.0f : 0.35f, 14.0f);
        if (has_prev) {
            if (DrawNavArrowOverlay(draw_list, "##PrevWall", ImVec2(p0.x + 28.0f, (p0.y + p1.y) * 0.5f), true, nav_vis)) {
                select_item_at(current_index_ - 1, &texture_cache);
                nav_clicked = true;
            }
        }
        if (has_next) {
            if (DrawNavArrowOverlay(draw_list, "##NextWall", ImVec2(p1.x - 28.0f, (p0.y + p1.y) * 0.5f), false, nav_vis)) {
                select_item_at(current_index_ + 1, &texture_cache);
                nav_clicked = true;
            }
        }

        ImGui::SetCursorScreenPos(after_img_cursor);

        if (img_hovered && !nav_clicked) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            const char* fs_hint = "Clic para Pantalla Completa (F)";
            ImVec2 fs_sz = ImGui::CalcTextSize(fs_hint);
            float pill_w = fs_sz.x + 36.0f;
            float pill_h = 30.0f;
            ImVec2 pill_min(p0.x + (preview_w - pill_w) * 0.5f, p1.y - pill_h - 12.0f);
            ImVec2 pill_max(pill_min.x + pill_w, pill_min.y + pill_h);

            draw_list->AddRectFilled(pill_min, pill_max, IM_COL32(12, 16, 26, 225), pill_h * 0.5f);
            draw_list->AddRect(pill_min, pill_max, IM_COL32(255, 255, 255, 70), pill_h * 0.5f, 0, 1.2f);
            icons::DrawFullscreen(draw_list, ImVec2(pill_min.x + 16.0f, pill_min.y + pill_h * 0.5f), 13.0f, IM_COL32(255, 255, 255, 240));
            draw_list->AddText(ImVec2(pill_min.x + 27.0f, pill_min.y + (pill_h - fs_sz.y) * 0.5f), IM_COL32(255, 255, 255, 245), fs_hint);
        }

        if (img_clicked && !nav_clicked) {
            is_fullscreen_ = true;
            is_fullscreen_just_opened_ = true;
            ImGui::CloseCurrentPopup();
        }

        // Badge superior izquierdo: posición en la galería (ej. 4 / 48)
        if (gallery_ && gallery_->size() > 1) {
            char pos_buf[32];
            std::snprintf(pos_buf, sizeof(pos_buf), "%zu / %zu", current_index_ + 1, gallery_->size());
            FontScope fs(fonts().semibold, theme::kFontCaption);
            ImVec2 psz = ImGui::CalcTextSize(pos_buf);
            ImVec2 c_min(p0.x + 12.0f, p0.y + 12.0f);
            ImVec2 c_max(c_min.x + psz.x + 18.0f, c_min.y + psz.y + 10.0f);
            draw_list->AddRectFilled(c_min, c_max, IM_COL32(12, 14, 20, 220), (c_max.y - c_min.y) * 0.5f);
            draw_list->AddRect(c_min, c_max, IM_COL32(255, 255, 255, 35), (c_max.y - c_min.y) * 0.5f);
            draw_list->AddText(ImVec2(c_min.x + 9.0f, c_min.y + 5.0f), theme::kText, pos_buf);
        }

        // Badge superior derecho: estado HD
        if (active_tex.loaded && active_tex.texture_id != 0) {
            const char* badge_str = is_full_res ? "HD Original" : "Cargando HD…";
            FontScope fs(fonts().semibold, theme::kFontCaption);
            ImVec2 b_sz = ImGui::CalcTextSize(badge_str);
            float pad_x = 10.0f, pad_y = 5.0f;
            ImVec2 b_min(p1.x - b_sz.x - pad_x * 2.0f - 12.0f, p0.y + 12.0f);
            ImVec2 b_max(p1.x - 12.0f, p0.y + 12.0f + b_sz.y + pad_y * 2.0f);
            float b_h = b_max.y - b_min.y;
            draw_list->AddRectFilled(b_min, b_max, IM_COL32(12, 14, 20, 225), b_h * 0.5f);
            draw_list->AddRect(b_min, b_max, IM_COL32(255, 255, 255, 35), b_h * 0.5f);
            ImU32 badge_color = is_full_res ? IM_COL32(72, 187, 120, 255) : IM_COL32(236, 201, 75, 255);
            draw_list->AddText(ImVec2(b_min.x + pad_x, b_min.y + pad_y), badge_color, badge_str);
        }

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        // --- 2. Metadatos compactos + Paleta interactiva + Autor clicable ---
        if (ImGui::BeginTable("##ModalMetaTbl", modal_w < 680.0f ? 1 : 2, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_NoSavedSettings)) {
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);

            ImGui::TextColored(ImVec4(0.49f, 0.52f, 1.0f, 1.0f), "ID:");
            ImGui::SameLine();
            ImGui::Text("#%s", item_.id.c_str());

            if (!item_.uploader.empty()) {
                ImGui::SameLine(0.0f, 12.0f);
                std::string up_lbl = "@" + item_.uploader;
                ImGui::PushStyleColor(ImGuiCol_Button, theme::v4(theme::kSurface2));
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, theme::v4(theme::kAccentSoft));
                ImGui::PushStyleColor(ImGuiCol_Text, theme::v4(theme::kAccentHover));
                if (ImGui::SmallButton(up_lbl.c_str()) && callbacks.on_uploader_click) {
                    std::string up = item_.uploader;
                    close(&texture_cache);
                    ImGui::CloseCurrentPopup();
                    callbacks.on_uploader_click(up);
                    ImGui::PopStyleColor(3);
                    ImGui::EndTable();
                    ImGui::EndPopup();
                    return;
                }
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("Ver más fondos subidos por @%s", item_.uploader.c_str());
                ImGui::PopStyleColor(3);
            }

            ImGui::TextColored(ImVec4(0.49f, 0.52f, 1.0f, 1.0f), "Resolución:");
            ImGui::SameLine();
            ImGui::Text("%dx%d (%s)  ·  %s",
                        item_.width, item_.height,
                        !item_.cached_ratio_label.empty() ? item_.cached_ratio_label.c_str() : (item_.aspect_ratio.empty() ? "Libre" : item_.aspect_ratio.c_str()),
                        !item_.cached_size_label.empty() ? item_.cached_size_label.c_str() : format_size(item_.file_size).c_str());

            if (modal_w >= 680.0f) {
                ImGui::TableSetColumnIndex(1);
            }

            if (item_.views > 0 || item_.favorites_count > 0) {
                ImGui::TextColored(ImVec4(0.49f, 0.52f, 1.0f, 1.0f), "Comunidad:");
                ImGui::SameLine();
                ImGui::Text("%d visitas  ·  %d favoritos", item_.views, item_.favorites_count);
            } else {
                ImGui::TextColored(ImVec4(0.49f, 0.52f, 1.0f, 1.0f), "Formato:");
                ImGui::SameLine();
                ImGui::Text("%s", item_.file_type.empty() ? "image/jpeg" : item_.file_type.c_str());
            }

            // Muestras clicables de los 5 colores de la paleta real del fondo
            if (!item_.colors.empty()) {
                ImGui::TextColored(ImVec4(0.49f, 0.52f, 1.0f, 1.0f), "Paleta:");
                ImGui::SameLine(0.0f, 8.0f);
                for (size_t ci = 0; ci < item_.colors.size() && ci < 6; ++ci) {
                    auto rgb = color::parse_hex(item_.colors[ci]);
                    if (!rgb) continue;
                    if (ci > 0) ImGui::SameLine(0.0f, 6.0f);
                    ImGui::PushID(static_cast<int>(ci));
                    float sw = 20.0f;
                    bool sw_click = ImGui::InvisibleButton("##pal_sw", ImVec2(sw, sw));
                    bool sw_hov = ImGui::IsItemHovered();
                    ImVec2 smin = ImGui::GetItemRectMin();
                    ImVec2 sc(smin.x + sw * 0.5f, smin.y + sw * 0.5f);
                    ImU32 cu = IM_COL32(static_cast<int>(rgb->r), static_cast<int>(rgb->g), static_cast<int>(rgb->b), 255);
                    draw_list->AddCircleFilled(sc, sw * 0.5f - 1.0f, cu, 20);
                    draw_list->AddCircle(sc, sw * 0.5f, sw_hov ? IM_COL32(255, 255, 255, 240) : IM_COL32(255, 255, 255, 55), 20, sw_hov ? 1.8f : 1.0f);
                    if (sw_hov) {
                        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                        ImGui::SetTooltip("%s — Clic para filtrar por este color", item_.colors[ci].c_str());
                    }
                    if (sw_click && callbacks.on_color_click) {
                        std::string hex_clean = item_.colors[ci];
                        if (!hex_clean.empty() && hex_clean[0] == '#') hex_clean.erase(hex_clean.begin());
                        close(&texture_cache);
                        ImGui::CloseCurrentPopup();
                        callbacks.on_color_click(hex_clean);
                        ImGui::PopID();
                        ImGui::EndTable();
                        ImGui::EndPopup();
                        return;
                    }
                    ImGui::PopID();
                }
            }

            ImGui::EndTable();
        }

        // --- Etiquetas interactivas con salto de línea responsivo ---
        if (!item_.tags.empty()) {
            ImGui::Spacing();
            float max_x = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
            ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 10.0f);
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(9.0f, 3.0f));
            size_t limit = std::min<size_t>(item_.tags.size(), 14);
            for (size_t i = 0; i < limit; ++i) {
                std::string tag_label = "#" + item_.tags[i];
                ImGui::PushID(static_cast<int>(i));
                ImGui::PushStyleColor(ImGuiCol_Button, theme::v4(theme::kSurface2));
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, theme::v4(theme::kAccentSoft));
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.68f, 0.78f, 1.0f, 1.0f));

                float btn_est_w = ImGui::CalcTextSize(tag_label.c_str()).x + 20.0f;
                if (i > 0 && (ImGui::GetItemRectMax().x + 6.0f + btn_est_w < max_x)) {
                    ImGui::SameLine(0.0f, 6.0f);
                }

                bool left_click = ImGui::Button(tag_label.c_str());
                bool right_click = ImGui::IsItemClicked(ImGuiMouseButton_Right);
                if (ImGui::IsItemHovered()) {
                    ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                    ImGui::SetTooltip("Clic: buscar #%s\nClic derecho: excluir -%s", item_.tags[i].c_str(), item_.tags[i].c_str());
                }
                ImGui::PopStyleColor(3);
                ImGui::PopID();

                if ((left_click || right_click) && callbacks.on_tag_click) {
                    std::string chosen_tag = item_.tags[i];
                    close(&texture_cache);
                    ImGui::CloseCurrentPopup();
                    callbacks.on_tag_click(chosen_tag, right_click);
                    ImGui::PopStyleVar(2);
                    ImGui::EndPopup();
                    return;
                }
            }
            ImGui::PopStyleVar(2);
        }

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        // --- 3. Barra de progreso ---
        auto state = action_state_;
        bool busy = state && state->in_progress.load(std::memory_order_relaxed);
        if (busy) {
            float prog = state->progress.load(std::memory_order_relaxed);
            std::string st = state->get_status();
            ImGui::ProgressBar(prog, ImVec2(-1, 22), st.c_str());
            ImGui::Spacing();
        }

        // --- 4. Barra de acciones ergonómica y responsiva ---
        const bool is_fav = LibraryManager::instance().is_favorite(item_.id);
        const bool can_similar = (item_.source == "wallhaven" || item_.source.empty()) && !item_.id.empty();
        const float btn_h = 40.0f;
        const float gap_b = 10.0f;

        float w_fav = 128.0f;
        float w_sim = can_similar ? 132.0f : 0.0f;
        float w_save = 156.0f;
        float w_apply = 192.0f;
        float w_web = can_similar ? 44.0f : 0.0f;

        float total_w = w_fav + w_save + w_apply + gap_b * 2.0f
                      + (can_similar ? (w_sim + w_web + gap_b * 2.0f) : 0.0f);
        float avail_w = ImGui::GetContentRegionAvail().x;
        bool compact_btns = (total_w > avail_w);
        if (!compact_btns) {
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (avail_w - total_w) * 0.5f);
        }

        // Botón Favorito (♥)
        if (theme::Button("##btn_fav", is_fav ? icons::DrawHeartFilled : icons::DrawHeartOutline,
                          is_fav ? "Favorito" : "Guardar ♥", ImVec2(compact_btns ? 116.0f : w_fav, btn_h),
                          is_fav ? theme::ButtonKind::Primary : theme::ButtonKind::Secondary)) {
            if (callbacks.on_toggle_favorite) callbacks.on_toggle_favorite(item_);
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Añadir o quitar de tu pestaña Favoritos (Tecla L)");

        if (can_similar) {
            ImGui::SameLine(0.0f, gap_b);
            if (theme::Button("##btn_sim", icons::DrawSimilar, "Similares", ImVec2(compact_btns ? 118.0f : w_sim, btn_h),
                              theme::ButtonKind::Secondary)) {
                WallpaperItem sim_target = item_;
                close(&texture_cache);
                ImGui::CloseCurrentPopup();
                if (callbacks.on_find_similar) callbacks.on_find_similar(sim_target);
                ImGui::EndPopup();
                return;
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Buscar fondos visual y temáticamente parecidos en Wallhaven");
        }

        if (compact_btns) {
            ImGui::Dummy(ImVec2(0.0f, 4.0f));
        } else {
            ImGui::SameLine(0.0f, gap_b);
        }

        DesktopEnvironment active_de = wallpaper_setter.get_desktop_environment();

        // Botón Guardar en Carpeta (o atajo S)
        bool trig_save = theme::Button("##btn_save", icons::DrawDownload, "Guardar", ImVec2(w_save, btn_h),
                                       theme::ButtonKind::Secondary, !busy);
        if (!ImGui::GetIO().WantTextInput && !busy && ImGui::IsKeyPressed(ImGuiKey_S, false)) {
            trig_save = true;
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Guardar archivo original en tu carpeta de fondos (Tecla S)");

        if (trig_save) {
            state->in_progress.store(true);
            state->progress.store(0.0f);
            state->set_status("Guardando fondo original...");

            WallpaperItem target_item = item_;
            std::filesystem::path dest_dir = Config::instance().wallpaper_dir;
            std::string custom_cmd = wallpaper_setter.get_custom_command();
            auto toast_fn = callbacks.toast_cb;

            thread_pool.enqueue_priority(TaskPriority::High, false, [state, target_item, dest_dir, active_de, custom_cmd, toast_fn]() {
                WallpaperSetter worker_setter(active_de);
                worker_setter.set_custom_command(custom_cmd);
                worker_setter.get_http_client().set_timeout(30);

                std::filesystem::path saved_file;
                bool ok = worker_setter.save_to_directory(
                    target_item,
                    dest_dir,
                    saved_file,
                    [state](size_t downloaded, size_t total) {
                        if (total > 0) {
                            state->progress.store(static_cast<float>(downloaded) / static_cast<float>(total), std::memory_order_relaxed);
                            glfwPostEmptyEvent();
                        }
                    }
                );

                state->in_progress.store(false);
                if (ok) {
                    state->set_status("¡Guardado correctamente!");
                    if (toast_fn) toast_fn("¡Fondo guardado en tu carpeta!", true);
                } else {
                    state->set_status("Error en la descarga.");
                    if (toast_fn) toast_fn("Error al descargar el fondo de pantalla.", false);
                }
                glfwPostEmptyEvent();
            });
        }

        ImGui::SameLine(0.0f, gap_b);

        // Botón Aplicar como Fondo (o atajo Enter)
        bool trig_apply = theme::Button("##btn_apply", icons::DrawDesktop, "Aplicar Fondo", ImVec2(w_apply, btn_h),
                                        theme::ButtonKind::Success, !busy);
        if (!ImGui::GetIO().WantTextInput && !busy &&
            (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false))) {
            trig_apply = true;
        }
        if (ImGui::IsItemHovered()) {
            const std::string& mon = Config::instance().target_monitor;
            ImGui::SetTooltip("Aplicar al escritorio%s (Tecla Enter)", mon.empty() ? "" : (" [" + mon + "]").c_str());
        }

        if (trig_apply) {
            state->in_progress.store(true);
            state->progress.store(0.0f);
            state->set_status("Aplicando fondo al escritorio...");

            WallpaperItem target_item = item_;
            std::filesystem::path dest_dir = Config::instance().wallpaper_dir;
            std::string custom_cmd = wallpaper_setter.get_custom_command();
            std::string target_mon = Config::instance().target_monitor;
            auto toast_fn = callbacks.toast_cb;

            thread_pool.enqueue_priority(TaskPriority::High, false, [state, target_item, dest_dir, active_de, custom_cmd, target_mon, toast_fn]() {
                WallpaperSetter worker_setter(active_de);
                worker_setter.set_custom_command(custom_cmd);
                worker_setter.get_http_client().set_timeout(30);

                auto res = worker_setter.download_and_set(
                    target_item,
                    dest_dir,
                    [state](size_t downloaded, size_t total) {
                        if (total > 0) {
                            state->progress.store(static_cast<float>(downloaded) / static_cast<float>(total), std::memory_order_relaxed);
                            glfwPostEmptyEvent();
                        }
                    },
                    target_mon
                );

                state->in_progress.store(false);
                if (res.success) {
                    state->set_status("¡Fondo aplicado!");
                    if (toast_fn) toast_fn("¡Fondo aplicado con éxito al escritorio!", true);
                } else {
                    state->set_status("Error: " + res.message);
                    if (toast_fn) toast_fn("Error al aplicar fondo: " + res.message, false);
                }
                glfwPostEmptyEvent();
            });
        }

        if (can_similar) {
            ImGui::SameLine(0.0f, gap_b);
            if (theme::Button("##btn_web", icons::DrawExternalLink, "", ImVec2(w_web, btn_h), theme::ButtonKind::Secondary)) {
                std::string url = item_.web_url.empty() ? ("https://wallhaven.cc/w/" + item_.id) : item_.web_url;
                platform::open_external(url);
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Abrir página original en Wallhaven");
        }

        ImGui::Dummy(ImVec2(0.0f, 4.0f));
        ImGui::EndPopup();
    }
}

void PreviewModal::render_fullscreen_overlay(TextureCache& texture_cache, WallpaperSetter& wallpaper_setter) {
    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->Pos);
    ImGui::SetNextWindowSize(vp->Size);

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.02f, 0.025f, 0.04f, 0.98f));

    ImGuiWindowFlags fs_flags =
        ImGuiWindowFlags_NoDecoration |
        ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoScrollbar |
        ImGuiWindowFlags_NoScrollWithMouse;

    if (ImGui::Begin("##FullscreenWallpaperPreview", &is_fullscreen_, fs_flags)) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImVec2 screen_sz = vp->Size;
        ImVec2 screen_pos = vp->Pos;

        std::string full_key = item_.id + "_full";
        TextureInfo full_tex = texture_cache.get_texture(full_key);
        TextureInfo thumb_tex = texture_cache.get_texture(item_.id);
        if (!full_tex.loaded && !full_tex.failed && !texture_cache.is_loading(full_key)) {
            std::filesystem::path local_cand = !item_.local_path.empty()
                ? std::filesystem::path(item_.local_path)
                : wallpaper_setter.build_filename(item_, Config::instance().wallpaper_dir);
            texture_cache.request_texture(full_key, item_.full_url, local_cand);
        }
        TextureInfo active_tex = (full_tex.loaded && full_tex.texture_id != 0) ? full_tex : thumb_tex;

        float aspect = 16.0f / 9.0f;
        if (item_.width > 0 && item_.height > 0) {
            aspect = static_cast<float>(item_.width) / static_cast<float>(item_.height);
        }

        float img_w = screen_sz.x;
        float img_h = img_w / aspect;
        if (img_h > screen_sz.y) {
            img_h = screen_sz.y;
            img_w = img_h * aspect;
        }

        float img_x = screen_pos.x + (screen_sz.x - img_w) * 0.5f;
        float img_y = screen_pos.y + (screen_sz.y - img_h) * 0.5f;

        if (active_tex.loaded && active_tex.texture_id != 0) {
            ImTextureRef tex_ref(static_cast<ImTextureID>(active_tex.texture_id));
            dl->AddImage(tex_ref, ImVec2(img_x, img_y), ImVec2(img_x + img_w, img_y + img_h));
        } else {
            const char* loading_txt = "Cargando imagen en resolución completa...";
            ImVec2 txt_sz = ImGui::CalcTextSize(loading_txt);
            dl->AddText(
                ImVec2(screen_pos.x + (screen_sz.x - txt_sz.x) * 0.5f, screen_pos.y + (screen_sz.y - txt_sz.y) * 0.5f),
                IM_COL32(180, 190, 210, 255),
                loading_txt
            );
        }

        const bool has_prev = gallery_ && current_index_ > 0;
        const bool has_next = gallery_ && (current_index_ + 1 < gallery_->size());
        bool nav_used = false;

        if (has_prev) {
            if (DrawNavArrowOverlay(dl, "##FsPrev", ImVec2(screen_pos.x + 34.0f, screen_pos.y + screen_sz.y * 0.5f), true, 0.85f)) {
                select_item_at(current_index_ - 1, &texture_cache);
                nav_used = true;
            }
        }
        if (has_next) {
            if (DrawNavArrowOverlay(dl, "##FsNext", ImVec2(screen_pos.x + screen_sz.x - 34.0f, screen_pos.y + screen_sz.y * 0.5f), false, 0.85f)) {
                select_item_at(current_index_ + 1, &texture_cache);
                nav_used = true;
            }
        }

        const char* hint_txt = "← / → cambiar fondo  ·  Clic o Esc para volver";
        ImVec2 hint_sz;
        {
            FontScope fs(fonts().medium, theme::kFontSmall + 0.5f);
            hint_sz = ImGui::CalcTextSize(hint_txt);
        }
        float pad_x = 18.0f, pad_y = 8.0f, icon_sz = 14.0f;
        float pill_w = hint_sz.x + icon_sz + 10.0f + pad_x * 2.0f;
        float pill_h = hint_sz.y + pad_y * 2.0f;
        ImVec2 pill_min(screen_pos.x + (screen_sz.x - pill_w) * 0.5f, screen_pos.y + 22.0f);
        ImVec2 pill_max(pill_min.x + pill_w, pill_min.y + pill_h);

        dl->AddRectFilled(pill_min, pill_max, IM_COL32(10, 12, 20, 220), pill_h * 0.5f);
        dl->AddRect(pill_min, pill_max, IM_COL32(255, 255, 255, 45), pill_h * 0.5f, 0, 1.2f);
        icons::DrawFullscreen(dl, ImVec2(pill_min.x + pad_x + icon_sz * 0.5f, pill_min.y + pill_h * 0.5f), icon_sz, IM_COL32(220, 230, 250, 230));
        {
            FontScope fs(fonts().medium, theme::kFontSmall + 0.5f);
            dl->AddText(ImVec2(pill_min.x + pad_x + icon_sz + 10.0f, pill_min.y + pad_y), IM_COL32(220, 230, 250, 235), hint_txt);
        }

        if (is_fullscreen_just_opened_) {
            is_fullscreen_just_opened_ = false;
        } else {
            if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow) && has_prev) {
                select_item_at(current_index_ - 1, &texture_cache);
                nav_used = true;
            } else if (ImGui::IsKeyPressed(ImGuiKey_RightArrow) && has_next) {
                select_item_at(current_index_ + 1, &texture_cache);
                nav_used = true;
            }

            bool mouse_clicked = !nav_used && (
                ImGui::IsMouseClicked(ImGuiMouseButton_Left) ||
                ImGui::IsMouseClicked(ImGuiMouseButton_Right) ||
                ImGui::IsMouseClicked(ImGuiMouseButton_Middle)
            );

            bool exit_key = ImGui::IsKeyPressed(ImGuiKey_Escape, false) ||
                            ImGui::IsKeyPressed(ImGuiKey_F, false) ||
                            ImGui::IsKeyPressed(ImGuiKey_Space, false) ||
                            ImGui::IsKeyPressed(ImGuiKey_Enter, false);

            if (mouse_clicked || exit_key) {
                is_fullscreen_ = false;
                request_open_ = true;
            }
        }
    }
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
}

} // namespace wallpaper
