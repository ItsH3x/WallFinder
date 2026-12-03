#include "ui/ui_manager.hpp"
#include "ui/theme.hpp"
#include "ui/ui_icons.hpp"
#include "app/config.hpp"
#include "app/platform.hpp"
#include "core/color_math.hpp"
#include "net/wallhaven_provider.hpp"
#include "net/version_checker.hpp"
#include "stb_image.h"

#include <imgui.h>
#include <backends/imgui_impl_glfw.h>
#include <backends/imgui_impl_opengl3.h>

#include <algorithm>
#include <cfloat>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <random>
#include <sstream>
#include <unordered_map>

namespace wallpaper {

namespace {

namespace fs = std::filesystem;
using theme::FontScope;
using theme::fonts;

void glfw_error_callback(int error, const char* description) {
#ifdef GLFW_FEATURE_UNAVAILABLE
    if (error == GLFW_FEATURE_UNAVAILABLE) return;
#else
    if (error == 65548) return;
#endif
    std::cerr << "[GLFW Error " << error << "]: " << (description ? description : "") << std::endl;
}

struct ColorPreset {
    const char* name;
    const char* hex;
    ImU32 col_u32;
};

// Paleta oficial completa de 29 colores de Wallhaven:
// Índices 1..12: tonos esenciales visibles por defecto.
// Índices 13..29: tonos extendidos desplegables con el botón '+'.
const ColorPreset kColorPresets[] = {
    { "Ninguno",        "",       IM_COL32(70, 75, 95, 255) },
    // --- 12 Colores principales ---
    { "Rojo",           "cc0000", IM_COL32(204, 0, 0, 255) },
    { "Naranja",        "ff9900", IM_COL32(255, 153, 0, 255) },
    { "Amarillo",       "ffff00", IM_COL32(255, 235, 0, 255) },
    { "Verde",          "669900", IM_COL32(102, 153, 0, 255) },
    { "Turquesa",       "0099cc", IM_COL32(0, 153, 204, 255) },
    { "Cian",           "66cccc", IM_COL32(102, 204, 204, 255) },
    { "Azul",           "0066cc", IM_COL32(0, 102, 204, 255) },
    { "Morado",         "663399", IM_COL32(102, 51, 153, 255) },
    { "Rosa",           "ea4c88", IM_COL32(234, 76, 136, 255) },
    { "Blanco",         "ffffff", IM_COL32(245, 245, 245, 255) },
    { "Gris pizarra",   "424153", IM_COL32(66, 65, 83, 255) },
    { "Negro",          "000000", IM_COL32(16, 16, 20, 255) },
    // --- 17 Colores extendidos oficiales de Wallhaven ---
    { "Carmesí oscuro", "660000", IM_COL32(102, 0, 0, 255) },
    { "Vino tinto",     "990000", IM_COL32(153, 0, 0, 255) },
    { "Rojo ladrillo",  "cc3333", IM_COL32(204, 51, 51, 255) },
    { "Ciruela",        "993399", IM_COL32(153, 51, 153, 255) },
    { "Índigo",         "333399", IM_COL32(51, 51, 153, 255) },
    { "Lima viva",      "77cc33", IM_COL32(119, 204, 51, 255) },
    { "Verde bosque",   "336600", IM_COL32(51, 102, 0, 255) },
    { "Oliva oscuro",   "666600", IM_COL32(102, 102, 0, 255) },
    { "Oliva",          "999900", IM_COL32(153, 153, 0, 255) },
    { "Mostaza",        "cccc33", IM_COL32(204, 204, 51, 255) },
    { "Dorado",         "ffcc33", IM_COL32(255, 204, 51, 255) },
    { "Ámbar intenso",  "ff6600", IM_COL32(255, 102, 0, 255) },
    { "Terracota",      "cc6633", IM_COL32(204, 102, 51, 255) },
    { "Bronce",         "996633", IM_COL32(153, 102, 51, 255) },
    { "Café oscuro",    "663300", IM_COL32(102, 51, 0, 255) },
    { "Gris medio",     "999999", IM_COL32(153, 153, 153, 255) },
    { "Plata",          "cccccc", IM_COL32(204, 204, 204, 255) }
};
constexpr int kNumCompactColors = 13; // Ninguno + 12 principales
constexpr int kNumColorPresets = static_cast<int>(sizeof(kColorPresets) / sizeof(kColorPresets[0])); // Ninguno + 29 = 30

struct SortOption {
    const char* label;
    const char* key;
    const char* hint;
};
const SortOption kSortOptions[] = {
    { "Más populares",  "toplist",    "Los mejor valorados por la comunidad en el periodo elegido" },
    { "En tendencia",   "hot",        "Lo que está ganando popularidad ahora mismo" },
    { "Más recientes",  "date_added", "Los últimos fondos publicados" },
    { "Más vistos",     "views",      "Los fondos con más visitas históricas" },
    { "Más guardados",  "favorites",  "Los que más usuarios han marcado como favoritos" },
    { "Más relevantes", "relevance",  "Los que mejor coinciden con tus palabras clave" },
    { "Aleatorio",      "random",     "Selección sorpresa continua sin duplicados (con semilla)" }
};
constexpr int kNumSortOptions = static_cast<int>(sizeof(kSortOptions) / sizeof(kSortOptions[0]));

struct TopRangeOption {
    const char* short_lbl;
    const char* api_val;
    const char* tip;
};
const TopRangeOption kTopRanges[] = {
    { "1d", "1d", "Últimas 24 horas" },
    { "1s", "1w", "Última semana" },
    { "1m", "1M", "Último mes" },
    { "3m", "3M", "Últimos 3 meses" },
    { "6m", "6M", "Últimos 6 meses" },
    { "1a", "1y", "Último año" }
};
constexpr int kNumTopRanges = static_cast<int>(sizeof(kTopRanges) / sizeof(kTopRanges[0]));

constexpr float kZoomMin = 160.0f;
constexpr float kZoomMax = 480.0f;
constexpr float kZoomDefault = 220.0f;
constexpr float kZoomStep = 25.0f;

bool RenderColorSwatch(const char* str_id, ImU32 color_u32, bool is_selected, bool is_none,
                       const char* tooltip, float diameter = 24.0f) {
    bool clicked = ImGui::InvisibleButton(str_id, ImVec2(diameter, diameter));
    bool hovered = ImGui::IsItemHovered();
    bool active = ImGui::IsItemActive();
    float t_sel = theme::Animate(ImGui::GetItemID(), is_selected ? 1.0f : 0.0f, 16.0f);

    ImVec2 bb_min = ImGui::GetItemRectMin();
    ImVec2 bb_max = ImGui::GetItemRectMax();
    ImVec2 center(std::round((bb_min.x + bb_max.x) * 0.5f), std::round((bb_min.y + bb_max.y) * 0.5f));
    float radius = diameter * 0.5f - 3.0f * t_sel;
    if (active) radius -= 1.0f;
    ImDrawList* dl = ImGui::GetWindowDrawList();

    if (is_none) {
        dl->AddCircleFilled(center, radius, ImGui::GetColorU32(hovered ? theme::kSurface3 : theme::kSurface2), 28);
        dl->AddCircle(center, radius, ImGui::GetColorU32(theme::kBorderHi), 28, 1.0f);
        float d = radius * 0.62f;
        dl->AddLine(ImVec2(center.x - d, center.y + d), ImVec2(center.x + d, center.y - d),
                    ImGui::GetColorU32(hovered ? theme::kText : theme::kTextMuted), 1.6f);
    } else {
        dl->AddCircleFilled(center, radius, ImGui::GetColorU32(color_u32), 28);
        dl->AddCircle(center, radius, ImGui::GetColorU32(theme::kBorderHi), 28, 1.0f);
    }

    float ring_r = diameter * 0.5f;
    ImU32 ring_col = theme::kText;
    ImU32 ring_trans = ring_col & ~IM_COL32_A_MASK;
    if (t_sel > 0.01f) {
        dl->AddCircle(center, ring_r, ImGui::GetColorU32(theme::Lerp(ring_trans, ring_col, t_sel)), 28, 2.0f);
    } else if (hovered) {
        dl->AddCircle(center, ring_r, ImGui::GetColorU32(theme::Lerp(ring_trans, ring_col, 0.45f)), 28, 1.5f);
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    }

    if (hovered && tooltip && tooltip[0] != '\0') {
        ImGui::SetTooltip("%s", tooltip);
    }
    return clicked;
}

// Botón de tema curado con insignia bicromática (fondo + acento)
bool RenderThemePresetButton(const char* id, const char* label, ImU32 preview_bg, ImU32 preview_accent,
                             bool active, float width, float height = 32.0f) {
    FontScope fs(fonts().medium, theme::kFontSmall + 0.5f);
    ImGui::PushID(id);
    bool clicked = ImGui::InvisibleButton("##thm_btn", ImVec2(width, height));
    bool hovered = ImGui::IsItemHovered();
    bool held = ImGui::IsItemActive();
    ImGuiID aid = ImGui::GetID("##thm_anim");
    float t_act = theme::Animate(aid, active ? 1.0f : 0.0f);
    float t_hov = theme::Animate(aid + 1, hovered ? 1.0f : 0.0f, 18.0f);
    ImGui::PopID();

    ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float r = height * 0.5f;

    ImU32 bg = theme::Lerp(theme::Lerp(theme::kSurface2, theme::kSurface3, t_hov),
                           theme::Lerp(theme::kAccentSoft, theme::kAccentSoftH, t_hov), t_act);
    ImU32 border = theme::Lerp(theme::Lerp(theme::kBorder, theme::kBorderHi, t_hov), theme::kAccentRing, t_act);
    if (held) bg = theme::Lerp(bg, theme::kSurface3, 0.45f);
    dl->AddRectFilled(a, b, ImGui::GetColorU32(bg), r);
    dl->AddRect(a, b, ImGui::GetColorU32(border), r, 0, active ? 1.4f : 1.0f);

    float cy = std::round((a.y + b.y) * 0.5f);
    // Insignia bicromática: círculo de fondo + punto de acento integrado
    ImVec2 dot_c(a.x + 16.0f, cy);
    dl->AddCircleFilled(dot_c, 7.5f, ImGui::GetColorU32(preview_bg), 22);
    dl->AddCircle(dot_c, 7.5f, ImGui::GetColorU32(theme::kBorderHi), 22, 1.1f);
    dl->AddCircleFilled(ImVec2(dot_c.x + 3.0f, dot_c.y + 2.0f), 4.0f, ImGui::GetColorU32(preview_accent), 18);
    dl->AddCircle(ImVec2(dot_c.x + 3.0f, dot_c.y + 2.0f), 4.0f, ImGui::GetColorU32(IM_COL32(0, 0, 0, 55)), 18, 0.8f);

    ImVec2 tsz = ImGui::CalcTextSize(label);
    ImU32 txt = theme::Lerp(theme::kTextMuted, theme::kText, std::max(t_act, t_hov * 0.65f));
    dl->AddText(ImVec2(a.x + 30.0f, std::round(cy - tsz.y * 0.5f)), ImGui::GetColorU32(txt), label);

    if (hovered) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    }
    return clicked;
}

int find_closest_color_preset_index(std::string_view hex_or_hash) {
    auto rgb = color::parse_hex(hex_or_hash);
    if (!rgb) return 0;
    color::Lab target = color::to_lab(*rgb);

    int best_idx = 1;
    float best_de = 1e9f;
    for (int i = 1; i < kNumColorPresets; ++i) {
        if (auto prgb = color::parse_hex(kColorPresets[i].hex)) {
            float d = color::delta_e(target, color::to_lab(*prgb));
            if (d < best_de) {
                best_de = d;
                best_idx = i;
            }
        }
    }
    return best_idx;
}

int find_color_preset_by_hex(std::string_view hex_no_hash) {
    if (hex_no_hash.empty()) return 0;
    if (hex_no_hash.front() == '#') hex_no_hash.remove_prefix(1);
    for (int i = 1; i < kNumColorPresets; ++i) {
        std::string_view ph(kColorPresets[i].hex);
        if (ph.size() == hex_no_hash.size()) {
            bool eq = true;
            for (size_t k = 0; k < ph.size(); ++k) {
                if (std::tolower(static_cast<unsigned char>(ph[k])) !=
                    std::tolower(static_cast<unsigned char>(hex_no_hash[k]))) {
                    eq = false;
                    break;
                }
            }
            if (eq) return i;
        }
    }
    return find_closest_color_preset_index(hex_no_hash);
}

enum class SwatchAction { None, ToggleInclude, ToggleExclude };

// Paleta unificada multi-color (1 a 5 colores + exclusión con clic derecho + expandir a 29)
SwatchAction RenderMultiColorSwatchGrid(
    const char* id_prefix,
    const std::vector<int>& included,
    const std::vector<int>& excluded,
    bool* expanded,
    float /*diameter*/,
    float /*gap*/,
    int& out_clicked_idx
) {
    out_clicked_idx = 0;
    SwatchAction action = SwatchAction::None;

    const float avail = std::max(200.0f, ImGui::GetContentRegionAvail().x);
    const float box_pad_x = 10.0f;
    const float inner_avail = std::max(180.0f, avail - box_pad_x * 2.0f);

    struct LayoutMetrics {
        int cols{13};
        int num_swatches{12};
        int total_items{13};
        float d{22.0f};
        float gap_x{4.0f};
        float gap_y{0.0f};
        float pad_y{8.0f};
        float start_offset_x{0.0f};
        float box_h{38.0f};
    };

    auto compute_metrics = [&](bool exp_mode) -> LayoutMetrics {
        LayoutMetrics m;
        m.num_swatches = (exp_mode ? kNumColorPresets : kNumCompactColors) - 1; // 12 o 29
        m.total_items = m.num_swatches + 1;                                     // 13 o 30
        m.cols = exp_mode ? 10 : m.total_items;                                 // 1x13 o 3x10
        m.gap_y = exp_mode ? 8.0f : 0.0f;
        m.pad_y = exp_mode ? 9.0f : 8.0f;

        float base_gap = exp_mode ? 6.0f : ((inner_avail >= 340.0f) ? 4.0f : 3.0f);
        const float max_d = exp_mode ? 28.0f : 23.0f;
        const float min_d = exp_mode ? 20.0f : 17.0f;

        float d = std::floor((inner_avail - base_gap * static_cast<float>(m.cols - 1)) / static_cast<float>(m.cols));
        if (d < min_d && base_gap > 2.0f) {
            base_gap = 2.0f;
            d = std::floor((inner_avail - base_gap * static_cast<float>(m.cols - 1)) / static_cast<float>(m.cols));
        }
        m.d = std::clamp(d, 16.0f, max_d);

        float max_g = exp_mode ? 8.0f : 5.0f;
        float min_g = exp_mode ? 4.0f : 2.0f;
        float ideal_g = (m.cols > 1)
            ? std::floor((inner_avail - static_cast<float>(m.cols) * m.d) / static_cast<float>(m.cols - 1))
            : 0.0f;
        m.gap_x = std::clamp(ideal_g, min_g, max_g);

        const float row_w = static_cast<float>(m.cols) * m.d + static_cast<float>(m.cols - 1) * m.gap_x;
        m.start_offset_x = std::max(0.0f, std::floor((avail - row_w) * 0.5f));

        const int rows = (m.total_items + m.cols - 1) / m.cols;
        const float grid_h = static_cast<float>(rows) * m.d + static_cast<float>(std::max(0, rows - 1)) * m.gap_y;
        m.box_h = grid_h + m.pad_y * 2.0f;
        return m;
    };

    const LayoutMetrics m_compact = compute_metrics(false);
    const LayoutMetrics m_expanded = compute_metrics(true);

    auto mul_alpha = [](ImU32 col, float factor) -> ImU32 {
        factor = std::clamp(factor, 0.0f, 1.0f);
        unsigned int a = (col >> IM_COL32_A_SHIFT) & 0xFFu;
        unsigned int na = static_cast<unsigned int>(std::lround(static_cast<float>(a) * factor));
        return (col & ~IM_COL32_A_MASK) | (na << IM_COL32_A_SHIFT);
    };

    auto find_rank = [&](int idx) -> int {
        for (size_t k = 0; k < included.size(); ++k) {
            if (included[k] == idx) return static_cast<int>(k) + 1;
        }
        return 0;
    };
    auto is_excl = [&](int idx) -> bool {
        return std::find(excluded.begin(), excluded.end(), idx) != excluded.end();
    };

    ImGui::PushID(id_prefix);
    ImGui::BeginGroup();

    // Animación lineal simétrica en 3 fases ("efecto respiro", ~0.36 s):
    //   0.00 -> 0.28 : Fade-out completo de la fila compacta (desaparece a 0%)
    //   0.28 -> 0.62 : Pausa vacía ("respiro") mientras la cápsula cambia de tamaño suavemente
    //   0.62 -> 1.00 : Fade-in limpio de la cuadrícula 10×3 (y viceversa al cerrar)
    ImGuiID anim_id = ImGui::GetID("##pal_exp_linear");
    ImGuiStorage* st = ImGui::GetStateStorage();
    const float target_t = (*expanded) ? 1.0f : 0.0f;
    float p = st->GetFloat(anim_id, target_t);
    if (std::abs(p - target_t) > 0.0005f) {
        theme::mark_animating();
        const float dt = std::min(ImGui::GetIO().DeltaTime, 0.05f);
        const float speed = 1.0f / 0.36f; // 360 ms totales: ~100 ms fade-out + ~125 ms respiro + ~135 ms fade-in
        if (p < target_t) {
            p = std::min(target_t, p + dt * speed);
        } else {
            p = std::max(target_t, p - dt * speed);
        }
        st->SetFloat(anim_id, p);
    } else if (p != target_t) {
        p = target_t;
        st->SetFloat(anim_id, p);
    }

    // La altura y redondeo de la cápsula transicionan suavemente centrados en la zona de respiro
    const float h_u = std::clamp((p - 0.14f) / 0.72f, 0.0f, 1.0f);
    const float h_ease = h_u * h_u * (3.0f - 2.0f * h_u);

    const float cur_box_h = std::round(m_compact.box_h + (m_expanded.box_h - m_compact.box_h) * h_ease);
    const float cur_rounding = 16.0f + (14.0f - 16.0f) * h_ease;

    ImVec2 box_origin = ImGui::GetCursorScreenPos();
    ImVec2 bg0(box_origin.x, box_origin.y);
    ImVec2 bg1(box_origin.x + avail, box_origin.y + cur_box_h);
    ImDrawList* dl = ImGui::GetWindowDrawList();

    // Cápsula SIEMPRE visible (tanto en modo compacto de 1 fila como desplegado en 10×3)
    dl->AddRectFilled(bg0, bg1, theme::kSurface2, cur_rounding);
    dl->AddRect(bg0, bg1, theme::kBorder, cur_rounding, 0, 1.0f);

    bool toggle_clicked = false;
    dl->PushClipRect(bg0, bg1, true);

    auto draw_layer = [&](const LayoutMetrics& m, bool exp_mode, float layer_alpha, float scale_mul, bool interactive) {
        if (layer_alpha <= 0.01f) return;

        ImGui::PushID(exp_mode ? "exp_layer" : "cmp_layer");
        for (int slot = 0; slot < m.total_items; ++slot) {
            const int col = slot % m.cols;
            const int row = slot / m.cols;
            const float sx = box_origin.x + m.start_offset_x + static_cast<float>(col) * (m.d + m.gap_x);
            const float sy = box_origin.y + m.pad_y + static_cast<float>(row) * (m.d + m.gap_y);

            const bool is_toggle_btn = (slot == m.num_swatches);
            const bool can_interact = interactive && (sy + m.d <= bg1.y + 1.0f);
            if (is_toggle_btn) {
                bool eh = false;
                if (can_interact) {
                    ImGui::SetCursorScreenPos(ImVec2(sx, sy));
                    if (ImGui::InvisibleButton("##exp_pal", ImVec2(m.d, m.d))) {
                        toggle_clicked = true;
                    }
                    eh = ImGui::IsItemHovered();
                }
                ImVec2 ec(std::round(sx + m.d * 0.5f), std::round(sy + m.d * 0.5f));
                const float r_btn = (m.d * 0.5f) * scale_mul;
                ImU32 fill_c = eh ? theme::kSurface3 : theme::kSurface;
                ImU32 brd_c  = eh ? theme::kAccentRing : theme::kBorderHi;
                dl->AddCircleFilled(ec, r_btn, mul_alpha(fill_c, layer_alpha), 24);
                dl->AddCircle(ec, r_btn, mul_alpha(brd_c, layer_alpha), 24, 1.2f);
                const float icon_sz = std::clamp(m.d * 0.48f, 9.5f, 13.0f) * scale_mul;
                if (exp_mode) {
                    icons::DrawMinus(dl, ec, icon_sz, mul_alpha(eh ? theme::kText : theme::kTextMuted, layer_alpha));
                } else {
                    icons::DrawPlus(dl, ec, icon_sz, mul_alpha(eh ? theme::kAccentHover : theme::kTextMuted, layer_alpha));
                }
                if (can_interact && eh) {
                    ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                    ImGui::SetTooltip(exp_mode
                        ? "Mostrar solo los 12 tonos principales en una línea"
                        : "Desplegar los 29 colores oficiales de Wallhaven");
                }
                continue;
            }

            const int i = slot + 1;
            const int rank = find_rank(i);
            const bool excl = is_excl(i);

            bool left_click = false;
            bool hovered = false;
            bool active = false;
            bool right_click = false;
            float t_sel = (rank > 0 || excl) ? 1.0f : 0.0f;

            if (can_interact) {
                ImGui::PushID(i);
                ImGui::SetCursorScreenPos(ImVec2(sx, sy));
                left_click = ImGui::InvisibleButton("##mc_sw", ImVec2(m.d, m.d));
                hovered = ImGui::IsItemHovered();
                active = ImGui::IsItemActive();
                right_click = hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right);
                t_sel = theme::Animate(ImGui::GetItemID(), (rank > 0 || excl) ? 1.0f : 0.0f, 16.0f);
                ImGui::PopID();
            }

            ImVec2 center(std::round(sx + m.d * 0.5f), std::round(sy + m.d * 0.5f));
            float radius = (m.d * 0.5f - 2.3f * t_sel) * scale_mul;
            if (active) radius -= 0.8f;
            const float ring_r = (m.d * 0.5f) * scale_mul;

            dl->AddCircleFilled(center, radius, mul_alpha(kColorPresets[i].col_u32, layer_alpha), 28);
            dl->AddCircle(center, radius, mul_alpha(theme::kBorderHi, layer_alpha), 28, 1.0f);

            if (excl) {
                dl->AddCircleFilled(center, radius, mul_alpha(IM_COL32(12, 8, 10, 125), layer_alpha), 28);
                float dd = radius * 0.52f;
                ImU32 dcol = mul_alpha(theme::kDanger, layer_alpha);
                dl->AddLine(ImVec2(center.x - dd, center.y - dd), ImVec2(center.x + dd, center.y + dd), dcol, 2.0f);
                dl->AddLine(ImVec2(center.x + dd, center.y - dd), ImVec2(center.x - dd, center.y + dd), dcol, 2.0f);
                dl->AddCircle(center, ring_r, dcol, 28, 1.9f);
            } else if (rank > 0) {
                float rgb[3] = {};
                theme::col_to_rgb(kColorPresets[i].col_u32, rgb);
                ImU32 num_col = (theme::relative_luminance(rgb[0], rgb[1], rgb[2]) > 0.36f)
                    ? IM_COL32(16, 18, 24, 255)
                    : IM_COL32(255, 255, 255, 255);
                char num_buf[16];
                std::snprintf(num_buf, sizeof(num_buf), "%d", rank);
                FontScope fs(fonts().bold, (m.d <= 21.0f) ? 10.5f : theme::kFontCaption);
                ImVec2 nsz = ImGui::CalcTextSize(num_buf);
                dl->AddText(ImVec2(std::round(center.x - nsz.x * 0.5f), std::round(center.y - nsz.y * 0.5f)),
                            mul_alpha(num_col, layer_alpha), num_buf);
                dl->AddCircle(center, ring_r, mul_alpha(theme::kText, layer_alpha), 28, 1.9f);
            } else if (hovered) {
                ImU32 rc = theme::kText;
                dl->AddCircle(center, ring_r, mul_alpha(theme::Lerp(rc & ~IM_COL32_A_MASK, rc, 0.50f), layer_alpha), 28, 1.5f);
            }

            if (can_interact && hovered) {
                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                if (excl) {
                    ImGui::SetTooltip("%s (Evitado) — Clic derecho para volver a permitirlo", kColorPresets[i].name);
                } else if (rank > 0) {
                    ImGui::SetTooltip("%s (#%d en paleta) — Clic para quitar · Clic derecho para evitar", kColorPresets[i].name, rank);
                } else {
                    ImGui::SetTooltip("%s — Clic: añadir a la paleta · Clic derecho: evitar color", kColorPresets[i].name);
                }
            }

            if (left_click) {
                out_clicked_idx = i;
                action = SwatchAction::ToggleInclude;
            } else if (right_click) {
                out_clicked_idx = i;
                action = SwatchAction::ToggleExclude;
            }
        }
        ImGui::PopID();
    };

    // Fases estrictamente disjuntas (cero superposición entre fila compacta y cuadrícula 10×3):
    //   p en [0.00, 0.28]: solo capa compacta haciendo fade-out (1 -> 0)
    //   p en [0.28, 0.62]: respiro vacío (ningún color visible mientras la cápsula cambia de altura)
    //   p en [0.62, 1.00]: solo capa expandida haciendo fade-in (0 -> 1)
    auto smooth01 = [](float x) -> float {
        x = std::clamp(x, 0.0f, 1.0f);
        return x * x * (3.0f - 2.0f * x);
    };

    const float compact_alpha  = smooth01((0.28f - p) / 0.28f);
    const float expanded_alpha = smooth01((p - 0.62f) / 0.38f);
    const float compact_scale  = 0.90f + 0.10f * compact_alpha;
    const float expanded_scale = 0.90f + 0.10f * expanded_alpha;

    if (compact_alpha > 0.01f) {
        draw_layer(m_compact, false, compact_alpha, compact_scale, !(*expanded) && compact_alpha > 0.55f);
    } else if (expanded_alpha > 0.01f) {
        draw_layer(m_expanded, true, expanded_alpha, expanded_scale, (*expanded) && expanded_alpha > 0.55f);
    }

    dl->PopClipRect();

    if (toggle_clicked) {
        *expanded = !(*expanded);
    }

    // Anclar el borde inferior exacto de la cápsula (evita avisos de límites en Dear ImGui)
    ImGui::SetCursorScreenPos(ImVec2(box_origin.x, box_origin.y + cur_box_h));
    ImGui::Dummy(ImVec2(avail, 0.0f));
    ImGui::EndGroup();

    ImGui::PopID();
    return action;
}

enum class ChipAction { None, ClickedBody, ClickedRemove };

// Chip inteligente para la barra de filtros activos:
// - Clic en el cuerpo: abre el panel de filtros en su sección.
// - Clic en la '×': elimina el filtro al instante.
ChipAction RenderSmartFilterChip(
    const char* id,
    const std::string& label,
    const std::vector<ImU32>& dot_colors = {},
    bool is_danger = false,
    const char* body_tooltip = "Clic para ajustar en Filtros · × para quitar"
) {
    FontScope fs(fonts().medium, theme::kFontCaption + 0.5f);
    ImVec2 tsz = ImGui::CalcTextSize(label.c_str());
    float dots_w = dot_colors.empty() ? 0.0f : (static_cast<float>(dot_colors.size()) * 11.0f + 5.0f);
    float h = 25.0f;
    float close_zone_w = 22.0f;
    float w = 11.0f + dots_w + tsz.x + 6.0f + close_zone_w;

    ImGui::PushID(id);
    bool clicked = ImGui::InvisibleButton("##chip_smart", ImVec2(w, h));
    bool hov = ImGui::IsItemHovered();
    ImGui::PopID();

    ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    float close_x0 = b.x - close_zone_w;
    bool hov_close = hov && (ImGui::GetIO().MousePos.x >= close_x0);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImU32 fill_n = is_danger ? IM_COL32(239, 68, 68, 36) : theme::kAccentSoft;
    ImU32 fill_h = is_danger ? IM_COL32(239, 68, 68, 62) : theme::kAccentSoftH;
    ImU32 brd_n  = is_danger ? IM_COL32(239, 68, 68, 145) : theme::kAccentRing;
    ImU32 brd_h  = is_danger ? theme::kDanger : theme::kAccentHover;

    dl->AddRectFilled(a, b, hov ? fill_h : fill_n, h * 0.5f);
    dl->AddRect(a, b, hov ? brd_h : brd_n, h * 0.5f);

    float cy = std::round((a.y + b.y) * 0.5f);
    float x = a.x + 11.0f;
    for (size_t i = 0; i < dot_colors.size(); ++i) {
        ImVec2 dc(x + 4.5f, cy);
        dl->AddCircleFilled(dc, 4.5f, dot_colors[i], 14);
        dl->AddCircle(dc, 4.5f, theme::kBorderHi, 14, 1.0f);
        x += 11.0f;
    }
    if (!dot_colors.empty()) x += 4.0f;

    dl->AddText(ImVec2(x, std::round(cy - tsz.y * 0.5f)), theme::kText, label.c_str());

    ImVec2 cc(b.x - close_zone_w * 0.5f - 1.0f, cy);
    if (hov_close) {
        dl->AddCircleFilled(cc, 8.5f, is_danger ? IM_COL32(239, 68, 68, 110) : theme::kSurface3, 16);
    }
    icons::DrawClose(dl, cc, 9.5f, hov_close ? theme::kText : theme::kTextMuted);

    if (hov) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        ImGui::SetTooltip("%s", hov_close ? "Quitar este filtro" : body_tooltip);
    }

    if (clicked) {
        return hov_close ? ChipAction::ClickedRemove : ChipAction::ClickedBody;
    }
    return ChipAction::None;
}

fs::path find_assets_dir() {
    return platform::find_assets_directory();
}

bool is_wayland_runtime() {
#if defined(GLFW_PLATFORM_WAYLAND) && (GLFW_VERSION_MAJOR > 3 || (GLFW_VERSION_MAJOR == 3 && GLFW_VERSION_MINOR >= 4))
    return glfwGetPlatform() == GLFW_PLATFORM_WAYLAND;
#else
    const char* wl = std::getenv("WAYLAND_DISPLAY");
    const char* x11 = std::getenv("DISPLAY");
    return (wl && *wl != '\0') && (!x11 || *x11 == '\0');
#endif
}

// Traducción inteligente Español -> Inglés preservando operadores nativos (+tag, -tag, @usuario, like:ID, "frases")
std::string translate_keywords_smart(const std::string& input) {
    if (input.empty()) return {};

    static const std::unordered_map<std::string, std::string> kDict = {
        {"paisaje", "landscape"}, {"paisajes", "landscape"},
        {"naturaleza", "nature"}, {"bosque", "forest"}, {"bosques", "forest"},
        {"montaña", "mountain"}, {"montañas", "mountains"}, {"volcan", "volcano"}, {"volcán", "volcano"},
        {"coche", "car"}, {"coches", "cars"}, {"auto", "car"}, {"autos", "cars"}, {"moto", "motorcycle"},
        {"espacio", "space"}, {"universo", "universe"}, {"cosmos", "cosmos"}, {"nebulosa", "nebula"},
        {"planeta", "planet"}, {"planetas", "planets"}, {"galaxia", "galaxy"}, {"estrellas", "stars"},
        {"luna", "moon"}, {"sol", "sun"}, {"eclipse", "eclipse"},
        {"ciudad", "city"}, {"ciudades", "cityscape"}, {"calle", "street"}, {"calles", "street"},
        {"arquitectura", "architecture"}, {"edificios", "buildings"}, {"rascacielos", "skyscraper"},
        {"noche", "night"}, {"atardecer", "sunset"}, {"amanecer", "sunrise"}, {"cielo", "sky"},
        {"nubes", "clouds"}, {"tormenta", "storm"}, {"rayos", "lightning"}, {"nieve", "snow"},
        {"invierno", "winter"}, {"otoño", "autumn"}, {"primavera", "spring"}, {"verano", "summer"},
        {"playa", "beach"}, {"playas", "beach"}, {"mar", "sea"}, {"oceano", "ocean"}, {"océano", "ocean"},
        {"ola", "waves"}, {"olas", "waves"}, {"lago", "lake"}, {"rio", "river"}, {"río", "river"}, {"cascada", "waterfall"},
        {"flores", "flowers"}, {"flor", "flower"}, {"cerezo", "cherry blossom"},
        {"fuego", "fire"}, {"agua", "water"}, {"lluvia", "rain"}, {"niebla", "fog"},
        {"oscuro", "dark"}, {"oscura", "dark"}, {"negro", "black"}, {"blanco", "white"},
        {"neon", "neon"}, {"neón", "neon"}, {"retro", "retrowave"}, {"futurista", "futuristic"},
        {"minimalista", "minimalism"}, {"minimalismo", "minimalism"}, {"abstracto", "abstract"},
        {"videojuegos", "video games"}, {"juegos", "gaming"},
        {"animales", "animals"}, {"animal", "animals"}, {"gato", "cat"}, {"gatos", "cats"},
        {"perro", "dog"}, {"perros", "dogs"}, {"lobo", "wolf"}, {"zorro", "fox"}, {"dragon", "dragon"}, {"dragón", "dragon"},
        {"chica", "girl"}, {"mujer", "women"}, {"chico", "boy"}, {"hombre", "men"}, {"personas", "people"},
        {"espada", "sword"}, {"samurai", "samurai"}, {"fantasia", "fantasy"}, {"fantasía", "fantasy"}
    };

    auto utf8_lower = [](std::string_view s) {
        std::string out;
        out.reserve(s.size());
        for (size_t i = 0; i < s.size(); ++i) {
            unsigned char c = static_cast<unsigned char>(s[i]);
            if (c == 0xC3 && i + 1 < s.size()) {
                unsigned char next = static_cast<unsigned char>(s[i + 1]);
                if (next >= 0x80 && next <= 0x9E) {
                    out.push_back(static_cast<char>(c));
                    out.push_back(static_cast<char>(next + 0x20));
                    ++i;
                    continue;
                }
            }
            out.push_back(static_cast<char>(std::tolower(c)));
        }
        return out;
    };

    // Tokenizar respetando comillas dobles ("digital art", +"cherry blossom")
    std::vector<std::string> tokens;
    size_t i = 0;
    while (i < input.size()) {
        while (i < input.size() && std::isspace(static_cast<unsigned char>(input[i]))) ++i;
        if (i >= input.size()) break;

        std::string tok;
        bool in_quotes = false;
        while (i < input.size()) {
            char c = input[i];
            if (c == '"') {
                in_quotes = !in_quotes;
                tok.push_back(c);
                ++i;
            } else if (!in_quotes && std::isspace(static_cast<unsigned char>(c))) {
                break;
            } else {
                tok.push_back(c);
                ++i;
            }
        }
        if (!tok.empty()) tokens.push_back(std::move(tok));
    }

    std::string out;
    for (const auto& raw_tok : tokens) {
        // Conservar intactos operadores especiales: @usuario, like:ID, id:123, type:png, frases entre comillas
        if (raw_tok[0] == '@' ||
            raw_tok.find(':') != std::string::npos ||
            raw_tok.find('"') != std::string::npos) {
            if (!out.empty()) out += ' ';
            out += raw_tok;
            continue;
        }

        // Separar prefijo + o - si existe (+montaña -> +mountain, -personas -> -people)
        std::string prefix;
        std::string core = raw_tok;
        if ((core[0] == '+' || core[0] == '-') && core.size() > 1) {
            prefix.push_back(core[0]);
            core.erase(core.begin());
        }

        std::string lower_core = utf8_lower(core);
        auto it = kDict.find(lower_core);
        std::string mapped = (it != kDict.end()) ? it->second : lower_core;
        if (mapped.find(' ') != std::string::npos) {
            mapped = "\"" + mapped + "\"";
        }

        if (!out.empty()) out += ' ';
        out += prefix + mapped;
    }

    return out.empty() ? input : out;
}

} // namespace

UIManager::UIManager()
    : wallpaper_setter_(Config::instance().get_desktop_environment()) {
    const auto& cfg = Config::instance();
    resolution_at_least_ = cfg.resolution_at_least;
    hide_ai_art_ = cfg.hide_ai_art;
    card_zoom_width_ = std::clamp(cfg.card_zoom_width, kZoomMin, kZoomMax);
    {
        size_t n = std::min(cfg.post_apply_command.size(), sizeof(post_apply_cmd_buf_) - 1);
        std::memcpy(post_apply_cmd_buf_, cfg.post_apply_command.data(), n);
        post_apply_cmd_buf_[n] = '\0';
    }
    {
        std::string disp_dir = Config::format_display_path(cfg.wallpaper_dir);
        size_t n = std::min(disp_dir.size(), sizeof(wallpaper_dir_buf_) - 1);
        std::memcpy(wallpaper_dir_buf_, disp_dir.data(), n);
        wallpaper_dir_buf_[n] = '\0';
    }
    dir_picker_state_ = std::make_shared<DirPickerState>();
    has_native_dir_picker_ = platform::has_directory_picker();

    size_t hw = std::thread::hardware_concurrency();
    size_t img_workers = std::clamp<size_t>(hw > 0 ? hw : 4, 4, 8);
    api_pool_ = std::make_shared<ThreadPool>(2);
    thread_pool_ = std::make_shared<ThreadPool>(img_workers);
    items_snapshot_ = std::make_shared<const std::vector<WallpaperItem>>();
    texture_cache_ = std::make_unique<TextureCache>(thread_pool_);
    texture_cache_->set_max_vram_bytes(cfg.max_vram_cache_mb * 1024ULL * 1024ULL);
    provider_ = std::make_shared<WallhavenProvider>();

    reset_auto_rotate_timer();
}

UIManager::~UIManager() {
    shutdown();
}

int UIManager::get_basic_filter_count() const noexcept {
    int count = 0;
    if (selected_resolution_idx_ != 0) ++count;
    if (selected_sort_idx_ != 0 || selected_top_range_idx_ != 5) ++count;
    if (hide_ai_art_) ++count;
    if (only_png_) ++count;
    return count;
}

int UIManager::get_color_filter_count() const noexcept {
    int count = 0;
    if (!selected_color_indices_.empty()) ++count;
    if (!excluded_color_indices_.empty()) ++count;
    if (selected_temp_idx_ != 0) ++count;
    if (selected_lum_idx_ != 0) ++count;
    return count;
}

int UIManager::get_content_filter_count() const noexcept {
    int count = 0;
    if (!selected_ratios_.empty()) ++count;
    if (!cat_general_ || !cat_anime_ || !cat_people_ || cat_sketchy_) ++count;
    if (cat_nature_ || cat_gaming_ || cat_cyberpunk_ || cat_digital_art_ ||
        cat_space_ || cat_vehicles_ || cat_fantasy_ || cat_minimalism_ ||
        cat_animals_ || cat_architecture_) ++count;
    return count;
}

int UIManager::get_active_filter_count() const noexcept {
    return get_basic_filter_count() + get_color_filter_count() + get_content_filter_count();
}

bool UIManager::is_filters_pinned_active(float viewport_w) const noexcept {
    return show_filters_ && Config::instance().pin_filters_panel && viewport_w >= 1120.0f && !preview_modal_.is_fullscreen();
}

bool UIManager::init(int width, int height, const char* title) {
    glfwSetErrorCallback(glfw_error_callback);

    if (!glfwInit()) {
        std::cerr << "Error: No se pudo inicializar GLFW." << std::endl;
        return false;
    }

    glfwWindowHint(GLFW_RESIZABLE, GLFW_TRUE);
#ifdef GLFW_WAYLAND_APP_ID
    glfwWindowHintString(GLFW_WAYLAND_APP_ID, "wallfinder");
#endif
#ifdef GLFW_X11_CLASS_NAME
    glfwWindowHintString(GLFW_X11_CLASS_NAME, "wallpaper_finder");
    glfwWindowHintString(GLFW_X11_INSTANCE_NAME, "wallpaper_finder");
#endif

    const char* glsl_version = "#version 330 core";
#if defined(__APPLE__)
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 2);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE);
    glsl_version = "#version 150";
    window_ = glfwCreateWindow(width, height, title, nullptr, nullptr);
#else
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    window_ = glfwCreateWindow(width, height, title, nullptr, nullptr);

    if (!window_) {
        glfwDefaultWindowHints();
        glfwWindowHint(GLFW_RESIZABLE, GLFW_TRUE);
        glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_ANY_PROFILE);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 0);
        glsl_version = "#version 130";
        window_ = glfwCreateWindow(width, height, title, nullptr, nullptr);
    }

    if (!window_) {
        glfwDefaultWindowHints();
        glfwWindowHint(GLFW_RESIZABLE, GLFW_TRUE);
        glfwWindowHint(GLFW_CLIENT_API, GLFW_OPENGL_ES_API);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 0);
        glsl_version = "#version 300 es";
        window_ = glfwCreateWindow(width, height, title, nullptr, nullptr);
    }
#endif

    if (!window_) {
        std::cerr << "Error: No se pudo crear la ventana GLFW." << std::endl;
        glfwTerminate();
        return false;
    }

    // Límite mínimo compacto (760x520) para máxima comodidad en pantallas divididas y tiling WMs
    glfwSetWindowSizeLimits(window_, 760, 520, GLFW_DONT_CARE, GLFW_DONT_CARE);
    glfwMakeContextCurrent(window_);
    glfwSwapInterval(1);

    // Detectar resolución nativa del monitor principal para el filtro 'Mi pantalla'
    if (GLFWmonitor* prim = glfwGetPrimaryMonitor()) {
        if (const GLFWvidmode* mode = glfwGetVideoMode(prim)) {
            if (mode->width > 0 && mode->height > 0) {
                monitor_native_w_ = mode->width;
                monitor_native_h_ = mode->height;
            }
        }
    }

    refresh_monitors();
    cached_downloads_count_ = LibraryManager::instance().scan_downloaded_wallpapers(Config::instance().wallpaper_dir).size();

    texture_cache_->set_wakeup_callback([]() {
        glfwPostEmptyEvent();
    });

    if (api_pool_) {
        size_t max_disk = Config::instance().max_disk_cache_mb * 1024ULL * 1024ULL;
        api_pool_->enqueue_priority(TaskPriority::Low, false, [this, max_disk]() {
            if (texture_cache_) {
                texture_cache_->prune_disk_cache(max_disk);
            }
        });
    }

    load_window_icon();

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.IniFilename = nullptr;

    load_fonts();
    setup_style_metrics();
    sync_theme_pickers_from_config();
    apply_visual_theme_from_config(false);
    load_brand_logo();
    bg_timer_enabled_ = LibraryManager::is_background_rotation_enabled();

    ImGui_ImplGlfw_InitForOpenGL(window_, true);
    ImGui_ImplOpenGL3_Init(glsl_version);

    check_for_updates_async();

    trigger_search(true, true);
    return true;
}

void UIManager::refresh_monitors() {
    detected_monitors_ = wallpaper_setter_.detect_monitors();
    if (!detected_monitors_.empty()) {
        bool set_from_focus = false;
        for (const auto& m : detected_monitors_) {
            if (m.focused && m.width > 0 && m.height > 0) {
                monitor_native_w_ = m.width;
                monitor_native_h_ = m.height;
                set_from_focus = true;
                break;
            }
        }
        if (!set_from_focus) {
            for (const auto& m : detected_monitors_) {
                if (m.primary && m.width > 0 && m.height > 0) {
                    monitor_native_w_ = m.width;
                    monitor_native_h_ = m.height;
                    break;
                }
            }
        }
    }
    rebuild_fullscreen_monitors();
}

void UIManager::save_user_preferences() {
    auto& cfg = Config::instance();
    cfg.resolution_at_least = resolution_at_least_;
    cfg.hide_ai_art = hide_ai_art_;
    cfg.card_zoom_width = card_zoom_width_;
    cfg.post_apply_command = post_apply_cmd_buf_;
    cfg.custom_background_hex = theme::format_hex_rgb(custom_bg_rgb_);
    cfg.custom_panels_hex = theme::format_hex_rgb(custom_surface_rgb_);
    cfg.custom_accent_hex = theme::format_hex_rgb(custom_accent_rgb_);
    (void)cfg.save();
}

void UIManager::sync_theme_pickers_from_config() {
    auto& cfg = Config::instance();
    auto atm = static_cast<theme::ThemeAtmosphere>(std::clamp(cfg.theme_preset, 0, theme::kNumAtmospheres - 1));
    if (!cfg.custom_theme_enabled || !theme::parse_hex_rgb(cfg.custom_background_hex, custom_bg_rgb_)) {
        theme::parse_hex_rgb(theme::atmosphere_default_bg_hex(atm), custom_bg_rgb_);
    }
    if (!cfg.custom_panels_enabled || !theme::parse_hex_rgb(cfg.custom_panels_hex, custom_surface_rgb_)) {
        theme::parse_hex_rgb(theme::atmosphere_default_surface_hex(atm), custom_surface_rgb_);
    }
    if (!cfg.custom_accent_enabled || !theme::parse_hex_rgb(cfg.custom_accent_hex, custom_accent_rgb_)) {
        theme::parse_hex_rgb(theme::atmosphere_default_accent_hex(atm), custom_accent_rgb_);
    }
}

void UIManager::apply_visual_theme_from_config(bool persist_now) {
    auto& cfg = Config::instance();
    int clamped = std::clamp(cfg.theme_preset, 0, theme::kNumAtmospheres - 1);
    cfg.theme_preset = clamped;
    auto atm = static_cast<theme::ThemeAtmosphere>(clamped);

    theme::apply_atmosphere(atm);

    if (cfg.custom_theme_enabled) {
        theme::apply_custom_background(custom_bg_rgb_[0], custom_bg_rgb_[1], custom_bg_rgb_[2]);
        if (cfg.custom_panels_enabled) {
            theme::apply_custom_surface(custom_surface_rgb_[0], custom_surface_rgb_[1], custom_surface_rgb_[2]);
        } else {
            theme::col_to_rgb(theme::kSurface, custom_surface_rgb_);
        }
        if (!cfg.custom_accent_enabled) {
            float atm_acc[3];
            if (theme::parse_hex_rgb(theme::atmosphere_default_accent_hex(atm), atm_acc)) {
                theme::apply_custom_accent(atm_acc[0], atm_acc[1], atm_acc[2]);
            }
        }
    }

    if (cfg.custom_accent_enabled) {
        theme::apply_custom_accent(custom_accent_rgb_[0], custom_accent_rgb_[1], custom_accent_rgb_[2]);
    }

    // Solo actualiza la paleta ImGuiStyle::Colors sin tocar métricas ni paddings (cero temblores)
    sync_style_colors();

    if (persist_now) {
        save_user_preferences();
        theme_prefs_dirty_ = false;
    }
}

void UIManager::request_theme_refresh(bool persist_now, bool animate) {
    pending_theme_refresh_ = true;
    if (persist_now) {
        pending_theme_persist_ = true;
    }
    if (animate) {
        pending_theme_animate_ = true;
    } else {
        pending_theme_animate_ = false;
        theme_fade_active_ = false;
    }
    extra_wakeup_frames_ = std::max(extra_wakeup_frames_, 2);
}

void UIManager::apply_theme_atmosphere(int atmosphere_idx) {
    int clamped = std::clamp(atmosphere_idx, 0, theme::kNumAtmospheres - 1);
    auto& cfg = Config::instance();
    cfg.theme_preset = clamped;
    cfg.custom_theme_enabled = false;
    cfg.custom_panels_enabled = false;
    cfg.custom_accent_enabled = false;
    auto atm = static_cast<theme::ThemeAtmosphere>(clamped);
    theme::parse_hex_rgb(theme::atmosphere_default_bg_hex(atm), custom_bg_rgb_);
    theme::parse_hex_rgb(theme::atmosphere_default_surface_hex(atm), custom_surface_rgb_);
    theme::parse_hex_rgb(theme::atmosphere_default_accent_hex(atm), custom_accent_rgb_);
    request_theme_refresh(true, /*animate=*/true);
}

void UIManager::toggle_ratio_filter(const std::string& api_val) {
    if (api_val.empty()) {
        selected_ratios_.clear();
        return;
    }
    auto it = std::find(selected_ratios_.begin(), selected_ratios_.end(), api_val);
    if (it != selected_ratios_.end()) {
        selected_ratios_.erase(it);
    } else {
        // 'landscape' / 'portrait' son grupos generales; si se eligen, sustituir o coexistir limpiamente
        if (api_val == "landscape" || api_val == "portrait") {
            selected_ratios_.clear();
        } else {
            selected_ratios_.erase(
                std::remove_if(selected_ratios_.begin(), selected_ratios_.end(),
                               [](const std::string& r) { return r == "landscape" || r == "portrait"; }),
                selected_ratios_.end()
            );
        }
        selected_ratios_.push_back(api_val);
    }
}

bool UIManager::is_ratio_selected(const std::string& api_val) const {
    if (api_val.empty()) return selected_ratios_.empty();
    return std::find(selected_ratios_.begin(), selected_ratios_.end(), api_val) != selected_ratios_.end();
}

void UIManager::toggle_palette_color(int preset_idx) {
    if (preset_idx <= 0 || preset_idx >= kNumColorPresets) return;
    auto it = std::find(selected_color_indices_.begin(), selected_color_indices_.end(), preset_idx);
    if (it != selected_color_indices_.end()) {
        selected_color_indices_.erase(it);
    } else {
        // Quitar de excluidos si estaba allí
        excluded_color_indices_.erase(
            std::remove(excluded_color_indices_.begin(), excluded_color_indices_.end(), preset_idx),
            excluded_color_indices_.end()
        );
        if (selected_color_indices_.size() >= 5) {
            show_toast("Puedes combinar hasta 5 colores en la paleta", false, 2.4f);
            return;
        }
        selected_color_indices_.push_back(preset_idx);
        selected_temp_idx_ = 0;
        // Con 3 o más colores, sugerir modo Armónico si acaba de pasar de 2->3 para máxima ergonomía
        if (selected_color_indices_.size() == 3 && palette_strict_) {
            palette_strict_ = false;
        }
    }
    trigger_search(true, false);
}

void UIManager::toggle_excluded_color(int preset_idx) {
    if (preset_idx <= 0 || preset_idx >= kNumColorPresets) return;
    auto it = std::find(excluded_color_indices_.begin(), excluded_color_indices_.end(), preset_idx);
    if (it != excluded_color_indices_.end()) {
        excluded_color_indices_.erase(it);
    } else {
        selected_color_indices_.erase(
            std::remove(selected_color_indices_.begin(), selected_color_indices_.end(), preset_idx),
            selected_color_indices_.end()
        );
        if (excluded_color_indices_.size() >= 5) {
            excluded_color_indices_.erase(excluded_color_indices_.begin());
        }
        excluded_color_indices_.push_back(preset_idx);
    }
    trigger_search(true, false);
}

void UIManager::promote_palette_color(size_t pos) {
    if (pos == 0 || pos >= selected_color_indices_.size()) return;
    int idx = selected_color_indices_[pos];
    selected_color_indices_.erase(selected_color_indices_.begin() + static_cast<std::ptrdiff_t>(pos));
    selected_color_indices_.insert(selected_color_indices_.begin(), idx);
    trigger_search(true, false);
}

void UIManager::apply_current_theme_to_palette() {
    float bg_rgb[3] = {}, acc_rgb[3] = {};
    theme::col_to_rgb(theme::kBg, bg_rgb);
    theme::col_to_rgb(theme::kAccent, acc_rgb);

    int acc_idx = find_closest_color_preset_index(theme::format_hex_rgb(acc_rgb));
    int bg_idx  = find_closest_color_preset_index(theme::format_hex_rgb(bg_rgb));

    selected_color_indices_.clear();
    excluded_color_indices_.clear();
    selected_temp_idx_ = 0;

    if (acc_idx > 0) selected_color_indices_.push_back(acc_idx);
    if (bg_idx > 0 && bg_idx != acc_idx) selected_color_indices_.push_back(bg_idx);
    palette_strict_ = true;

    for (int idx : selected_color_indices_) {
        if (idx >= kNumCompactColors) expand_all_colors_ = true;
    }

    show_toast("Paleta sincronizada con tu tema actual", true, 2.4f);
    trigger_search(true, true);
}

SavedFilterPreset UIManager::capture_current_filter_preset(const std::string& name) const {
    SavedFilterPreset p;
    p.name = name;
    p.keywords = search_text_;
    p.resolution_idx = selected_resolution_idx_;
    p.resolution_at_least = resolution_at_least_;
    p.custom_resolution = custom_resolution_;
    p.ratios = selected_ratios_;
    p.hide_ai_art = hide_ai_art_;
    p.only_png = only_png_;
    p.cat_general = cat_general_;
    p.cat_anime = cat_anime_;
    p.cat_people = cat_people_;
    p.cat_sketchy = cat_sketchy_;
    if (cat_nature_)       p.thematic_tags.push_back("nature");
    if (cat_gaming_)       p.thematic_tags.push_back("gaming");
    if (cat_cyberpunk_)    p.thematic_tags.push_back("cyberpunk");
    if (cat_digital_art_)  p.thematic_tags.push_back("digital_art");
    if (cat_space_)        p.thematic_tags.push_back("space");
    if (cat_vehicles_)     p.thematic_tags.push_back("vehicles");
    if (cat_fantasy_)      p.thematic_tags.push_back("fantasy");
    if (cat_minimalism_)   p.thematic_tags.push_back("minimalism");
    if (cat_animals_)      p.thematic_tags.push_back("animals");
    if (cat_architecture_) p.thematic_tags.push_back("architecture");
    p.sort_idx = selected_sort_idx_;
    p.top_range_idx = selected_top_range_idx_;
    for (int idx : selected_color_indices_) {
        if (idx > 0 && idx < kNumColorPresets) p.palette_colors.push_back(kColorPresets[idx].hex);
    }
    for (int idx : excluded_color_indices_) {
        if (idx > 0 && idx < kNumColorPresets) p.excluded_colors.push_back(kColorPresets[idx].hex);
    }
    p.palette_strict = palette_strict_;
    p.temperature_idx = selected_temp_idx_;
    p.luminance_idx = selected_lum_idx_;
    return p;
}

void UIManager::apply_saved_filter_preset(const SavedFilterPreset& p) {
    active_tab_ = ActiveTab::Explore;
    reset_filters();
    std::snprintf(search_text_, sizeof(search_text_), "%s", p.keywords.c_str());
    selected_resolution_idx_ = std::clamp(p.resolution_idx, 0, 6);
    resolution_at_least_ = p.resolution_at_least;
    if (!p.custom_resolution.empty()) {
        std::snprintf(custom_resolution_, sizeof(custom_resolution_), "%s", p.custom_resolution.c_str());
    }
    selected_ratios_ = p.ratios;
    hide_ai_art_ = p.hide_ai_art;
    only_png_ = p.only_png;
    cat_general_ = p.cat_general;
    cat_anime_ = p.cat_anime;
    cat_people_ = p.cat_people;
    cat_sketchy_ = p.cat_sketchy;
    for (const auto& t : p.thematic_tags) {
        if (t == "nature")       cat_nature_ = true;
        else if (t == "gaming")       cat_gaming_ = true;
        else if (t == "cyberpunk")    cat_cyberpunk_ = true;
        else if (t == "digital_art")  cat_digital_art_ = true;
        else if (t == "space")        cat_space_ = true;
        else if (t == "vehicles")     cat_vehicles_ = true;
        else if (t == "fantasy")      cat_fantasy_ = true;
        else if (t == "minimalism")   cat_minimalism_ = true;
        else if (t == "animals")      cat_animals_ = true;
        else if (t == "architecture") cat_architecture_ = true;
    }
    selected_sort_idx_ = std::clamp(p.sort_idx, 0, kNumSortOptions - 1);
    selected_top_range_idx_ = std::clamp(p.top_range_idx, 0, kNumTopRanges - 1);
    selected_color_indices_.clear();
    for (const auto& hex : p.palette_colors) {
        int idx = find_color_preset_by_hex(hex);
        if (idx > 0 && selected_color_indices_.size() < 5) {
            selected_color_indices_.push_back(idx);
            if (idx >= kNumCompactColors) expand_all_colors_ = true;
        }
    }
    excluded_color_indices_.clear();
    for (const auto& hex : p.excluded_colors) {
        int idx = find_color_preset_by_hex(hex);
        if (idx > 0 && excluded_color_indices_.size() < 5) {
            excluded_color_indices_.push_back(idx);
            if (idx >= kNumCompactColors) expand_all_colors_ = true;
        }
    }
    palette_strict_ = p.palette_strict;
    selected_temp_idx_ = std::clamp(p.temperature_idx, 0, 3);
    selected_lum_idx_ = std::clamp(p.luminance_idx, 0, 2);

    save_user_preferences();
    show_toast("Estilo aplicado: " + p.name, true, 2.4f);
    trigger_search(true, true);
}

void UIManager::apply_mood_preset(int preset_id) {
    active_tab_ = ActiveTab::Explore;
    reset_filters();
    search_text_[0] = '\0';

    switch (preset_id) {
        case 0: // Noche OLED
            selected_lum_idx_ = 1; // Oscuros / OLED
            hide_ai_art_ = true;
            selected_sort_idx_ = 0; // Más populares
            selected_top_range_idx_ = 3; // 3M
            break;
        case 1: // Naturaleza
            cat_nature_ = true;
            cat_anime_ = false;
            cat_people_ = false;
            selected_ratios_ = { "16x9" };
            hide_ai_art_ = true;
            break;
        case 2: // Minimalista
            cat_minimalism_ = true;
            hide_ai_art_ = true;
            selected_sort_idx_ = 4; // Más guardados
            break;
        case 3: // 4K Nítido
            selected_resolution_idx_ = 4; // 4K UHD
            resolution_at_least_ = true;
            hide_ai_art_ = true;
            break;
        case 4: // Sorpresa
        default:
            selected_sort_idx_ = 6; // Aleatorio (con seed)
            break;
    }
    save_user_preferences();
    trigger_search(true, true);
}

void UIManager::undo_last_wallpaper_async() {
    auto prev_opt = LibraryManager::instance().pop_previous_applied();
    if (!prev_opt.has_value()) {
        show_toast("No hay un fondo anterior disponible en el historial", false, 3.0f);
        return;
    }

    AppliedHistoryEntry prev = *prev_opt;
    DesktopEnvironment de = wallpaper_setter_.get_desktop_environment();
    std::string custom_cmd = wallpaper_setter_.get_custom_command();
    show_toast("Restaurando fondo anterior…", true, 2.5f);

    thread_pool_->enqueue_priority(TaskPriority::High, false, [this, prev, de, custom_cmd]() {
        WallpaperSetter setter(de);
        setter.set_custom_command(custom_cmd);
        auto res = setter.set_wallpaper(prev.path, prev.target_monitor);
        if (res.success) {
            std::string label = !prev.id.empty() ? ("#" + prev.id) : fs::path(prev.path).filename().string();
            show_toast("Restaurado fondo anterior (" + label + ")", true, 3.5f);
        } else {
            show_toast("No se pudo restaurar el fondo anterior: " + res.message, false, 4.5f);
        }
        glfwPostEmptyEvent();
    });
}

void UIManager::reset_auto_rotate_timer() {
    int mins = Config::instance().slideshow_interval_minutes;
    if (mins > 0) {
        next_auto_rotate_time_ = std::chrono::steady_clock::now() + std::chrono::minutes(mins);
    }
}

void UIManager::check_auto_rotation() {
    int mins = Config::instance().slideshow_interval_minutes;
    if (mins <= 0 || rotation_in_flight_.load(std::memory_order_relaxed)) {
        return;
    }
    auto now = std::chrono::steady_clock::now();
    if (now >= next_auto_rotate_time_) {
        next_auto_rotate_time_ = now + std::chrono::minutes(mins);
        trigger_random_rotation_async();
    }
}

void UIManager::trigger_random_rotation_async() {
    if (rotation_in_flight_.exchange(true)) return;

    int src = Config::instance().slideshow_source;
    std::vector<WallpaperItem> pool;
    if (src == 0) {
        pool = LibraryManager::instance().get_favorites();
    } else if (src == 1) {
        pool = LibraryManager::instance().scan_downloaded_wallpapers(Config::instance().wallpaper_dir);
    }
    if (pool.empty()) {
        std::lock_guard<std::mutex> lock(items_mutex_);
        pool = items_;
    }
    if (pool.empty()) {
        pool = LibraryManager::instance().scan_downloaded_wallpapers(Config::instance().wallpaper_dir);
    }
    if (pool.empty()) {
        rotation_in_flight_.store(false);
        show_toast("Rotación: no hay fondos disponibles en la fuente elegida", false);
        return;
    }

    std::random_device rd;
    std::mt19937 rng(rd());
    WallpaperItem chosen = pool[0];
    if (pool.size() > 1) {
        std::vector<size_t> idxs;
        for (size_t i = 0; i < pool.size(); ++i) {
            if (pool[i].id != last_rotated_id_) idxs.push_back(i);
        }
        if (idxs.empty()) idxs.push_back(0);
        std::uniform_int_distribution<size_t> dist(0, idxs.size() - 1);
        chosen = pool[idxs[dist(rng)]];
    }
    last_rotated_id_ = chosen.id;

    DesktopEnvironment de = wallpaper_setter_.get_desktop_environment();
    std::string custom_cmd = wallpaper_setter_.get_custom_command();
    std::string target_mon = Config::instance().target_monitor;
    fs::path dest_dir = Config::instance().wallpaper_dir;

    thread_pool_->enqueue_priority(TaskPriority::Low, false, [this, chosen, dest_dir, de, custom_cmd, target_mon]() {
        WallpaperSetter setter(de);
        setter.set_custom_command(custom_cmd);
        auto res = setter.download_and_set(chosen, dest_dir, nullptr, target_mon);
        rotation_in_flight_.store(false);
        if (res.success) {
            if (!res.saved_path.empty()) {
                LibraryManager::instance().record_applied(res.saved_path, chosen.id, target_mon);
            }
            show_toast("Rotación automática: aplicado #" + chosen.id, true, 3.5f);
        }
        glfwPostEmptyEvent();
    });
}

void UIManager::quick_apply_item_async(const WallpaperItem& item) {
    if (item.id.empty()) return;
    {
        std::lock_guard<std::mutex> lock(applying_mutex_);
        if (!applying_ids_.insert(item.id).second) {
            return; // Ya se está aplicando
        }
    }

    DesktopEnvironment de = wallpaper_setter_.get_desktop_environment();
    std::string custom_cmd = wallpaper_setter_.get_custom_command();
    std::string target_mon = Config::instance().target_monitor;
    fs::path dest_dir = Config::instance().wallpaper_dir;

    show_toast("Aplicando fondo #" + item.id + "…", true, 3.0f);

    thread_pool_->enqueue_priority(TaskPriority::High, false, [this, item, dest_dir, de, custom_cmd, target_mon]() {
        WallpaperSetter setter(de);
        setter.set_custom_command(custom_cmd);
        setter.get_http_client().set_timeout(30);
        auto res = setter.download_and_set(item, dest_dir, nullptr, target_mon);

        {
            std::lock_guard<std::mutex> lock(applying_mutex_);
            applying_ids_.erase(item.id);
        }
        if (res.success) {
            if (!res.saved_path.empty()) {
                LibraryManager::instance().record_applied(res.saved_path, item.id, target_mon);
            }
            cached_downloads_count_ = LibraryManager::instance().scan_downloaded_wallpapers(dest_dir).size();
            show_toast("¡Fondo #" + item.id + " aplicado al escritorio!", true, 4.0f);
        } else {
            show_toast("Error al aplicar #" + item.id + ": " + res.message, false, 5.0f);
        }
        glfwPostEmptyEvent();
    });
}

void UIManager::quick_save_item_async(const WallpaperItem& item) {
    DesktopEnvironment de = wallpaper_setter_.get_desktop_environment();
    fs::path dest_dir = Config::instance().wallpaper_dir;
    show_toast("Guardando #" + item.id + " en tu carpeta…", true, 2.5f);

    thread_pool_->enqueue_priority(TaskPriority::High, false, [this, item, dest_dir, de]() {
        WallpaperSetter setter(de);
        setter.get_http_client().set_timeout(30);
        fs::path out;
        bool ok = setter.save_to_directory(item, dest_dir, out);
        if (ok) {
            cached_downloads_count_ = LibraryManager::instance().scan_downloaded_wallpapers(dest_dir).size();
            show_toast("¡Guardado en " + out.filename().string() + "!", true, 4.0f);
        } else {
            show_toast("Error al guardar #" + item.id, false, 4.0f);
        }
        glfwPostEmptyEvent();
    });
}

void UIManager::toggle_favorite_item(const WallpaperItem& item) {
    bool added = LibraryManager::instance().toggle_favorite(item);
    show_toast(added ? ("Añadido #" + item.id + " a Favoritos ♥") : ("Eliminado #" + item.id + " de Favoritos"), true, 2.5f);
    if (active_tab_ == ActiveTab::Favorites) {
        refresh_local_tab_items();
    }
}

void UIManager::search_similar_to(const WallpaperItem& item) {
    if (item.id.empty()) return;
    active_tab_ = ActiveTab::Explore;
    clear_thematic_categories();
    selected_color_indices_.clear();
    excluded_color_indices_.clear();
    selected_temp_idx_ = 0;
    selected_lum_idx_ = 0;
    std::snprintf(search_text_, sizeof(search_text_), "like:%s", item.id.c_str());
    trigger_search(true, true);
}

void UIManager::apply_tag_filter(const std::string& tag, bool exclude) {
    if (tag.empty()) return;
    active_tab_ = ActiveTab::Explore;
    std::string formatted = (tag.find(' ') != std::string::npos) ? ("\"" + tag + "\"") : tag;
    std::string op = (exclude ? "-" : "+") + formatted;

    if (exclude && search_text_[0] != '\0') {
        std::string cur(search_text_);
        cur += " " + op;
        std::snprintf(search_text_, sizeof(search_text_), "%s", cur.c_str());
    } else {
        clear_thematic_categories();
        std::snprintf(search_text_, sizeof(search_text_), "%s", op.c_str());
    }
    trigger_search(true, true);
}

void UIManager::select_closest_color_preset(const std::string& hex_no_hash) {
    int best_idx = find_closest_color_preset_index(hex_no_hash);
    if (best_idx <= 0) return;

    active_tab_ = ActiveTab::Explore;
    selected_temp_idx_ = 0;
    selected_color_indices_.clear();
    selected_color_indices_.push_back(best_idx);
    excluded_color_indices_.erase(
        std::remove(excluded_color_indices_.begin(), excluded_color_indices_.end(), best_idx),
        excluded_color_indices_.end()
    );
    if (best_idx >= kNumCompactColors) {
        expand_all_colors_ = true;
    }
    trigger_search(true, true);
}

void UIManager::refresh_local_tab_items() {
    ++search_generation_;
    is_searching_ = false;
    is_loading_more_ = false;
    has_more_ = false;
    scroll_grid_to_top_ = true;
    smooth_scroll_to_top_ = false;

    std::vector<WallpaperItem> raw;
    if (active_tab_ == ActiveTab::Favorites) {
        raw = LibraryManager::instance().get_favorites();
    } else if (active_tab_ == ActiveTab::Downloads) {
        raw = LibraryManager::instance().scan_downloaded_wallpapers(Config::instance().wallpaper_dir);
        cached_downloads_count_ = raw.size();
    }

    SearchQuery q = build_query(1);
    auto filtered = LibraryManager::filter_items_locally(std::move(raw), q);

    {
        std::lock_guard<std::mutex> lock(items_mutex_);
        last_search_error_.clear();
        last_search_was_rate_limit_ = false;
        items_ = std::move(filtered);
        loaded_item_ids_.clear();
        for (const auto& it : items_) loaded_item_ids_.insert(it.id);
        items_snapshot_ = std::make_shared<const std::vector<WallpaperItem>>(items_);
    }
    trigger_grid_fade();
}

void UIManager::trigger_grid_fade() noexcept {
    grid_fade_active_ = true;
    grid_fade_start_ = std::chrono::steady_clock::now();
    theme::mark_animating();
    extra_wakeup_frames_ = std::max(extra_wakeup_frames_, 2);
}

void UIManager::switch_tab(ActiveTab new_tab, bool force_refresh) {
    if (active_tab_ == new_tab && !force_refresh) return;
    active_tab_ = new_tab;
    smooth_scroll_to_top_ = false;
    {
        std::lock_guard<std::mutex> lock(items_mutex_);
        last_search_error_.clear();
        last_search_was_rate_limit_ = false;
    }
    trigger_grid_fade();
    if (new_tab == ActiveTab::Explore) {
        trigger_search(true, true);
    } else {
        refresh_local_tab_items();
    }
}

bool UIManager::can_relax_palette() const noexcept {
    return !selected_color_indices_.empty() ||
           !excluded_color_indices_.empty() ||
           selected_temp_idx_ != 0 ||
           selected_lum_idx_ != 0;
}

std::string UIManager::relax_palette_tooltip() const {
    if (selected_color_indices_.size() >= 2 && palette_strict_) {
        return "Cambiar coincidencia de paleta a modo Armónica (afinidad)";
    }
    if (!excluded_color_indices_.empty()) {
        return "Quitar los colores excluidos manteniendo el resto de la búsqueda";
    }
    if (selected_color_indices_.size() > 1) {
        return "Mantener únicamente el color principal (#1) de tu paleta";
    }
    return "Limpiar restricciones de color, temperatura y luminosidad";
}

void UIManager::relax_palette_filters() {
    if (!can_relax_palette()) return;

    if (selected_color_indices_.size() >= 2 && palette_strict_) {
        palette_strict_ = false;
    } else if (!excluded_color_indices_.empty()) {
        excluded_color_indices_.clear();
    } else if (selected_color_indices_.size() > 1) {
        int primary = selected_color_indices_.front();
        selected_color_indices_.assign(1, primary);
    } else {
        selected_color_indices_.clear();
        excluded_color_indices_.clear();
        selected_temp_idx_ = 0;
        selected_lum_idx_ = 0;
    }
    trigger_search(true, true);
}

bool UIManager::apply_wallpaper_dir_input(std::string_view raw_path, bool announce_toast) {
    fs::path resolved;
    std::string err;
    if (!Config::validate_and_resolve_wallpaper_dir(raw_path, resolved, err, /*create_if_missing=*/true)) {
        wallpaper_dir_error_ = err;
        if (announce_toast) {
            show_overlay_toast(err, ToastKind::Error, 4.0f);
        }
        return false;
    }

    wallpaper_dir_error_.clear();
    auto& cfg = Config::instance();
    cfg.wallpaper_dir = resolved;

    std::string disp = Config::format_display_path(resolved);
    size_t n = std::min(disp.size(), sizeof(wallpaper_dir_buf_) - 1);
    std::memcpy(wallpaper_dir_buf_, disp.data(), n);
    wallpaper_dir_buf_[n] = '\0';

    save_user_preferences();
    cached_downloads_count_ = LibraryManager::instance().scan_downloaded_wallpapers(cfg.wallpaper_dir).size();
    if (active_tab_ == ActiveTab::Downloads) {
        refresh_local_tab_items();
    }
    if (announce_toast) {
        show_overlay_toast("Carpeta guardada: " + disp, ToastKind::Success, 3.2f);
    }
    return true;
}

void UIManager::launch_directory_picker_async() {
    auto state = dir_picker_state_;
    if (!state) return;
    {
        std::lock_guard<std::mutex> lock(state->mutex);
        if (state->running) return;
        state->running = true;
        state->has_result = false;
        state->selected_path.clear();
    }

    fs::path initial_dir = Config::instance().wallpaper_dir;
    std::thread([state, initial_dir]() {
        std::string picked;
        bool ok = platform::pick_directory_dialog(initial_dir, picked);
        bool post_wake = false;
        {
            std::lock_guard<std::mutex> lock(state->mutex);
            state->running = false;
            if (state->alive && ok && !picked.empty()) {
                state->selected_path = std::move(picked);
                state->has_result = true;
                post_wake = true;
            }
        }
        if (post_wake) {
            glfwPostEmptyEvent();
        }
    }).detach();
}

void UIManager::process_pending_picked_directory() {
    if (!dir_picker_state_) return;
    std::string picked;
    {
        std::lock_guard<std::mutex> lock(dir_picker_state_->mutex);
        if (!dir_picker_state_->has_result) return;
        picked = std::move(dir_picker_state_->selected_path);
        dir_picker_state_->selected_path.clear();
        dir_picker_state_->has_result = false;
    }
    if (!picked.empty()) {
        apply_wallpaper_dir_input(picked, true);
    }
}

void UIManager::load_fonts() {
    ImGuiIO& io = ImGui::GetIO();
    fs::path assets = find_assets_dir();

    fs::path symbol_font_path = platform::find_system_font({
        "DejaVuSans.ttf",
        "NotoSans-Regular.ttf",
        "LiberationSans-Regular.ttf",
        "FreeSans.ttf",
        "Arial Unicode.ttf",
        "segoeui.ttf"
    });

    auto add_font = [&](const char* inter_file, const char* noto_file, const char* dejavu_file) -> ImFont* {
        ImFont* font = nullptr;
        ImFontConfig cfg;
        cfg.OversampleH = 2;
        cfg.PixelSnapH = false;
        if (!assets.empty()) {
            std::error_code ec;
            fs::path bundled = assets / "fonts" / inter_file;
            if (fs::exists(bundled, ec)) {
                font = io.Fonts->AddFontFromFileTTF(bundled.string().c_str(), theme::kFontBase, &cfg);
            }
        }
        if (!font) {
            fs::path sys_font = platform::find_system_font({
                noto_file,
                dejavu_file,
                "OpenSans-Regular.ttf",
                "LiberationSans-Regular.ttf",
                "Cantarell-VF.otf",
                "SFNS.ttf",
                "segoeui.ttf"
            });
            if (!sys_font.empty()) {
                font = io.Fonts->AddFontFromFileTTF(sys_font.string().c_str(), theme::kFontBase, &cfg);
            }
        }
        if (font && !symbol_font_path.empty()) {
            ImFontConfig merge;
            merge.MergeMode = true;
            io.Fonts->AddFontFromFileTTF(symbol_font_path.string().c_str(), theme::kFontBase, &merge);
        }
        return font;
    };

    auto& f = fonts();
    f.regular  = add_font("Inter-Regular.ttf",  "NotoSans-Regular.ttf",  "DejaVuSans.ttf");
    f.medium   = add_font("Inter-Medium.ttf",   "NotoSans-Medium.ttf",   "DejaVuSans.ttf");
    f.semibold = add_font("Inter-SemiBold.ttf", "NotoSans-SemiBold.ttf", "DejaVuSans-Bold.ttf");
    f.bold     = add_font("Inter-Bold.ttf",     "NotoSans-Bold.ttf",     "DejaVuSans-Bold.ttf");

    if (!f.regular) f.regular = io.Fonts->AddFontDefault();
    if (!f.medium) f.medium = f.regular;
    if (!f.semibold) f.semibold = f.medium;
    if (!f.bold) f.bold = f.semibold;
    io.FontDefault = f.regular;
}

void UIManager::shutdown() {
    ++search_generation_;
    if (dir_picker_state_) {
        std::lock_guard<std::mutex> lock(dir_picker_state_->mutex);
        dir_picker_state_->alive = false;
    }
    if (window_) {
        save_user_preferences();
    }
    // Señalizar parada en ambos pools en paralelo para cancelar descargas libcurl activas en <50 ms
    if (api_pool_) {
        api_pool_->request_stop(true);
    }
    if (thread_pool_) {
        thread_pool_->request_stop(true);
    }
    if (api_pool_) {
        api_pool_->shutdown(true);
    }
    if (thread_pool_) {
        thread_pool_->shutdown(true);
    }

    if (is_monitor_fullscreen_) {
        set_monitor_fullscreen(false);
    }

    if (texture_cache_) {
        texture_cache_->set_wakeup_callback(nullptr);
        texture_cache_->clear();
    }

    if (logo_texture_id_ != 0 && window_ != nullptr) {
        glDeleteTextures(1, &logo_texture_id_);
        logo_texture_id_ = 0;
    }
    if (logo_light_texture_id_ != 0 && window_ != nullptr) {
        glDeleteTextures(1, &logo_light_texture_id_);
        logo_light_texture_id_ = 0;
    }

    if (window_) {
        ImGui_ImplOpenGL3_Shutdown();
        ImGui_ImplGlfw_Shutdown();
        ImGui::DestroyContext();

        glfwDestroyWindow(window_);
        window_ = nullptr;
        glfwTerminate();
    }
}

void UIManager::rebuild_fullscreen_monitors() {
    fs_monitors_.clear();
    if (!window_) return;

    int count = 0;
    GLFWmonitor** glfw_mons = glfwGetMonitors(&count);
    if (!glfw_mons || count <= 0) return;

    struct GlfwEntry {
        int gi{0};
        int x{0}, y{0};
        int w{0}, h{0}, hz{0};
        int mm_w{0}, mm_h{0};
        std::string raw_name;
        bool is_glfw_primary{false};
    };

    GLFWmonitor* glfw_prim = glfwGetPrimaryMonitor();
    std::vector<GlfwEntry> g_list;
    g_list.reserve(static_cast<size_t>(count));
    for (int i = 0; i < count; ++i) {
        GlfwEntry e;
        e.gi = i;
        glfwGetMonitorPos(glfw_mons[i], &e.x, &e.y);
        glfwGetMonitorPhysicalSize(glfw_mons[i], &e.mm_w, &e.mm_h);
        if (const GLFWvidmode* mode = glfwGetVideoMode(glfw_mons[i])) {
            e.w = mode->width;
            e.h = mode->height;
            e.hz = mode->refreshRate;
        }
        const char* rn = glfwGetMonitorName(glfw_mons[i]);
        e.raw_name = (rn && *rn) ? std::string(rn) : ("Screen-" + std::to_string(i));
        e.is_glfw_primary = (glfw_mons[i] == glfw_prim);
        g_list.push_back(std::move(e));
    }

    auto ascii_ieq = [](std::string_view a, std::string_view b) {
        if (a.size() != b.size()) return false;
        for (size_t i = 0; i < a.size(); ++i) {
            if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i]))) {
                return false;
            }
        }
        return true;
    };

    auto contains_token_ci = [](std::string_view hay, std::string_view needle) {
        if (needle.empty() || hay.size() < needle.size()) return false;
        auto is_tok_char = [](unsigned char c) { return std::isalnum(c) != 0 || c == '-'; };
        for (size_t pos = 0; pos + needle.size() <= hay.size(); ++pos) {
            bool match = true;
            for (size_t k = 0; k < needle.size(); ++k) {
                if (std::tolower(static_cast<unsigned char>(hay[pos + k])) !=
                    std::tolower(static_cast<unsigned char>(needle[k]))) {
                    match = false;
                    break;
                }
            }
            if (!match) continue;
            bool left_ok = (pos == 0) || !is_tok_char(static_cast<unsigned char>(hay[pos - 1]));
            bool right_ok = (pos + needle.size() == hay.size()) ||
                            !is_tok_char(static_cast<unsigned char>(hay[pos + needle.size()]));
            if (left_ok && right_ok) return true;
        }
        return false;
    };

    // Orden espacial izquierda->derecha, arriba->abajo tanto en GLFW como en las salidas del compositor
    std::vector<int> g_spatial_rank(static_cast<size_t>(count), 0);
    {
        std::vector<int> order(static_cast<size_t>(count));
        for (int i = 0; i < count; ++i) order[static_cast<size_t>(i)] = i;
        std::sort(order.begin(), order.end(), [&](int a, int b) {
            if (g_list[a].x != g_list[b].x) return g_list[a].x < g_list[b].x;
            if (g_list[a].y != g_list[b].y) return g_list[a].y < g_list[b].y;
            return a < b;
        });
        for (int r = 0; r < count; ++r) {
            g_spatial_rank[static_cast<size_t>(order[static_cast<size_t>(r)])] = r;
        }
    }

    std::vector<int> d_spatial_rank(detected_monitors_.size(), 0);
    if (!detected_monitors_.empty()) {
        std::vector<size_t> d_order(detected_monitors_.size());
        for (size_t i = 0; i < detected_monitors_.size(); ++i) d_order[i] = i;
        std::sort(d_order.begin(), d_order.end(), [&](size_t a, size_t b) {
            if (detected_monitors_[a].x != detected_monitors_[b].x) return detected_monitors_[a].x < detected_monitors_[b].x;
            if (detected_monitors_[a].y != detected_monitors_[b].y) return detected_monitors_[a].y < detected_monitors_[b].y;
            return a < b;
        });
        for (size_t r = 0; r < d_order.size(); ++r) {
            d_spatial_rank[d_order[r]] = static_cast<int>(r);
        }
    }

    // Asignación 1-a-1 entre monitores GLFW y salidas reales del compositor (ej. DP-1, HDMI-A-1)
    std::vector<int> matched_det(static_cast<size_t>(count), -1);
    if (!detected_monitors_.empty()) {
        struct PairScore { int gi; int di; int score; };
        std::vector<PairScore> scores;
        for (int gi = 0; gi < count; ++gi) {
            for (size_t di = 0; di < detected_monitors_.size(); ++di) {
                const auto& dm = detected_monitors_[di];
                int sc = 0;
                if (ascii_ieq(g_list[gi].raw_name, dm.name) || contains_token_ci(g_list[gi].raw_name, dm.name)) {
                    sc += 1000;
                }
                if (g_list[gi].x == dm.x && g_list[gi].y == dm.y) {
                    sc += 500;
                }
                if (dm.mm_width > 0 && g_list[gi].mm_w > 0 &&
                    std::abs(g_list[gi].mm_w - dm.mm_width) <= 3 &&
                    std::abs(g_list[gi].mm_h - dm.mm_height) <= 3) {
                    sc += 320;
                }
                if (detected_monitors_.size() == static_cast<size_t>(count) &&
                    g_spatial_rank[static_cast<size_t>(gi)] == d_spatial_rank[di]) {
                    sc += 260;
                }
                if (dm.width > 0 && g_list[gi].w == dm.width && g_list[gi].h == dm.height) {
                    sc += 150;
                }
                if (sc > 0) {
                    scores.push_back({ gi, static_cast<int>(di), sc });
                }
            }
        }
        std::sort(scores.begin(), scores.end(), [](const PairScore& a, const PairScore& b) {
            return a.score > b.score;
        });
        std::vector<bool> used_g(static_cast<size_t>(count), false);
        std::vector<bool> used_d(detected_monitors_.size(), false);
        for (const auto& ps : scores) {
            if (!used_g[static_cast<size_t>(ps.gi)] && !used_d[static_cast<size_t>(ps.di)]) {
                used_g[static_cast<size_t>(ps.gi)] = true;
                used_d[static_cast<size_t>(ps.di)] = true;
                matched_det[static_cast<size_t>(ps.gi)] = ps.di;
            }
        }
    }

    // Construir opciones ordenadas visualmente de izquierda a derecha (Pantalla 1, Pantalla 2, ...)
    std::vector<int> vis_order(static_cast<size_t>(count));
    for (int i = 0; i < count; ++i) vis_order[static_cast<size_t>(i)] = i;
    std::sort(vis_order.begin(), vis_order.end(), [&](int a, int b) {
        return g_spatial_rank[static_cast<size_t>(a)] < g_spatial_rank[static_cast<size_t>(b)];
    });

    for (size_t pos = 0; pos < vis_order.size(); ++pos) {
        int gi = vis_order[pos];
        const auto& ge = g_list[static_cast<size_t>(gi)];
        int di = matched_det[static_cast<size_t>(gi)];

        FullscreenMonitorOption opt;
        opt.glfw_index = gi;
        opt.primary = (di >= 0) ? detected_monitors_[static_cast<size_t>(di)].primary : ge.is_glfw_primary;
        if (di >= 0) {
            opt.connector = detected_monitors_[static_cast<size_t>(di)].name;
        }

        std::string prefix = (count > 3)
            ? std::to_string(pos + 1)
            : ("Pantalla " + std::to_string(pos + 1));

        if (!opt.connector.empty() && opt.connector.size() <= 14) {
            opt.short_label = prefix + " · " + opt.connector;
        } else if (ge.raw_name.size() <= 12) {
            opt.short_label = prefix + " · " + ge.raw_name;
        } else if (ge.w > 0 && ge.h > 0) {
            opt.short_label = prefix + " · " + std::to_string(ge.w) + "x" + std::to_string(ge.h);
        } else {
            opt.short_label = prefix;
        }

        opt.detail_label = "Pantalla " + std::to_string(pos + 1);
        if (!opt.connector.empty()) {
            opt.detail_label += " — " + opt.connector;
            if (!ge.raw_name.empty() && !ascii_ieq(ge.raw_name, opt.connector)) {
                opt.detail_label += " (" + ge.raw_name + ")";
            }
        } else if (!ge.raw_name.empty()) {
            opt.detail_label += " — " + ge.raw_name;
        }
        if (ge.w > 0 && ge.h > 0) {
            opt.detail_label += " · " + std::to_string(ge.w) + "x" + std::to_string(ge.h);
            if (ge.hz > 0) opt.detail_label += " @ " + std::to_string(ge.hz) + "Hz";
        }
        if (opt.primary) {
            opt.detail_label += " [Principal]";
        }

        fs_monitors_.push_back(std::move(opt));
    }
}

int UIManager::detect_window_glfw_monitor_index() {
    if (!window_) return 0;
    int count = 0;
    GLFWmonitor** monitors = glfwGetMonitors(&count);
    if (!monitors || count <= 0) return 0;
    if (count == 1) return 0;

    if (static_cast<int>(fs_monitors_.size()) != count) {
        refresh_monitors();
    }

    const bool wayland = is_wayland_runtime();

    // 1. En X11, Windows y macOS usamos la superposición exacta del rectángulo de la ventana con cada monitor
    if (!wayland) {
        int wx = saved_win_x_, wy = saved_win_y_;
        int ww = saved_win_w_, wh = saved_win_h_;
        glfwGetWindowPos(window_, &wx, &wy);
        glfwGetWindowSize(window_, &ww, &wh);

        int best_gi = -1;
        long long best_area = 0;
        for (int i = 0; i < count; ++i) {
            int mx = 0, my = 0;
            glfwGetMonitorPos(monitors[i], &mx, &my);
            const GLFWvidmode* mode = glfwGetVideoMode(monitors[i]);
            if (!mode) continue;

            long long inter_w = std::max(0, std::min(wx + ww, mx + mode->width) - std::max(wx, mx));
            long long inter_h = std::max(0, std::min(wy + wh, my + mode->height) - std::max(wy, my));
            long long area = inter_w * inter_h;
            if (area > best_area) {
                best_area = area;
                best_gi = i;
            }
        }
        if (best_gi >= 0) return best_gi;

        // Si la ventana estaba parcialmente fuera de límites, elegir el monitor con centro más cercano
        long long win_cx = wx + ww / 2;
        long long win_cy = wy + wh / 2;
        long long best_dist = (1LL << 60);
        for (int i = 0; i < count; ++i) {
            int mx = 0, my = 0;
            glfwGetMonitorPos(monitors[i], &mx, &my);
            const GLFWvidmode* mode = glfwGetVideoMode(monitors[i]);
            if (!mode) continue;
            long long mcx = mx + mode->width / 2;
            long long mcy = my + mode->height / 2;
            long long d = (win_cx - mcx) * (win_cx - mcx) + (win_cy - mcy) * (win_cy - mcy);
            if (d < best_dist) {
                best_dist = d;
                best_gi = i;
            }
        }
        if (best_gi >= 0) return best_gi;
    }

    // 2. En Wayland (KDE Plasma KWin, Hyprland, Sway, Niri) consultamos la salida donde está activa la app
    auto match_conn_to_glfw = [&](std::string_view conn) -> int {
        if (conn.empty()) return -1;
        for (const auto& opt : fs_monitors_) {
            if (!opt.connector.empty() && opt.connector.size() == conn.size()) {
                bool eq = true;
                for (size_t k = 0; k < conn.size(); ++k) {
                    if (std::tolower(static_cast<unsigned char>(opt.connector[k])) !=
                        std::tolower(static_cast<unsigned char>(conn[k]))) {
                        eq = false;
                        break;
                    }
                }
                if (eq && opt.glfw_index >= 0 && opt.glfw_index < count) {
                    return opt.glfw_index;
                }
            }
        }
        return -1;
    };

    std::string active_conn = wallpaper_setter_.detect_active_monitor_name();
    if (!active_conn.empty()) {
        int found = match_conn_to_glfw(active_conn);
        if (found >= 0) return found;

        // Re-sincronizar monitores por si se conectó/reordenó una pantalla en caliente
        refresh_monitors();
        found = match_conn_to_glfw(active_conn);
        if (found >= 0) return found;
    }

    // 3. Fallback a salida con foco / monitor principal real del escritorio
    for (const auto& opt : fs_monitors_) {
        if (opt.primary && opt.glfw_index >= 0 && opt.glfw_index < count) {
            return opt.glfw_index;
        }
    }
    return 0;
}

void UIManager::switch_fullscreen_monitor(int glfw_idx) {
    if (!window_) return;
    int count = 0;
    GLFWmonitor** monitors = glfwGetMonitors(&count);
    if (!monitors || glfw_idx < 0 || glfw_idx >= count) return;

    GLFWmonitor* target = monitors[glfw_idx];
    const GLFWvidmode* mode = glfwGetVideoMode(target);
    if (!mode) return;

    if (is_monitor_fullscreen_ && active_fs_monitor_idx_ == glfw_idx &&
        glfwGetWindowMonitor(window_) == target) {
        return;
    }

    const bool wayland = is_wayland_runtime();
    if (!wayland && is_monitor_fullscreen_) {
        int mx = 0, my = 0;
        glfwGetMonitorPos(target, &mx, &my);
        glfwSetWindowMonitor(window_, nullptr, mx + 40, my + 40,
                             std::min(saved_win_w_, mode->width),
                             std::min(saved_win_h_, mode->height), 0);
        glfwPollEvents();
    }

    glfwSetWindowMonitor(window_, target, 0, 0, mode->width, mode->height, mode->refreshRate);
    is_monitor_fullscreen_ = true;
    active_fs_monitor_idx_ = glfw_idx;
    if (mode->width > 0 && mode->height > 0) {
        monitor_native_w_ = mode->width;
        monitor_native_h_ = mode->height;
    }
    extra_wakeup_frames_ = 12;
    glfwPostEmptyEvent();
}

void UIManager::set_monitor_fullscreen(bool enable) {
    if (!window_ || is_monitor_fullscreen_ == enable) {
        return;
    }

    const bool wayland = is_wayland_runtime();

    if (enable) {
        was_maximized_ = (glfwGetWindowAttrib(window_, GLFW_MAXIMIZED) == GLFW_TRUE);
        if (!wayland) {
            glfwGetWindowPos(window_, &saved_win_x_, &saved_win_y_);
        }
        glfwGetWindowSize(window_, &saved_win_w_, &saved_win_h_);

        int count = 0;
        (void)glfwGetMonitors(&count);
        if (static_cast<int>(fs_monitors_.size()) != count) {
            refresh_monitors();
        }

        int target_idx = detect_window_glfw_monitor_index();
        initial_fs_monitor_idx_ = target_idx;
        switch_fullscreen_monitor(target_idx);
    } else {
        // En Wayland, si el usuario cambió de monitor durante la pantalla completa,
        // devolver la superficie al monitor original donde estaba abierta la app antes de restaurar ventana
        if (wayland && initial_fs_monitor_idx_ >= 0 && active_fs_monitor_idx_ != initial_fs_monitor_idx_) {
            int count = 0;
            GLFWmonitor** monitors = glfwGetMonitors(&count);
            if (monitors && initial_fs_monitor_idx_ < count) {
                if (const GLFWvidmode* mode = glfwGetVideoMode(monitors[initial_fs_monitor_idx_])) {
                    glfwSetWindowMonitor(window_, monitors[initial_fs_monitor_idx_],
                                         0, 0, mode->width, mode->height, mode->refreshRate);
                }
            }
        }

        glfwSetWindowMonitor(window_, nullptr, saved_win_x_, saved_win_y_, saved_win_w_, saved_win_h_, 0);
        if (was_maximized_) {
            glfwMaximizeWindow(window_);
        }
        is_monitor_fullscreen_ = false;
        initial_fs_monitor_idx_ = -1;
        extra_wakeup_frames_ = 8;
        glfwPostEmptyEvent();
    }
}

void UIManager::load_window_icon() {
#if defined(__APPLE__)
    return;
#else
    if (!window_ || is_wayland_runtime()) {
        return;
    }
    fs::path assets = find_assets_dir();
    if (assets.empty()) return;

    std::vector<int> sizes = { 256, 128, 64, 48, 32, 16 };
    std::vector<GLFWimage> glfw_images;
    std::vector<unsigned char*> raw_pixels;

    for (int s : sizes) {
        fs::path p = assets / ("wallfinder-" + std::to_string(s) + ".png");
        if (!fs::exists(p)) continue;
        int w = 0, h = 0, channels = 0;
        unsigned char* px = stbi_load(p.string().c_str(), &w, &h, &channels, 4);
        if (px) {
            glfw_images.push_back({ w, h, px });
            raw_pixels.push_back(px);
        }
    }

    if (glfw_images.empty()) {
        fs::path master = assets / "wallfinder.png";
        if (fs::exists(master)) {
            int w = 0, h = 0, channels = 0;
            unsigned char* px = stbi_load(master.string().c_str(), &w, &h, &channels, 4);
            if (px) {
                glfw_images.push_back({ w, h, px });
                raw_pixels.push_back(px);
            }
        }
    }

    if (!glfw_images.empty()) {
        glfwSetWindowIcon(window_, static_cast<int>(glfw_images.size()), glfw_images.data());
    }

    for (unsigned char* px : raw_pixels) {
        stbi_image_free(px);
    }
#endif
}

void UIManager::load_brand_logo() {
    fs::path assets = find_assets_dir();
    if (assets.empty() || glfwGetCurrentContext() == nullptr) return;

    auto upload_logo_mipmapped = [](const fs::path& path, unsigned int& out_id, int& out_w, int& out_h) {
        if (!fs::exists(path)) return;
        int w = 0, h = 0, channels = 0;
        unsigned char* pixels = stbi_load(path.string().c_str(), &w, &h, &channels, 4);
        if (!pixels || w <= 0 || h <= 0) {
            if (pixels) stbi_image_free(pixels);
            return;
        }

        GLuint tex_id = 0;
        glGenTextures(1, &tex_id);
        glBindTexture(GL_TEXTURE_2D, tex_id);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);

        // Pirámide completa de mipmaps ponderada por alfa en CPU (sin halos al reducir 916x245 -> 26px)
        std::vector<unsigned char> cur(pixels, pixels + static_cast<size_t>(w) * static_cast<size_t>(h) * 4ULL);
        stbi_image_free(pixels);

        int cur_w = w;
        int cur_h = h;
        GLint level = 0;
        while (true) {
            glTexImage2D(GL_TEXTURE_2D, level, GL_RGBA, cur_w, cur_h, 0, GL_RGBA, GL_UNSIGNED_BYTE, cur.data());
            if (cur_w == 1 && cur_h == 1) break;

            int next_w = std::max(1, cur_w / 2);
            int next_h = std::max(1, cur_h / 2);
            std::vector<unsigned char> next(static_cast<size_t>(next_w) * static_cast<size_t>(next_h) * 4ULL);

            for (int y = 0; y < next_h; ++y) {
                int y0 = y * 2;
                int y1 = std::min(cur_h - 1, y0 + 1);
                for (int x = 0; x < next_w; ++x) {
                    int x0 = x * 2;
                    int x1 = std::min(cur_w - 1, x0 + 1);

                    const int sx[4] = { x0, x1, x0, x1 };
                    const int sy[4] = { y0, y0, y1, y1 };
                    float sum_a = 0.0f;
                    float wr = 0.0f, wg = 0.0f, wb = 0.0f;
                    float ur = 0.0f, ug = 0.0f, ub = 0.0f;
                    for (int k = 0; k < 4; ++k) {
                        const size_t idx = (static_cast<size_t>(sy[k]) * static_cast<size_t>(cur_w) + static_cast<size_t>(sx[k])) * 4ULL;
                        float r = static_cast<float>(cur[idx + 0]);
                        float g = static_cast<float>(cur[idx + 1]);
                        float b = static_cast<float>(cur[idx + 2]);
                        float a = static_cast<float>(cur[idx + 3]);
                        sum_a += a;
                        wr += r * a;
                        wg += g * a;
                        wb += b * a;
                        ur += r;
                        ug += g;
                        ub += b;
                    }

                    const size_t dst = (static_cast<size_t>(y) * static_cast<size_t>(next_w) + static_cast<size_t>(x)) * 4ULL;
                    if (sum_a > 0.5f) {
                        next[dst + 0] = static_cast<unsigned char>(std::clamp(std::round(wr / sum_a), 0.0f, 255.0f));
                        next[dst + 1] = static_cast<unsigned char>(std::clamp(std::round(wg / sum_a), 0.0f, 255.0f));
                        next[dst + 2] = static_cast<unsigned char>(std::clamp(std::round(wb / sum_a), 0.0f, 255.0f));
                    } else {
                        next[dst + 0] = static_cast<unsigned char>(std::clamp(std::round(ur * 0.25f), 0.0f, 255.0f));
                        next[dst + 1] = static_cast<unsigned char>(std::clamp(std::round(ug * 0.25f), 0.0f, 255.0f));
                        next[dst + 2] = static_cast<unsigned char>(std::clamp(std::round(ub * 0.25f), 0.0f, 255.0f));
                    }
                    next[dst + 3] = static_cast<unsigned char>(std::clamp(std::round(sum_a * 0.25f), 0.0f, 255.0f));
                }
            }

            cur = std::move(next);
            cur_w = next_w;
            cur_h = next_h;
            ++level;
        }

        glBindTexture(GL_TEXTURE_2D, 0);
        out_id = tex_id;
        out_w = w;
        out_h = h;
    };

    upload_logo_mipmapped(assets / "wallfinder_brand.png", logo_texture_id_, logo_width_, logo_height_);
    upload_logo_mipmapped(assets / "wallfinder_brand_light.png", logo_light_texture_id_, logo_light_width_, logo_light_height_);
}

void UIManager::check_for_updates_async() {
    if (!api_pool_) return;
    if (!Config::instance().check_updates_on_startup) return;

    std::string repo = Config::instance().github_repo;
    auto pool = api_pool_;
    api_pool_->enqueue_priority(TaskPriority::Low, false, [this, pool, repo]() {
        auto is_cancelled = [&pool]() -> bool {
            return !pool || pool->is_stopped();
        };
        if (is_cancelled()) return;

        VersionInfo info = VersionChecker::check_latest(repo, WF_APP_VERSION, 5, is_cancelled);
        if (is_cancelled()) return;

        if (info.check_completed && !info.check_failed) {
            update_checked_.store(true, std::memory_order_release);
            if (info.update_available) {
                {
                    std::lock_guard<std::mutex> lock(update_mutex_);
                    latest_version_tag_ = info.latest_version;
                    release_url_ = info.release_url;
                }
                update_available_.store(true, std::memory_order_release);
                glfwPostEmptyEvent();
            }
        }
    });
}

void UIManager::setup_style_metrics() {
    ImGuiStyle& style = ImGui::GetStyle();
    style.FontSizeBase = theme::kFontBase;

    style.WindowRounding = 14.0f;
    style.ChildRounding = theme::kRadius;
    style.FrameRounding = theme::kControlH * 0.5f;
    style.PopupRounding = 12.0f;
    style.ScrollbarRounding = 8.0f;
    style.GrabRounding = 8.0f;
    style.TabRounding = 10.0f;

    style.WindowPadding = ImVec2(20.0f, 16.0f);
    style.FramePadding = ImVec2(16.0f, 9.0f);
    style.ItemSpacing = ImVec2(10.0f, 10.0f);
    style.ItemInnerSpacing = ImVec2(8.0f, 6.0f);
    style.CellPadding = ImVec2(16.0f, 0.0f);
    style.ScrollbarSize = 8.0f;
    style.WindowBorderSize = 0.0f;
    style.ChildBorderSize = 1.0f;
    style.FrameBorderSize = 1.0f;
    style.PopupBorderSize = 1.0f;
    style.SeparatorTextBorderSize = 1.0f;
    style.WindowTitleAlign = ImVec2(0.5f, 0.5f);
    style.SelectableTextAlign = ImVec2(0.0f, 0.5f);
}

void UIManager::sync_style_colors() {
    ImGuiStyle& style = ImGui::GetStyle();
    using namespace theme;
    ImVec4* c = style.Colors;
    c[ImGuiCol_Text]                 = v4(kText);
    c[ImGuiCol_TextDisabled]         = v4(kTextSubtle);
    c[ImGuiCol_WindowBg]             = v4(kBg);
    c[ImGuiCol_ChildBg]              = ImVec4(0, 0, 0, 0);
    ImVec4 pop_bg = v4(kSurface);
    pop_bg.w = 0.985f;
    c[ImGuiCol_PopupBg]              = pop_bg;
    c[ImGuiCol_Border]               = v4(kBorder);
    c[ImGuiCol_BorderShadow]         = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_FrameBg]              = v4(kSurface2);
    c[ImGuiCol_FrameBgHovered]       = v4(kSurface3);
    c[ImGuiCol_FrameBgActive]        = v4(kSurface3);
    c[ImGuiCol_TitleBg]              = v4(kSurface);
    c[ImGuiCol_TitleBgActive]        = v4(kSurface);
    c[ImGuiCol_TitleBgCollapsed]     = v4(kSurface);
    c[ImGuiCol_MenuBarBg]            = v4(kSurface);
    c[ImGuiCol_ScrollbarBg]          = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_ScrollbarGrab]        = v4(is_light_theme() ? IM_COL32(25, 25, 30, 42) : IM_COL32(255, 255, 255, 28));
    c[ImGuiCol_ScrollbarGrabHovered] = v4(is_light_theme() ? IM_COL32(25, 25, 30, 76) : IM_COL32(255, 255, 255, 52));
    c[ImGuiCol_ScrollbarGrabActive]  = v4(kAccentRing);
    c[ImGuiCol_CheckMark]            = v4(kAccent);
    c[ImGuiCol_SliderGrab]           = v4(kAccent);
    c[ImGuiCol_SliderGrabActive]     = v4(kAccentHover);
    c[ImGuiCol_Button]               = v4(kSurface2);
    c[ImGuiCol_ButtonHovered]        = v4(kSurface3);
    c[ImGuiCol_ButtonActive]         = v4(kSurface3);
    c[ImGuiCol_Header]               = v4(kAccentSoft);
    c[ImGuiCol_HeaderHovered]        = v4(kAccentSoftH);
    c[ImGuiCol_HeaderActive]         = v4(kAccentRing);
    c[ImGuiCol_Separator]            = v4(kBorder);
    c[ImGuiCol_SeparatorHovered]     = v4(kBorderHi);
    c[ImGuiCol_SeparatorActive]      = v4(kAccentRing);
    c[ImGuiCol_ResizeGrip]           = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_ResizeGripHovered]    = v4(kAccentSoft);
    c[ImGuiCol_ResizeGripActive]     = v4(kAccentRing);
    c[ImGuiCol_TableBorderLight]     = v4(kBorder);
    c[ImGuiCol_TableBorderStrong]    = v4(kBorder);
    c[ImGuiCol_ModalWindowDimBg]     = ImVec4(0.02f, 0.02f, 0.04f, 0.75f);
    c[ImGuiCol_NavCursor]            = v4(kAccentRing);
    c[ImGuiCol_TextSelectedBg]       = v4(kAccentSoftH);
}

SearchQuery UIManager::build_query(int page) const {
    SearchQuery query;
    query.page = page;
    query.resolution_at_least = resolution_at_least_;
    query.hide_ai_art = hide_ai_art_;
    if (only_png_) {
        query.file_type = "png";
    }

    std::string full_keywords = translate_keywords_smart(search_text_);

    // Etiquetas temáticas combinables con sintaxis exacta de Wallhaven (+tag / +"tag compuesto")
    std::vector<std::string> thematic_tags;
    if (cat_nature_)       thematic_tags.push_back("+landscape");
    if (cat_gaming_)       thematic_tags.push_back("+\"video games\"");
    if (cat_cyberpunk_)    thematic_tags.push_back("+cyberpunk");
    if (cat_digital_art_)  thematic_tags.push_back("+\"digital art\"");
    if (cat_space_)        thematic_tags.push_back("+space");
    if (cat_vehicles_)     thematic_tags.push_back("+car");
    if (cat_fantasy_)      thematic_tags.push_back("+fantasy");
    if (cat_minimalism_)   thematic_tags.push_back("+minimalism");
    if (cat_animals_)      thematic_tags.push_back("+animals");
    if (cat_architecture_) thematic_tags.push_back("+architecture");

    for (const auto& tag : thematic_tags) {
        if (!full_keywords.empty()) full_keywords += " ";
        full_keywords += tag;
    }
    query.keywords = full_keywords;
    query.purity = cat_sketchy_ ? "110" : "100";

    switch (selected_resolution_idx_) {
        case 1:
            query.resolution = ResolutionFilter::CUSTOM;
            query.custom_resolution = std::to_string(monitor_native_w_) + "x" + std::to_string(monitor_native_h_);
            break;
        case 2: query.resolution = ResolutionFilter::FHD_1080P; break;
        case 3: query.resolution = ResolutionFilter::QHD_1440P; break;
        case 4: query.resolution = ResolutionFilter::UHD_4K; break;
        case 5: query.resolution = ResolutionFilter::ULTRAWIDE_21_9; break;
        case 6: query.resolution = ResolutionFilter::CUSTOM; query.custom_resolution = custom_resolution_; break;
        case 0:
        default: query.resolution = ResolutionFilter::ANY; break;
    }

    // Multi-selección nativa de relaciones de aspecto separadas por coma (ej. "16x9,16x10")
    if (!selected_ratios_.empty()) {
        std::string r_joined;
        for (size_t i = 0; i < selected_ratios_.size(); ++i) {
            if (i > 0) r_joined += ",";
            r_joined += selected_ratios_[i];
        }
        query.ratio = r_joined;
    }

    std::string cats;
    cats += (cat_general_ ? '1' : '0');
    cats += (cat_anime_ ? '1' : '0');
    cats += (cat_people_ ? '1' : '0');
    if (cats == "000") cats = "111";
    query.categories = cats;

    int sort = std::clamp(selected_sort_idx_, 0, kNumSortOptions - 1);
    query.sorting = kSortOptions[sort].key;
    int tr_idx = std::clamp(selected_top_range_idx_, 0, kNumTopRanges - 1);
    query.top_range = kTopRanges[tr_idx].api_val;
    if (query.sorting == "random" && page > 1) {
        query.random_seed = active_random_seed_;
    }

    // Paleta Multi-Color (1 a 5 colores) + colores excluidos
    for (int idx : selected_color_indices_) {
        if (idx > 0 && idx < kNumColorPresets) {
            query.palette_colors.push_back(kColorPresets[idx].hex);
        }
    }
    for (int idx : excluded_color_indices_) {
        if (idx > 0 && idx < kNumColorPresets) {
            query.excluded_colors.push_back(kColorPresets[idx].hex);
        }
    }
    query.palette_strict = palette_strict_;

    if (!query.palette_colors.empty()) {
        query.color = color::pick_best_api_color(query.palette_colors);
        if (query.palette_colors.size() >= 2) {
            query.color_secondary = query.palette_colors[1];
            query.combine_colors = true;
        }
    } else {
        const char* temp_keys[] = { "", "warm", "cool", "mono" };
        if (selected_temp_idx_ > 0 && selected_temp_idx_ < 4) {
            query.color_temperature = temp_keys[selected_temp_idx_];
        }
    }

    const char* lum_keys[] = { "", "dark", "bright" };
    if (selected_lum_idx_ > 0 && selected_lum_idx_ < 3) {
        query.luminance = lum_keys[selected_lum_idx_];
    }

    return query;
}

void UIManager::reset_filters() {
    selected_resolution_idx_ = 0;
    selected_ratios_.clear();
    hide_ai_art_ = false;
    only_png_ = false;
    cat_general_ = true;
    cat_anime_ = true;
    cat_people_ = true;
    cat_sketchy_ = false;
    clear_thematic_categories();
    selected_sort_idx_ = 0;
    selected_top_range_idx_ = 5;
    selected_temp_idx_ = 0;
    selected_lum_idx_ = 0;
    selected_color_indices_.clear();
    excluded_color_indices_.clear();
    palette_strict_ = true;
    if (std::string_view(search_text_).rfind("like:", 0) == 0) {
        search_text_[0] = '\0';
    }
    save_user_preferences();
}

void UIManager::trigger_search(bool reset, bool immediate) {
    if (active_tab_ != ActiveTab::Explore) {
        refresh_local_tab_items();
        return;
    }

    if (!reset) {
        load_more();
        return;
    }

    if (immediate) {
        search_pending_ = false;
        execute_search(true);
    } else {
        search_pending_reset_ = true;
        // Espera suave ligeramente más holgada con el panel de filtros abierto para combinar varios colores sin parpadeos
        int delay_ms = show_filters_ ? 380 : 220;
        search_debounce_deadline_ = std::chrono::steady_clock::now() + std::chrono::milliseconds(delay_ms);
        search_pending_ = true;
    }
}

void UIManager::process_pending_search() {
    if (!search_pending_.load()) {
        return;
    }

    auto now = std::chrono::steady_clock::now();
    if (now >= search_debounce_deadline_) {
        search_pending_ = false;
        execute_search(search_pending_reset_.load());
    }
}

void UIManager::execute_search(bool reset) {
    if (active_tab_ != ActiveTab::Explore) {
        refresh_local_tab_items();
        return;
    }

    if (!reset) {
        load_more();
        return;
    }

    unsigned gen = ++search_generation_;
    is_searching_ = true;
    is_loading_more_ = false;
    has_more_ = true;
    next_page_ = 2;
    active_random_seed_.clear();
    scroll_grid_to_top_ = true;
    smooth_scroll_to_top_ = false;

    {
        std::lock_guard<std::mutex> lock(items_mutex_);
        last_search_error_.clear();
        last_search_was_rate_limit_ = false;
        items_.clear();
        loaded_item_ids_.clear();
        items_snapshot_ = std::make_shared<const std::vector<WallpaperItem>>();
    }
    trigger_grid_fade();

    SearchQuery query = build_query(1);
    auto pool = api_pool_ ? api_pool_ : thread_pool_;
    pool->enqueue_priority(TaskPriority::High, true, [this, pool, query, gen]() {
        auto is_cancelled = [this, pool, gen]() -> bool {
            return gen != search_generation_.load() || !pool || pool->is_stopped();
        };
        if (is_cancelled()) {
            return;
        }

        SearchPage page = provider_->search_page(query, is_cancelled);
        if (is_cancelled()) {
            return;
        }

        size_t total_count = 0;
        {
            std::lock_guard<std::mutex> lock(items_mutex_);
            if (!page.random_seed.empty()) {
                active_random_seed_ = page.random_seed;
            }
            for (auto& item : page.items) {
                if (loaded_item_ids_.insert(item.id).second) {
                    items_.push_back(std::move(item));
                }
            }
            items_snapshot_ = std::make_shared<const std::vector<WallpaperItem>>(items_);
            total_count = items_.size();

            if (page.http_status == 429) {
                last_search_was_rate_limit_ = true;
                last_search_error_ = "Límite temporal de Wallhaven (429). Espera unos segundos e inténtalo de nuevo.";
            } else if (total_count == 0 && !page.error_message.empty()) {
                last_search_was_rate_limit_ = false;
                last_search_error_ = page.error_message;
            } else {
                last_search_was_rate_limit_ = false;
                last_search_error_.clear();
            }
        }

        next_page_ = page.next_page;
        has_more_ = page.has_more;
        is_searching_ = false;
        grid_results_version_.fetch_add(1, std::memory_order_release);

        if (page.http_status == 429) {
            show_overlay_toast("Límite de peticiones de Wallhaven (429). Espera unos segundos…", ToastKind::Warning, 4.5f, true, false);
        } else if (total_count == 0 && !page.error_message.empty()) {
            show_overlay_toast("Error de conexión: " + page.error_message, ToastKind::Error, 4.5f, true, false);
        } else {
            dismiss_toast();
        }
        glfwPostEmptyEvent();
    });
}

void UIManager::load_more() {
    if (active_tab_ != ActiveTab::Explore) {
        return;
    }
    if (is_searching_.load() || is_loading_more_.load() || !has_more_.load()) {
        return;
    }

    auto now = std::chrono::steady_clock::now();
    if (now - last_load_more_time_ < std::chrono::milliseconds(700)) {
        return;
    }
    last_load_more_time_ = now;

    is_loading_more_ = true;
    unsigned gen = search_generation_.load();
    SearchQuery query;
    {
        std::lock_guard<std::mutex> lock(items_mutex_);
        query = build_query(next_page_.load());
    }

    auto pool = api_pool_ ? api_pool_ : thread_pool_;
    pool->enqueue_priority(TaskPriority::Normal, false, [this, pool, query, gen]() {
        auto is_cancelled = [this, pool, gen]() -> bool {
            return gen != search_generation_.load() || !pool || pool->is_stopped();
        };
        if (is_cancelled()) {
            is_loading_more_ = false;
            return;
        }

        SearchPage page = provider_->search_page(query, is_cancelled);
        if (is_cancelled()) {
            is_loading_more_ = false;
            return;
        }

        size_t new_added = 0;
        {
            std::lock_guard<std::mutex> lock(items_mutex_);
            if (!page.random_seed.empty()) {
                active_random_seed_ = page.random_seed;
            }
            for (auto& item : page.items) {
                if (loaded_item_ids_.insert(item.id).second) {
                    items_.push_back(std::move(item));
                    ++new_added;
                }
            }
            if (new_added > 0) {
                items_snapshot_ = std::make_shared<const std::vector<WallpaperItem>>(items_);
            }
        }

        next_page_ = page.next_page;
        has_more_ = page.has_more;
        is_loading_more_ = false;

        if (page.http_status == 429) {
            show_overlay_toast("Límite de peticiones de Wallhaven (429). Espera unos segundos…", ToastKind::Warning, 4.5f, true, true);
        } else if (!page.error_message.empty()) {
            show_overlay_toast("Error al cargar más fondos: " + page.error_message, ToastKind::Error, 4.5f, true, true);
        }
        glfwPostEmptyEvent();
    });
}

void UIManager::show_toast(const std::string& message, bool is_success, float duration_seconds) {
    show_overlay_toast(message, is_success ? ToastKind::Success : ToastKind::Error, duration_seconds, false, false);
}

void UIManager::show_overlay_toast(
    const std::string& message,
    ToastKind kind,
    float duration_seconds,
    bool show_retry,
    bool retry_is_load_more
) {
    auto now = std::chrono::steady_clock::now();
    {
        std::lock_guard<std::mutex> lock(toast_mutex_);
        toast_.active = !message.empty();
        toast_.message = message;
        toast_.kind = kind;
        toast_.show_retry = show_retry;
        toast_.retry_is_load_more = retry_is_load_more;
        toast_.created_at = now;
        toast_.expires_at = now + std::chrono::milliseconds(static_cast<int>(std::clamp(duration_seconds, 1.0f, 10.0f) * 1000.0f));
    }
    if (window_) {
        glfwPostEmptyEvent();
    }
}

void UIManager::dismiss_toast() {
    {
        std::lock_guard<std::mutex> lock(toast_mutex_);
        toast_.active = false;
        toast_.message.clear();
        toast_.show_retry = false;
    }
}

void UIManager::run() {
    if (!window_) {
        return;
    }

    int keep_awake_frames = 4;

    while (!glfwWindowShouldClose(window_)) {
        check_auto_rotation();
        process_pending_picked_directory();

        if (glfwGetWindowAttrib(window_, GLFW_ICONIFIED) == GLFW_TRUE) {
            glfwWaitEventsTimeout(0.5);
            keep_awake_frames = 2;
            continue;
        }

        bool any_card_applying = false;
        {
            std::lock_guard<std::mutex> lock(applying_mutex_);
            any_card_applying = !applying_ids_.empty();
        }

        bool toast_fading = false;
        double toast_wait_sec = 0.25;
        {
            std::lock_guard<std::mutex> lock(toast_mutex_);
            if (toast_.active) {
                auto now = std::chrono::steady_clock::now();
                if (now >= toast_.expires_at) {
                    toast_fading = true; // fade-out activo hasta que termine
                } else {
                    float since_open = std::chrono::duration<float>(now - toast_.created_at).count();
                    if (since_open < 0.20f) {
                        toast_fading = true; // fade-in inicial
                    } else {
                        double rem = std::chrono::duration<double>(toast_.expires_at - now).count();
                        toast_wait_sec = std::clamp(rem + 0.015, 0.02, 0.25);
                    }
                }
            }
        }

        const bool has_async_work =
            is_searching_.load(std::memory_order_relaxed) ||
            is_loading_more_.load(std::memory_order_relaxed) ||
            search_pending_.load(std::memory_order_relaxed) ||
            preview_modal_.is_busy() ||
            any_card_applying ||
            (texture_cache_ && (texture_cache_->pending_count() > 0 || texture_cache_->in_flight_count() > 0));

        const bool had_ui_anim = theme::consume_animating_flag();
        if (extra_wakeup_frames_ > 0) {
            keep_awake_frames = std::max(keep_awake_frames, extra_wakeup_frames_);
            extra_wakeup_frames_ = 0;
        }

        if (has_async_work || had_ui_anim || pending_theme_refresh_ || theme_fade_active_ ||
            grid_fade_active_ || smooth_scroll_to_top_ || toast_fading || keep_awake_frames > 0) {
            glfwPollEvents();
            if (has_async_work || had_ui_anim || pending_theme_refresh_ || theme_fade_active_ ||
                grid_fade_active_ || smooth_scroll_to_top_ || toast_fading) {
                keep_awake_frames = 3;
            } else {
                --keep_awake_frames;
            }
        } else {
            double wait_sec = toast_wait_sec;
            if (Config::instance().slideshow_interval_minutes > 0) {
                auto now = std::chrono::steady_clock::now();
                if (next_auto_rotate_time_ > now) {
                    double rem_rot = std::chrono::duration<double>(next_auto_rotate_time_ - now).count();
                    wait_sec = std::min(wait_sec, std::max(0.05, rem_rot));
                }
            }
            if (preview_modal_.needs_hud_idle_timer()) {
                wait_sec = std::min(wait_sec, 0.12);
            }
            glfwWaitEventsTimeout(wait_sec);
            keep_awake_frames = 2;
        }

        if (texture_cache_) {
            texture_cache_->advance_frame();
            texture_cache_->process_pending_uploads(8);
        }
        process_pending_search();

        // Aplicar cambios de tema/color ANTES de NewFrame() con la pila de estilos limpia (cero temblores)
        if (pending_theme_refresh_) {
            bool persist = pending_theme_persist_;
            bool animate = pending_theme_animate_;
            pending_theme_refresh_ = false;
            pending_theme_persist_ = false;
            pending_theme_animate_ = false;

            if (animate) {
                theme_fade_from_ = theme::capture_palette();
                apply_visual_theme_from_config(persist);
                theme_fade_to_ = theme::capture_palette();
                theme_fade_start_ = std::chrono::steady_clock::now();
                theme_fade_active_ = true;
                theme::apply_interpolated_palette(theme_fade_from_, theme_fade_to_, 0.0f);
                sync_style_colors();
                theme::mark_animating();
            } else {
                theme_fade_active_ = false;
                apply_visual_theme_from_config(persist);
            }
        }

        if (theme_fade_active_) {
            float elapsed = std::chrono::duration<float>(
                std::chrono::steady_clock::now() - theme_fade_start_
            ).count();
            float u = std::clamp(elapsed / std::max(0.05f, theme_fade_duration_), 0.0f, 1.0f);
            // Curva cúbica suave (ease-out) para transición sedosa entre temas predefinidos
            float inv = 1.0f - u;
            float ease = 1.0f - inv * inv * inv;
            theme::apply_interpolated_palette(theme_fade_from_, theme_fade_to_, ease);
            sync_style_colors();
            if (u >= 1.0f) {
                theme_fade_active_ = false;
            } else {
                theme::mark_animating();
            }
        }

        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();

        render_ui();

        ImGui::Render();
        int display_w = 0, display_h = 0;
        glfwGetFramebufferSize(window_, &display_w, &display_h);
        if (display_w > 0 && display_h > 0) {
            glViewport(0, 0, display_w, display_h);
            ImVec4 bg = theme::v4(theme::kBg);
            glClearColor(bg.x, bg.y, bg.z, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT);
            ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
            glfwSwapBuffers(window_);
        }
    }
}

void UIManager::render_ui() {
    ImGuiIO& io = ImGui::GetIO();

    if (io.KeyCtrl) {
        if (ImGui::IsKeyPressed(ImGuiKey_Equal) || ImGui::IsKeyPressed(ImGuiKey_KeypadAdd)) {
            card_zoom_width_ = std::min(kZoomMax, card_zoom_width_ + kZoomStep);
        }
        if (ImGui::IsKeyPressed(ImGuiKey_Minus) || ImGui::IsKeyPressed(ImGuiKey_KeypadSubtract)) {
            card_zoom_width_ = std::max(kZoomMin, card_zoom_width_ - kZoomStep);
        }
        if (ImGui::IsKeyPressed(ImGuiKey_0) || ImGui::IsKeyPressed(ImGuiKey_Keypad0)) {
            card_zoom_width_ = kZoomDefault;
        }
        if (io.MouseWheel != 0.0f) {
            card_zoom_width_ = std::clamp(card_zoom_width_ + io.MouseWheel * 20.0f, kZoomMin, kZoomMax);
        }
        if (ImGui::IsKeyPressed(ImGuiKey_F) && !preview_modal_.is_open()) {
            focus_search_ = true;
        }
        // Atajos rápidos de pestañas: Ctrl+1 Explorar, Ctrl+2 Favoritos, Ctrl+3 Descargados
        if (ImGui::IsKeyPressed(ImGuiKey_1) && !preview_modal_.is_open()) {
            switch_tab(ActiveTab::Explore);
        }
        if (ImGui::IsKeyPressed(ImGuiKey_2) && !preview_modal_.is_open()) {
            switch_tab(ActiveTab::Favorites);
        }
        if (ImGui::IsKeyPressed(ImGuiKey_3) && !preview_modal_.is_open()) {
            switch_tab(ActiveTab::Downloads);
        }
        // Atajo global Ctrl+Z para restaurar el fondo anterior
        if (!io.WantTextInput && !has_pending_delete_ && ImGui::IsKeyPressed(ImGuiKey_Z, false)) {
            if (LibraryManager::instance().can_undo_applied()) {
                undo_last_wallpaper_async();
            }
        }
    }
    if (!io.WantTextInput && !io.KeyCtrl && !io.KeyAlt && !preview_modal_.is_open() && !has_pending_delete_) {
        if (!io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_Slash)) {
            focus_search_ = true;
        } else if ((io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_Slash, false)) || ImGui::IsKeyPressed(ImGuiKey_F1, false)) {
            request_shortcuts_popup_ = true;
        }
    }

    if (preview_modal_.is_fullscreen() != is_monitor_fullscreen_) {
        set_monitor_fullscreen(preview_modal_.is_fullscreen());
    }

    if (preview_modal_.is_open() && !preview_modal_.is_fullscreen() && ImGui::IsKeyPressed(ImGuiKey_Escape)) {
        preview_modal_.close(texture_cache_.get());
    } else if (show_filters_ && !preview_modal_.is_open() && !io.WantTextInput && ImGui::IsKeyPressed(ImGuiKey_Escape)) {
        show_filters_ = false;
    }

    ImGuiViewport* viewport = ImGui::GetMainViewport();
    const bool filters_pinned = is_filters_pinned_active(viewport->WorkSize.x);
    const float pinned_drawer_w = std::clamp(viewport->WorkSize.x * 0.30f, 360.0f, 412.0f);
    const float main_win_w = filters_pinned
        ? std::max(600.0f, viewport->WorkSize.x - pinned_drawer_w - 12.0f)
        : viewport->WorkSize.x;

    ImGui::SetNextWindowPos(viewport->WorkPos);
    ImGui::SetNextWindowSize(ImVec2(main_win_w, viewport->WorkSize.y));

    const float outer_pad_x = (viewport->WorkSize.x < 920.0f) ? 14.0f : 22.0f;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(outer_pad_x, 14.0f));

    ImGuiWindowFlags window_flags = ImGuiWindowFlags_NoDecoration |
                                    ImGuiWindowFlags_NoMove |
                                    ImGuiWindowFlags_NoResize |
                                    ImGuiWindowFlags_NoSavedSettings |
                                    ImGuiWindowFlags_NoBringToFrontOnFocus;

    ImGui::Begin("MainWindow", nullptr, window_flags);
    ImGui::PopStyleVar(3);

    // 1. Barra superior responsiva (1 fila en pantalla ancha, 2 filas limpias en ventana compacta)
    render_top_bar();

    // 2. Tira calmada de chips activos o ambientes rápidos (la cuadrícula nunca salta al abrir el drawer de filtros)
    render_active_chips_bar();

    // 3. Cuadrícula desplazable
    const float status_bar_height = 36.0f;
    float content_height = std::max(80.0f, ImGui::GetContentRegionAvail().y - status_bar_height - 10.0f);

    const ImVec2 grid_region_min = ImGui::GetCursorScreenPos();
    const ImVec2 grid_region_max(grid_region_min.x + ImGui::GetContentRegionAvail().x, grid_region_min.y + content_height);

    const uint64_t cur_grid_ver = grid_results_version_.load(std::memory_order_acquire);
    if (cur_grid_ver != last_seen_grid_version_) {
        last_seen_grid_version_ = cur_grid_ver;
        trigger_grid_fade();
    }

    float grid_fade_alpha = 1.0f;
    if (grid_fade_active_) {
        float elapsed = std::chrono::duration<float>(
            std::chrono::steady_clock::now() - grid_fade_start_
        ).count();
        float u = std::clamp(elapsed / 0.15f, 0.0f, 1.0f);
        float inv = 1.0f - u;
        grid_fade_alpha = 1.0f - inv * inv * inv;
        if (u >= 1.0f) {
            grid_fade_active_ = false;
            grid_fade_alpha = 1.0f;
        } else {
            theme::mark_animating();
        }
    }

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(2.0f, 6.0f));
    ImGui::BeginChild("ScrollableGridRegion", ImVec2(0, content_height), ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar();
    {
        if (scroll_grid_to_top_) {
            ImGui::SetScrollY(0.0f);
            grid_view_.reset_focus();
            scroll_grid_to_top_ = false;
            smooth_scroll_to_top_ = false;
        } else if (smooth_scroll_to_top_) {
            if (io.MouseWheel != 0.0f) {
                smooth_scroll_to_top_ = false;
            } else {
                float cur_sy = ImGui::GetScrollY();
                if (cur_sy <= 1.5f) {
                    ImGui::SetScrollY(0.0f);
                    smooth_scroll_to_top_ = false;
                } else {
                    float dt = std::min(io.DeltaTime, 0.05f);
                    float next_sy = cur_sy * std::exp(-dt * 14.0f);
                    ImGui::SetScrollY(next_sy <= 1.5f ? 0.0f : next_sy);
                    theme::mark_animating();
                }
            }
        }

        std::shared_ptr<const std::vector<WallpaperItem>> snapshot;
        std::string err_copy;
        bool rate_limit_copy = false;
        {
            std::lock_guard<std::mutex> lock(items_mutex_);
            snapshot = items_snapshot_;
            err_copy = last_search_error_;
            rate_limit_copy = last_search_was_rate_limit_;
        }
        static const std::vector<WallpaperItem> kEmptyItems;
        const auto& items_ref = snapshot ? *snapshot : kEmptyItems;

        const bool has_filters = (get_active_filter_count() > 0 || search_text_[0] != '\0');
        const bool relax_avail = (active_tab_ == ActiveTab::Explore) && can_relax_palette();

        EmptyStateKind empty_kind = EmptyStateKind::NoResults;
        std::string empty_title = "No se encontraron fondos de pantalla";
        std::string empty_sub = "Prueba buscando con otros términos o ajustando los filtros activos.";

        if (active_tab_ == ActiveTab::Favorites && LibraryManager::instance().favorites_count() == 0) {
            empty_kind = EmptyStateKind::EmptyFavorites;
            empty_title = "Aún no tienes fondos favoritos";
            empty_sub = "Pulsa el icono ♥ sobre cualquier fondo en Explorar para guardarlo aquí incluso sin conexión.";
        } else if (active_tab_ == ActiveTab::Downloads && cached_downloads_count_ == 0) {
            empty_kind = EmptyStateKind::EmptyDownloads;
            empty_title = "Tu carpeta de fondos está vacía";
            empty_sub = "Los fondos que guardes o apliques aparecerán automáticamente en esta pestaña.";
        } else if (active_tab_ == ActiveTab::Explore && !err_copy.empty()) {
            empty_kind = EmptyStateKind::NetworkError;
            empty_title = rate_limit_copy ? "Límite temporal de peticiones (429)" : "No se pudieron cargar los resultados";
            empty_sub = err_copy;
        } else if (has_filters) {
            empty_kind = EmptyStateKind::TooManyFilters;
            empty_title = relax_avail ? "Demasiados filtros activos" : "Sin coincidencias con estos filtros";
            empty_sub = relax_avail
                ? "Esta combinación de colores o restricciones es muy exigente. Puedes relajar la paleta o limpiar los filtros."
                : "Prueba quitando algún filtro o cambiando las palabras clave de búsqueda.";
        }

        GridCallbacks gcb;
        gcb.on_item_click = [this, snapshot](const WallpaperItem& item, size_t idx) {
            preview_modal_.open(item, snapshot, idx, provider_, api_pool_);
        };
        gcb.on_quick_apply = [this](const WallpaperItem& item) {
            quick_apply_item_async(item);
        };
        gcb.on_quick_save = [this](const WallpaperItem& item) {
            quick_save_item_async(item);
        };
        gcb.on_toggle_favorite = [this](const WallpaperItem& item) {
            toggle_favorite_item(item);
        };
        gcb.on_find_similar = [this](const WallpaperItem& item) {
            search_similar_to(item);
        };
        if (active_tab_ == ActiveTab::Downloads) {
            gcb.on_delete_local = [this](const WallpaperItem& item) {
                pending_delete_item_ = item;
                has_pending_delete_ = true;
                request_delete_popup_ = true;
            };
        }
        if (relax_avail) {
            gcb.on_relax_palette = [this]() {
                relax_palette_filters();
            };
            gcb.relax_palette_tooltip = relax_palette_tooltip();
        }
        if (has_filters) {
            gcb.on_reset_filters = [this]() {
                search_text_[0] = '\0';
                reset_filters();
                trigger_search(true, true);
            };
        }
        if (active_tab_ == ActiveTab::Explore && !err_copy.empty()) {
            gcb.on_retry_search = [this]() {
                trigger_search(true, true);
            };
        }
        gcb.on_scroll_to_top = [this]() {
            smooth_scroll_to_top_ = true;
            theme::mark_animating();
        };
        gcb.is_applying_id = [this](const std::string& id) {
            std::lock_guard<std::mutex> lock(applying_mutex_);
            return applying_ids_.find(id) != applying_ids_.end();
        };

        const bool grid_kb_enabled = !preview_modal_.is_open() && (!show_filters_ || filters_pinned) && !has_pending_delete_;
        ImDrawList* grid_dl = ImGui::GetWindowDrawList();
        const int grid_vtx_start = grid_dl->VtxBuffer.Size;
        grid_view_.render(
            items_ref,
            *texture_cache_,
            card_zoom_width_,
            is_searching_.load(),
            is_loading_more_.load(),
            has_more_.load(),
            empty_title.c_str(),
            empty_sub.c_str(),
            gcb,
            Config::instance().clean_gallery_view,
            grid_kb_enabled,
            empty_kind
        );
        if (grid_fade_alpha < 0.999f) {
            theme::FadeDrawListVerts(grid_dl, grid_vtx_start, grid_fade_alpha);
        }

        if (active_tab_ == ActiveTab::Explore) {
            float scroll_y = ImGui::GetScrollY();
            float scroll_max_y = ImGui::GetScrollMaxY();
            bool near_end = scroll_max_y > 40.0f && scroll_y >= scroll_max_y - 600.0f;
            bool underfilled = scroll_max_y <= 40.0f && !items_ref.empty();
            if (near_end || underfilled) {
                load_more();
            }
        }
    }
    ImGui::EndChild();

    ImGui::Dummy(ImVec2(0.0f, 2.0f));

    // 4. Barra de estado + Popovers de Confort Visual y Escritorio / Automatización
    render_status_bar();

    // 5. Visor de detalle tipo galería y Pantalla Completa Zen
    ModalCallbacks mcb;
    mcb.toast_cb = [this](const std::string& msg, bool ok) { show_toast(msg, ok); };
    mcb.on_tag_click = [this](const std::string& tag, bool excl) { apply_tag_filter(tag, excl); };
    mcb.on_uploader_click = [this](const std::string& up) {
        active_tab_ = ActiveTab::Explore;
        clear_thematic_categories();
        std::snprintf(search_text_, sizeof(search_text_), "@%s", up.c_str());
        trigger_search(true, true);
    };
    mcb.on_color_click = [this](const std::string& hex) { select_closest_color_preset(hex); };
    mcb.on_find_similar = [this](const WallpaperItem& item) { search_similar_to(item); };
    mcb.on_toggle_favorite = [this](const WallpaperItem& item) { toggle_favorite_item(item); };
    mcb.on_wallpaper_applied = [this](const std::filesystem::path& saved_path, const WallpaperItem& item) {
        LibraryManager::instance().record_applied(saved_path, item.id, Config::instance().target_monitor);
        cached_downloads_count_ = LibraryManager::instance().scan_downloaded_wallpapers(Config::instance().wallpaper_dir).size();
    };
    mcb.fs_monitors = &fs_monitors_;
    mcb.active_fs_monitor_glfw_index = active_fs_monitor_idx_;
    mcb.on_switch_fs_monitor = [this](int gi) { switch_fullscreen_monitor(gi); };

    preview_modal_.render(*texture_cache_, wallpaper_setter_, *thread_pool_, mcb);

    render_delete_confirm_modal();

    ImGui::End();

    // 6. Overlay toast efímero sobre el borde inferior de la galería (cero ruido en reposo)
    if (!preview_modal_.is_fullscreen()) {
        render_gallery_toast_overlay(grid_region_min, grid_region_max);
    }

    // 7. Drawer lateral flotante de filtros (se desliza suavemente sin mover la cuadrícula)
    if (!preview_modal_.is_fullscreen()) {
        render_filters_drawer();
    }
}

void UIManager::render_top_bar() {
    using namespace theme;
    const float bar_h = kControlH;
    const float window_w = ImGui::GetWindowWidth();
    const float pad_x = ImGui::GetStyle().WindowPadding.x;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float row1_y = ImGui::GetCursorPosY();
    const bool compact_two_rows = (window_w < 1150.0f);

    // --- 1. Marca WallFinder (cross-fade suave entre versión oscura y clara según transición de tema) ---
    const bool has_dark_logo  = (logo_texture_id_ != 0 && logo_width_ > 0 && logo_height_ > 0);
    const bool has_light_logo = (logo_light_texture_id_ != 0 && logo_light_width_ > 0 && logo_light_height_ > 0);

    if (has_dark_logo || has_light_logo) {
        const float lb = has_light_logo ? (has_dark_logo ? std::clamp(light_logo_blend(), 0.0f, 1.0f) : 1.0f) : 0.0f;
        const int ref_w = (lb >= 0.5f && has_light_logo) ? logo_light_width_ : logo_width_;
        const int ref_h = (lb >= 0.5f && has_light_logo) ? logo_light_height_ : logo_height_;
        float aspect = static_cast<float>(ref_w) / static_cast<float>(ref_h);
        float target_h = 26.0f;
        float target_w = target_h * aspect;
        ImVec2 p = ImGui::GetCursorScreenPos();
        float logo_y = std::round(p.y + (bar_h - target_h) * 0.5f);
        ImVec2 p0(p.x, logo_y);
        ImVec2 p1(p.x + target_w, logo_y + target_h);

        if (has_dark_logo && lb < 0.996f) {
            int da = std::clamp(static_cast<int>(std::lround((1.0f - lb) * 255.0f)), 0, 255);
            dl->AddImage(ImTextureRef(static_cast<ImTextureID>(logo_texture_id_)), p0, p1,
                         ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, da));
        }
        if (has_light_logo && lb > 0.004f) {
            int la = std::clamp(static_cast<int>(std::lround(lb * 255.0f)), 0, 255);
            dl->AddImage(ImTextureRef(static_cast<ImTextureID>(logo_light_texture_id_)), p0, p1,
                         ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, la));
        }
        ImGui::Dummy(ImVec2(target_w, bar_h));
    } else {
        FontScope fsb(fonts().bold, 18.0f);
        ImVec2 wall_sz = ImGui::CalcTextSize("Wall");
        ImVec2 find_sz = ImGui::CalcTextSize("Finder");
        ImVec2 p = ImGui::GetCursorScreenPos();
        float text_y = std::round(p.y + (bar_h - wall_sz.y) * 0.5f);
        dl->AddText(ImVec2(p.x, text_y), kText, "Wall");
        dl->AddText(ImVec2(p.x + wall_sz.x, text_y), kAccent, "Finder");
        ImGui::Dummy(ImVec2(wall_sz.x + find_sz.x, bar_h));
    }

    ImGui::SameLine(0.0f, 14.0f);

    // --- 2. Pestañas de navegación segmentadas: [ Explorar | ♥ Favs | Local ] ---
    {
        size_t fav_n = LibraryManager::instance().favorites_count();
        std::string fav_lbl = fav_n > 0 ? ("Favoritos (" + std::to_string(fav_n) + ")") : "Favoritos";
        size_t dl_n = cached_downloads_count_.load(std::memory_order_relaxed);
        std::string loc_lbl = dl_n > 0 ? ("Local (" + std::to_string(dl_n) + ")") : "Local";

        if (PillToggle("##TabExplore", icons::DrawSparkle, "Explorar", active_tab_ == ActiveTab::Explore, 0.0f, bar_h)) {
            if (active_tab_ != ActiveTab::Explore) {
                switch_tab(ActiveTab::Explore);
            }
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Explorar catálogo online de Wallhaven (Ctrl+1)");

        ImGui::SameLine(0.0f, 6.0f);
        if (PillToggle("##TabFavs", active_tab_ == ActiveTab::Favorites ? icons::DrawHeartFilled : icons::DrawHeartOutline,
                       fav_lbl.c_str(), active_tab_ == ActiveTab::Favorites, 0.0f, bar_h,
                       fav_n > 0 ? IM_COL32(244, 63, 94, 255) : 0)) {
            switch_tab(ActiveTab::Favorites, true);
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Tus fondos favoritos guardados (disponibles sin conexión · Ctrl+2)");

        ImGui::SameLine(0.0f, 6.0f);
        if (PillToggle("##TabLocal", icons::DrawFolder, loc_lbl.c_str(), active_tab_ == ActiveTab::Downloads, 0.0f, bar_h)) {
            switch_tab(ActiveTab::Downloads, true);
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Explorar archivos descargados en tu carpeta local (Ctrl+3)");
    }

    ImGui::SameLine();
    float left_end = ImGui::GetCursorPosX();

    // --- Helper para dibujar controles derechos (Botón Filtros + Píldora Zoom) ---
    const int active_filters = get_active_filter_count();
    float filter_btn_w = 0.0f;
    {
        FontScope fs(fonts().semibold, kFontSmall + 1.0f);
        float badge_w = active_filters > 0 ? 22.0f : 0.0f;
        filter_btn_w = 16.0f + 15.0f + 8.0f + ImGui::CalcTextSize("Filtros").x
                     + (badge_w > 0 ? badge_w + 8.0f : 0.0f) + 8.0f + 12.0f + 12.0f;
    }
    const float zoom_w = 124.0f;
    const float right_group_w = filter_btn_w + 8.0f + zoom_w;
    const float right_x = window_w - pad_x - right_group_w;
    const bool use_two_rows = compact_two_rows || (right_x - left_end < 350.0f);

    auto draw_search_bar = [&](float start_x, float y, float total_avail_w) {
        const float search_btn_w = 96.0f;
        const float gap = 8.0f;
        float input_w = std::max(150.0f, total_avail_w - search_btn_w - gap);

        ImGui::SetCursorPos(ImVec2(start_x, y));
        bool enter_pressed = false;
        {
            FontScope fs(fonts().regular, kFontBase);
            const float font_h = ImGui::GetFontSize();
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(40.0f, std::floor((bar_h - font_h) * 0.5f)));
            ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, bar_h * 0.5f);
            ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
            ImGui::PushStyleColor(ImGuiCol_FrameBg, v4(kSurface2));
            ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, v4(kSurface3));
            ImGui::PushStyleColor(ImGuiCol_FrameBgActive, v4(kSurface2));
            ImGui::PushStyleColor(ImGuiCol_TextDisabled, v4(kTextSubtle));

            if (focus_search_) {
                ImGui::SetKeyboardFocusHere();
                focus_search_ = false;
            }
            ImGui::SetNextItemWidth(input_w);
            ImGui::SetNextItemAllowOverlap();
            const char* hint = (active_tab_ == ActiveTab::Explore)
                ? "Buscar: paisajes, +cyberpunk, -personas, @autor…"
                : "Filtrar en tu colección local por #tag, ID o nombre…";
            enter_pressed = ImGui::InputTextWithHint(
                "##SearchInput", hint, search_text_, sizeof(search_text_),
                ImGuiInputTextFlags_EnterReturnsTrue
            );
            bool input_active = ImGui::IsItemActive();
            bool input_hovered = ImGui::IsItemHovered();
            ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();

            ImGui::PopStyleColor(4);
            ImGui::PopStyleVar(3);

            float cy = std::round((a.y + b.y) * 0.5f);
            icons::DrawSearch(dl, ImVec2(a.x + 20.0f, cy), 15.0f, input_active ? kAccentHover : kTextMuted);
            if (input_active) {
                dl->AddRect(ImVec2(a.x - 1.0f, a.y - 1.0f), ImVec2(b.x + 1.0f, b.y + 1.0f), kAccentRing, bar_h * 0.5f + 1.0f, 0, 1.5f);
            }

            if (search_text_[0] != '\0') {
                float cs = 22.0f;
                ImVec2 cpos(b.x - cs - 9.0f, cy - cs * 0.5f);
                ImGui::SetCursorScreenPos(cpos);
                if (ImGui::InvisibleButton("##ClearSearch", ImVec2(cs, cs))) {
                    search_text_[0] = '\0';
                    trigger_search(true, true);
                }
                bool ch = ImGui::IsItemHovered();
                dl->AddCircleFilled(ImVec2(cpos.x + cs * 0.5f, cy), cs * 0.5f, ch ? kSurface3 : IM_COL32(0, 0, 0, 0), 20);
                icons::DrawClose(dl, ImVec2(cpos.x + cs * 0.5f, cy), 13.5f, ch ? kText : kTextMuted);
                if (ch) ImGui::SetTooltip("Limpiar texto de búsqueda");
            } else if (!input_active && !input_hovered && input_w > 260.0f) {
                FontScope fsk(fonts().medium, kFontCaption);
                const char* kbd = "/";
                ImVec2 ksz = ImGui::CalcTextSize(kbd);
                ImVec2 ka(b.x - ksz.x - 22.0f, cy - 9.5f), kb(b.x - 10.0f, cy + 9.5f);
                dl->AddRectFilled(ka, kb, kSurface3, 5.0f);
                dl->AddText(ImVec2(ka.x + 6.0f, std::round(cy - ksz.y * 0.5f)), kTextSubtle, kbd);
            }
        }

        ImGui::SetCursorPos(ImVec2(start_x + input_w + gap, y));
        bool btn_search = theme::Button("##SearchBtn", icons::DrawSearch, "Buscar",
                                        ImVec2(search_btn_w, bar_h), ButtonKind::Primary);
        if (enter_pressed || btn_search) {
            // Conservar categorías base y filtros del usuario al buscar por texto (cero sorpresas)
            trigger_search(true, true);
        }
    };

    if (!use_two_rows) {
        float search_zone_start = left_end + 14.0f;
        float search_zone_end = right_x - 14.0f;
        float avail_mid = std::max(260.0f, search_zone_end - search_zone_start);
        float block_w = std::min(avail_mid, 540.0f);
        float sx = std::round(search_zone_start + (avail_mid - block_w) * 0.5f);
        draw_search_bar(sx, row1_y, block_w);
    }

    // --- 3. Controles derechos: [ Filtros (N) ▾ ] + [ − 100% + ] ---
    ImGui::SetCursorPos(ImVec2(std::max(left_end + 8.0f, right_x), row1_y));
    {
        FontScope fs(fonts().semibold, kFontSmall + 1.0f);
        const char* lbl = "Filtros";
        ImVec2 tsz = ImGui::CalcTextSize(lbl);
        float badge_w = active_filters > 0 ? 22.0f : 0.0f;

        bool clicked = ImGui::InvisibleButton("##FilterToggle", ImVec2(filter_btn_w, bar_h));
        bool hovered = ImGui::IsItemHovered();
        float t_open = Animate(ImGui::GetItemID(), show_filters_ ? 1.0f : 0.0f);
        float t_hov = Animate(ImGui::GetItemID() + 7, hovered ? 1.0f : 0.0f, 18.0f);
        ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
        ImU32 bg = Lerp(Lerp(kSurface2, kSurface3, t_hov), Lerp(kAccentSoft, kAccentSoftH, t_hov), t_open);
        dl->AddRectFilled(a, b, bg, bar_h * 0.5f);
        dl->AddRect(a, b, Lerp(active_filters > 0 ? kAccentRing : kBorder, kAccentHover, t_open), bar_h * 0.5f);

        float cy = std::round((a.y + b.y) * 0.5f);
        float x = a.x + 15.0f;
        ImU32 fg = Lerp(kText, IM_COL32(255, 255, 255, 255), t_open);
        icons::DrawFilterSliders(dl, ImVec2(x + 7.5f, cy), 15.0f, (show_filters_ || active_filters > 0) ? kAccentHover : kTextMuted);
        x += 15.0f + 8.0f;
        dl->AddText(ImVec2(x, std::round(cy - tsz.y * 0.5f)), fg, lbl);
        x += tsz.x + 8.0f;
        if (active_filters > 0) {
            ImVec2 ba(x, cy - 10.0f), bb(x + badge_w, cy + 10.0f);
            dl->AddRectFilled(ba, bb, kAccent, 10.0f);
            FontScope fsb(fonts().bold, kFontCaption);
            char num[16];
            std::snprintf(num, sizeof(num), "%d", active_filters);
            ImVec2 nsz = ImGui::CalcTextSize(num);
            dl->AddText(ImVec2(std::round(x + (badge_w - nsz.x) * 0.5f), std::round(cy - nsz.y * 0.5f)),
                        IM_COL32(255, 255, 255, 255), num);
            x += badge_w + 8.0f;
        }
        ImVec2 cc(x + 5.0f, cy);
        float s = 4.0f;
        float dir = 1.0f - 2.0f * t_open;
        dl->AddLine(ImVec2(cc.x - s, cc.y - s * 0.5f * dir), ImVec2(cc.x, cc.y + s * 0.5f * dir), kTextMuted, 1.8f);
        dl->AddLine(ImVec2(cc.x, cc.y + s * 0.5f * dir), ImVec2(cc.x + s, cc.y - s * 0.5f * dir), kTextMuted, 1.8f);

        if (clicked) show_filters_ = !show_filters_;
        if (hovered) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            ImGui::SetTooltip(show_filters_ ? "Plegar panel de filtros" : "Desplegar filtros avanzados");
        }
    }

    ImGui::SameLine(0.0f, 8.0f);
    {
        ImVec2 a = ImGui::GetCursorScreenPos();
        ImVec2 b(a.x + zoom_w, a.y + bar_h);
        dl->AddRectFilled(a, b, kSurface2, bar_h * 0.5f);
        dl->AddRect(a, b, kBorder, bar_h * 0.5f);

        const float seg = 34.0f;
        auto zoom_btn = [&](const char* id, IconFn icon, float x, bool enabled, const char* tip) {
            ImGui::SetCursorScreenPos(ImVec2(x, a.y));
            if (!enabled) ImGui::BeginDisabled();
            bool c = ImGui::InvisibleButton(id, ImVec2(seg, bar_h));
            if (!enabled) ImGui::EndDisabled();
            bool h = ImGui::IsItemHovered() && enabled;
            ImVec2 cc(x + seg * 0.5f, a.y + bar_h * 0.5f);
            if (h) dl->AddCircleFilled(cc, 13.0f, kSurface3, 22);
            icon(dl, cc, 14.0f, enabled ? (h ? kText : kTextMuted) : kTextSubtle);
            if (h) ImGui::SetTooltip("%s", tip);
            return c;
        };

        if (zoom_btn("##zoom_out", icons::DrawMinus, a.x + 2.0f, card_zoom_width_ > kZoomMin, "Tarjetas más pequeñas (Ctrl −)")) {
            card_zoom_width_ = std::max(kZoomMin, card_zoom_width_ - kZoomStep);
        }
        if (zoom_btn("##zoom_in", icons::DrawPlus, b.x - seg - 2.0f, card_zoom_width_ < kZoomMax, "Tarjetas más grandes (Ctrl +)")) {
            card_zoom_width_ = std::min(kZoomMax, card_zoom_width_ + kZoomStep);
        }

        int zoom_pct = static_cast<int>(std::round((card_zoom_width_ / kZoomDefault) * 100.0f));
        char pct[16];
        std::snprintf(pct, sizeof(pct), "%d%%", zoom_pct);
        float mid_w = zoom_w - seg * 2.0f - 4.0f;
        ImGui::SetCursorScreenPos(ImVec2(a.x + 2.0f + seg, a.y));
        ImGui::InvisibleButton("##zoom_reset", ImVec2(mid_w, bar_h));
        bool mh = ImGui::IsItemHovered();
        if (mh && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) card_zoom_width_ = kZoomDefault;
        if (mh) ImGui::SetTooltip("Doble clic para restablecer zoom (Ctrl 0)");
        FontScope fsz(fonts().semibold, kFontSmall);
        ImVec2 psz = ImGui::CalcTextSize(pct);
        dl->AddText(ImVec2(std::round(a.x + 2.0f + seg + (mid_w - psz.x) * 0.5f), std::round(a.y + (bar_h - psz.y) * 0.5f)),
                    mh ? kText : kTextMuted, pct);
    }

    if (use_two_rows) {
        float row2_y = row1_y + bar_h + 8.0f;
        draw_search_bar(pad_x, row2_y, window_w - pad_x * 2.0f);
        ImGui::SetCursorPos(ImVec2(pad_x, row2_y + bar_h + 6.0f));
    } else {
        ImGui::SetCursorPos(ImVec2(pad_x, row1_y + bar_h + 6.0f));
    }
}

void UIManager::render_active_chips_bar() {
    using namespace theme;
    const bool has_like = (std::string_view(search_text_).rfind("like:", 0) == 0);
    const int active_cnt = get_active_filter_count();

    auto open_tab = [&](FilterDrawerTab tab) {
        active_filter_tab_ = tab;
        show_filters_ = true;
    };

    // Cuando no hay filtros activos: mostrar tira tranquila de Estilos rápidos (+ Mis estilos) en Explorar
    if (active_cnt == 0 && !has_like) {
        if (active_tab_ == ActiveTab::Explore) {
            ImGui::Dummy(ImVec2(0.0f, 3.0f));
            float avail_x = ImGui::GetContentRegionAvail().x;
            float max_x = ImGui::GetCursorScreenPos().x + avail_x;
            {
                FontScope fs(fonts().semibold, kFontCaption);
                ImGui::AlignTextToFramePadding();
                ImGui::PushStyleColor(ImGuiCol_Text, v4(kTextSubtle));
                ImGui::TextUnformatted("ESTILOS");
                ImGui::PopStyleColor();
            }
            struct MoodChip { const char* id; const char* lbl; IconFn icon; int preset; const char* tip; };
            const MoodChip moods[5] = {
                { "##mood_oled", "Noche OLED",  icons::DrawMoon,       0, "Fondos oscuros de baja luminancia y sin arte IA" },
                { "##mood_nat",  "Naturaleza",  icons::DrawMountain,   1, "Paisajes serenos en 16:9 sin arte IA" },
                { "##mood_min",  "Minimalista", icons::DrawMinimalism, 2, "Composiciones limpias, minimalistas y tranquilas" },
                { "##mood_4k",   "4K Nítido",   icons::DrawSparkle,    3, "Resolución ≥ 4K UHD sin arte IA" },
                { "##mood_rnd",  "Sorpresa",    icons::DrawReset,      4, "Selección aleatoria continua con semilla sin repetidos" }
            };
            for (int i = 0; i < 5; ++i) {
                float est_w = 112.0f;
                if (ImGui::GetItemRectMax().x + 6.0f + est_w < max_x) {
                    ImGui::SameLine(0.0f, 6.0f);
                } else {
                    break;
                }
                if (PillToggle(moods[i].id, moods[i].icon, moods[i].lbl, false, 0.0f, 25.0f)) {
                    apply_mood_preset(moods[i].preset);
                }
                if (ImGui::IsItemHovered()) {
                    ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                    ImGui::SetTooltip("%s", moods[i].tip);
                }
            }
            // Mostrar también los estilos guardados por el usuario que quepan en la fila
            const auto& saved = Config::instance().saved_filter_presets;
            for (size_t i = 0; i < saved.size(); ++i) {
                float est_w = 118.0f;
                if (ImGui::GetItemRectMax().x + 6.0f + est_w >= max_x) break;
                ImGui::SameLine(0.0f, 6.0f);
                std::string sid = "##bar_saved_" + std::to_string(i);
                if (PillToggle(sid.c_str(), icons::DrawBookmark, saved[i].name.c_str(), false, 0.0f, 25.0f, kAccentHover)) {
                    apply_saved_filter_preset(saved[i]);
                }
                if (ImGui::IsItemHovered()) {
                    ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                    ImGui::SetTooltip("Aplicar tu estilo guardado '%s'", saved[i].name.c_str());
                }
            }
            ImGui::Dummy(ImVec2(0.0f, 3.0f));
        } else if (active_tab_ == ActiveTab::Downloads) {
            ImGui::Dummy(ImVec2(0.0f, 3.0f));
            if (PillToggle("##LocalOpenDir", icons::DrawFolder, "Abrir carpeta de fondos", false, 0.0f, 25.0f, kWarning)) {
                std::error_code ec;
                fs::create_directories(Config::instance().wallpaper_dir, ec);
                platform::open_external(Config::instance().wallpaper_dir.string());
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Abrir tu carpeta local en el gestor de archivos (clic derecho en cualquier fondo para borrarlo)");
            ImGui::Dummy(ImVec2(0.0f, 3.0f));
        } else {
            ImGui::Dummy(ImVec2(0.0f, 2.0f));
        }
        return;
    }

    ImGui::Dummy(ImVec2(0.0f, 2.0f));
    float max_x = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
    bool first = true;

    auto place_next = [&](float est_w) {
        if (!first) {
            if (ImGui::GetItemRectMax().x + 6.0f + est_w < max_x) {
                ImGui::SameLine(0.0f, 6.0f);
            }
        }
        first = false;
    };

    if (has_like) {
        std::string lbl = "Similares a #" + std::string(search_text_ + 5);
        place_next(155.0f);
        auto act = RenderSmartFilterChip("##ch_like", lbl, {}, false, "Clic en × para quitar la búsqueda de similares");
        if (act == ChipAction::ClickedRemove) {
            search_text_[0] = '\0';
            trigger_search(true, true);
        }
    }

    if (selected_resolution_idx_ != 0) {
        const char* rnames[] = { "", "Mi pantalla", "1080p", "1440p", "4K", "Ultrawide", custom_resolution_ };
        std::string lbl = std::string(resolution_at_least_ ? "≥ " : "= ") + rnames[std::clamp(selected_resolution_idx_, 0, 6)];
        place_next(115.0f);
        auto act = RenderSmartFilterChip("##ch_res", lbl);
        if (act == ChipAction::ClickedRemove) {
            selected_resolution_idx_ = 0;
            trigger_search(true, false);
        } else if (act == ChipAction::ClickedBody) {
            open_tab(FilterDrawerTab::Basic);
        }
    }

    if (!selected_ratios_.empty()) {
        std::string lbl;
        for (size_t i = 0; i < selected_ratios_.size(); ++i) {
            if (i > 0) lbl += " + ";
            std::string r = selected_ratios_[i];
            if (r == "landscape") lbl += "Horizontal";
            else if (r == "portrait") lbl += "Vertical";
            else {
                for (char& c : r) if (c == 'x') c = ':';
                lbl += r;
            }
        }
        place_next(130.0f);
        auto act = RenderSmartFilterChip("##ch_rat", lbl);
        if (act == ChipAction::ClickedRemove) {
            selected_ratios_.clear();
            trigger_search(true, false);
        } else if (act == ChipAction::ClickedBody) {
            open_tab(FilterDrawerTab::Content);
        }
    }

    if (hide_ai_art_) {
        place_next(95.0f);
        auto act = RenderSmartFilterChip("##ch_noai", "Sin IA");
        if (act == ChipAction::ClickedRemove) {
            hide_ai_art_ = false;
            save_user_preferences();
            trigger_search(true, false);
        } else if (act == ChipAction::ClickedBody) {
            open_tab(FilterDrawerTab::Basic);
        }
    }

    if (only_png_) {
        place_next(100.0f);
        auto act = RenderSmartFilterChip("##ch_png", "Solo PNG");
        if (act == ChipAction::ClickedRemove) {
            only_png_ = false;
            trigger_search(true, false);
        } else if (act == ChipAction::ClickedBody) {
            open_tab(FilterDrawerTab::Basic);
        }
    }

    if (!selected_color_indices_.empty()) {
        std::vector<ImU32> dots;
        std::string lbl;
        for (size_t i = 0; i < selected_color_indices_.size(); ++i) {
            int idx = selected_color_indices_[i];
            if (idx <= 0 || idx >= kNumColorPresets) continue;
            dots.push_back(kColorPresets[idx].col_u32);
            if (selected_color_indices_.size() <= 2) {
                if (!lbl.empty()) lbl += " + ";
                lbl += kColorPresets[idx].name;
            }
        }
        if (selected_color_indices_.size() > 2) {
            lbl = std::to_string(selected_color_indices_.size()) + " colores";
        }
        if (selected_color_indices_.size() >= 2) {
            lbl += palette_strict_ ? " · Precisa" : " · Armónica";
        }
        place_next(180.0f);
        auto act = RenderSmartFilterChip("##ch_col", lbl, dots, false, "Clic para ajustar paleta en Color · × para quitar");
        if (act == ChipAction::ClickedRemove) {
            selected_color_indices_.clear();
            trigger_search(true, false);
        } else if (act == ChipAction::ClickedBody) {
            open_tab(FilterDrawerTab::Color);
        }
    }

    if (!excluded_color_indices_.empty()) {
        std::vector<ImU32> dots;
        std::string lbl = "Sin ";
        for (size_t i = 0; i < excluded_color_indices_.size(); ++i) {
            int idx = excluded_color_indices_[i];
            if (idx <= 0 || idx >= kNumColorPresets) continue;
            dots.push_back(kColorPresets[idx].col_u32);
            if (excluded_color_indices_.size() == 1) lbl += kColorPresets[idx].name;
        }
        if (excluded_color_indices_.size() > 1) {
            lbl += std::to_string(excluded_color_indices_.size()) + " tonos";
        }
        place_next(145.0f);
        auto act = RenderSmartFilterChip("##ch_excl", lbl, dots, true, "Colores excluidos — Clic para editar · × para quitar");
        if (act == ChipAction::ClickedRemove) {
            excluded_color_indices_.clear();
            trigger_search(true, false);
        } else if (act == ChipAction::ClickedBody) {
            open_tab(FilterDrawerTab::Color);
        }
    }

    if (selected_temp_idx_ > 0) {
        const char* tnames[] = { "", "Cálidos", "Fríos", "Blanco y negro" };
        place_next(125.0f);
        auto act = RenderSmartFilterChip("##ch_tmp", tnames[std::clamp(selected_temp_idx_, 0, 3)]);
        if (act == ChipAction::ClickedRemove) {
            selected_temp_idx_ = 0;
            trigger_search(true, false);
        } else if (act == ChipAction::ClickedBody) {
            open_tab(FilterDrawerTab::Color);
        }
    }

    if (selected_lum_idx_ > 0) {
        const char* lnames[] = { "", "Oscuros / OLED", "Claros" };
        place_next(130.0f);
        auto act = RenderSmartFilterChip("##ch_lum", lnames[std::clamp(selected_lum_idx_, 0, 2)]);
        if (act == ChipAction::ClickedRemove) {
            selected_lum_idx_ = 0;
            trigger_search(true, false);
        } else if (act == ChipAction::ClickedBody) {
            open_tab(FilterDrawerTab::Color);
        }
    }

    struct ThPair { bool* flag; const char* name; const char* id; };
    ThPair ths[] = {
        { &cat_nature_, "Paisajes", "##ch_t1" }, { &cat_gaming_, "Videojuegos", "##ch_t2" },
        { &cat_cyberpunk_, "Cyberpunk", "##ch_t3" }, { &cat_digital_art_, "Arte Digital", "##ch_t4" },
        { &cat_space_, "Espacio", "##ch_t5" }, { &cat_vehicles_, "Vehículos", "##ch_t6" },
        { &cat_fantasy_, "Fantasía", "##ch_t7" }, { &cat_minimalism_, "Minimalista", "##ch_t8" },
        { &cat_animals_, "Animales", "##ch_t9" }, { &cat_architecture_, "Arquitectura", "##ch_t10" }
    };
    for (auto& tp : ths) {
        if (*(tp.flag)) {
            place_next(115.0f);
            auto act = RenderSmartFilterChip(tp.id, tp.name);
            if (act == ChipAction::ClickedRemove) {
                *(tp.flag) = false;
                trigger_search(true, false);
            } else if (act == ChipAction::ClickedBody) {
                open_tab(FilterDrawerTab::Content);
            }
        }
    }

    if (!cat_general_ || !cat_anime_ || !cat_people_ || cat_sketchy_) {
        std::string clbl = cat_sketchy_ ? "+Sugerente" : "Categorías";
        place_next(125.0f);
        auto act = RenderSmartFilterChip("##ch_cats", clbl);
        if (act == ChipAction::ClickedRemove) {
            cat_general_ = cat_anime_ = cat_people_ = true;
            cat_sketchy_ = false;
            trigger_search(true, false);
        } else if (act == ChipAction::ClickedBody) {
            open_tab(FilterDrawerTab::Content);
        }
    }

    if (selected_sort_idx_ != 0 || selected_top_range_idx_ != 5) {
        std::string slbl = kSortOptions[std::clamp(selected_sort_idx_, 0, kNumSortOptions - 1)].label;
        if (selected_sort_idx_ == 0) {
            slbl += std::string(" · ") + kTopRanges[std::clamp(selected_top_range_idx_, 0, kNumTopRanges - 1)].short_lbl;
        }
        place_next(140.0f);
        auto act = RenderSmartFilterChip("##ch_srt", slbl);
        if (act == ChipAction::ClickedRemove) {
            selected_sort_idx_ = 0;
            selected_top_range_idx_ = 5;
            trigger_search(true, false);
        } else if (act == ChipAction::ClickedBody) {
            open_tab(FilterDrawerTab::Basic);
        }
    }

    place_next(104.0f);
    if (theme::Button("##ClearAllChips", icons::DrawReset, "Limpiar", ImVec2(94.0f, 25.0f), theme::ButtonKind::Ghost)) {
        reset_filters();
        trigger_search(true, true);
    }

    ImGui::Dummy(ImVec2(0.0f, 4.0f));
}

void UIManager::render_filters_tab_basic() {
    using namespace theme;
    const float av = ImGui::GetContentRegionAvail().x;
    const float g = 6.0f;

    // 1. Estilos rápidos + Guardar estilo propio
    {
        SectionLabel("ESTILOS RÁPIDOS");
        ImGui::SameLine(std::max(140.0f, av - 108.0f));
        if (PillToggle("##toggle_save_preset", icons::DrawBookmark, "Guardar actual", show_save_preset_input_, 108.0f, 21.0f)) {
            show_save_preset_input_ = !show_save_preset_input_;
            if (show_save_preset_input_ && new_preset_name_[0] == '\0') {
                std::snprintf(new_preset_name_, sizeof(new_preset_name_), "Mi estilo %zu",
                              Config::instance().saved_filter_presets.size() + 1);
            }
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("Guarda tu combinación actual de filtros y colores como botón de 1 clic");
        }
    }

    if (show_save_preset_input_) {
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 12.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(12.0f, 6.0f));
        ImGui::SetNextItemWidth(av - 84.0f);
        bool enter = ImGui::InputTextWithHint("##NewPresetName", "Nombre del estilo (ej. 4K Oscuro)",
                                              new_preset_name_, sizeof(new_preset_name_),
                                              ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::SameLine(0.0f, 6.0f);
        bool save_click = theme::Button("##SavePresetConfirm", nullptr, "Guardar", ImVec2(78.0f, 28.0f), ButtonKind::Primary);
        ImGui::PopStyleVar(2);

        if ((enter || save_click) && new_preset_name_[0] != '\0') {
            std::string clean_name(new_preset_name_);
            auto& presets = Config::instance().saved_filter_presets;
            // Reemplazar si ya existe un estilo con el mismo nombre
            bool replaced = false;
            for (auto& existing : presets) {
                if (existing.name == clean_name) {
                    existing = capture_current_filter_preset(clean_name);
                    replaced = true;
                    break;
                }
            }
            if (!replaced) {
                if (presets.size() >= 12) presets.erase(presets.begin());
                presets.push_back(capture_current_filter_preset(clean_name));
            }
            save_user_preferences();
            show_save_preset_input_ = false;
            new_preset_name_[0] = '\0';
            show_toast("Estilo guardado: " + clean_name, true, 2.5f);
        }
        ImGui::Dummy(ImVec2(0.0f, 2.0f));
    }

    struct MoodBtn { const char* id; const char* lbl; IconFn icon; int id_val; };
    const MoodBtn moods[5] = {
        { "##dm_0", "Noche OLED",  icons::DrawMoon,       0 },
        { "##dm_1", "Naturaleza",  icons::DrawMountain,   1 },
        { "##dm_2", "Minimalista", icons::DrawMinimalism, 2 },
        { "##dm_3", "4K Nítido",   icons::DrawSparkle,    3 },
        { "##dm_4", "Sorpresa",    icons::DrawReset,      4 }
    };
    const float mw2 = std::floor((av - g) * 0.5f);
    for (int i = 0; i < 5; ++i) {
        if (i % 2 != 0) ImGui::SameLine(0.0f, g);
        if (PillToggle(moods[i].id, moods[i].icon, moods[i].lbl, false, (i == 4) ? av : mw2, 27.0f)) {
            apply_mood_preset(moods[i].id_val);
        }
    }

    // Mis estilos guardados por el usuario
    auto& saved = Config::instance().saved_filter_presets;
    if (!saved.empty()) {
        ImGui::Dummy(ImVec2(0.0f, 4.0f));
        SectionLabel("MIS ESTILOS GUARDADOS");
        int delete_idx = -1;
        for (size_t i = 0; i < saved.size(); ++i) {
            std::string cid = "##saved_pr_" + std::to_string(i);
            std::vector<ImU32> dots;
            for (const auto& hex : saved[i].palette_colors) {
                if (auto rgb = color::parse_hex(hex)) {
                    dots.push_back(IM_COL32(static_cast<int>(rgb->r), static_cast<int>(rgb->g), static_cast<int>(rgb->b), 255));
                }
            }
            if (i > 0 && ImGui::GetItemRectMax().x + 6.0f + 125.0f < ImGui::GetWindowPos().x + ImGui::GetWindowWidth() - 18.0f) {
                ImGui::SameLine(0.0f, 6.0f);
            }
            auto act = RenderSmartFilterChip(cid.c_str(), saved[i].name, dots, false,
                                             "Clic para aplicar estilo · × para eliminar");
            if (act == ChipAction::ClickedBody) {
                apply_saved_filter_preset(saved[i]);
            } else if (act == ChipAction::ClickedRemove) {
                delete_idx = static_cast<int>(i);
            }
        }
        if (delete_idx >= 0) {
            std::string removed_name = saved[static_cast<size_t>(delete_idx)].name;
            saved.erase(saved.begin() + delete_idx);
            save_user_preferences();
            show_toast("Estilo eliminado: " + removed_name, true, 2.2f);
        }
    }

    ImGui::Dummy(ImVec2(0.0f, 6.0f));
    ImGui::Separator();
    ImGui::Dummy(ImVec2(0.0f, 6.0f));

    // 2. Ordenar por (píldoras de 1 clic, sin Combo)
    SectionLabel("ORDENAR POR");
    const char* short_sorts[kNumSortOptions] = {
        "Populares", "Tendencia", "Recientes", "Más vistos", "Favoritos", "Relevancia", "Aleatorio"
    };
    const float sw3 = std::floor((av - 2.0f * g) / 3.0f);
    for (int i = 0; i < kNumSortOptions; ++i) {
        if (i % 3 != 0) ImGui::SameLine(0.0f, g);
        float w = (i == 6) ? av : sw3;
        std::string sid = "##srt_p_" + std::to_string(i);
        if (PillToggle(sid.c_str(), nullptr, short_sorts[i], selected_sort_idx_ == i, w, 26.0f)) {
            if (selected_sort_idx_ != i) {
                selected_sort_idx_ = i;
                trigger_search(true, false);
            }
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s", kSortOptions[i].hint);
        }
    }

    // Ventana temporal nativa cuando 'Populares' está activo
    if (selected_sort_idx_ == 0 && active_tab_ == ActiveTab::Explore) {
        const float tr_gap = 4.0f;
        const float tr_w = std::floor((av - tr_gap * (kNumTopRanges - 1)) / kNumTopRanges);
        for (int i = 0; i < kNumTopRanges; ++i) {
            if (i > 0) ImGui::SameLine(0.0f, tr_gap);
            if (PillToggle(kTopRanges[i].api_val, nullptr, kTopRanges[i].short_lbl, selected_top_range_idx_ == i, tr_w, 22.0f)) {
                selected_top_range_idx_ = i;
                trigger_search(true, false);
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", kTopRanges[i].tip);
        }
    }

    ImGui::Dummy(ImVec2(0.0f, 6.0f));
    ImGui::Separator();
    ImGui::Dummy(ImVec2(0.0f, 6.0f));

    // 3. Resolución en píldoras de 1 clic + [ ≥ Mínima | = Exacta ]
    {
        SectionLabel("RESOLUCIÓN");
        ImGui::SameLine(std::max(110.0f, av - 134.0f));
        if (PillToggle("##res_min", nullptr, "≥ Mínima", resolution_at_least_, 65.0f, 20.0f)) {
            if (!resolution_at_least_) {
                resolution_at_least_ = true;
                save_user_preferences();
                if (selected_resolution_idx_ != 0) trigger_search(true, false);
            }
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Incluir fondos de esta resolución o superior (atleast=)");
        ImGui::SameLine(0.0f, 4.0f);
        if (PillToggle("##res_ex", nullptr, "= Exacta", !resolution_at_least_, 65.0f, 20.0f)) {
            if (resolution_at_least_) {
                resolution_at_least_ = false;
                save_user_preferences();
                if (selected_resolution_idx_ != 0) trigger_search(true, false);
            }
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Exigir únicamente esta resolución exacta (resolutions=)");
    }

    std::string my_scr_tip = "Resolución nativa de tu monitor (" + std::to_string(monitor_native_w_) + "x" + std::to_string(monitor_native_h_) + ")";
    const char* res_pills[7] = { "Todas", "Mi pantalla", "1080p", "1440p", "4K UHD", "Ultrawide", "Otra…" };
    const char* res_tips[7] = {
        "Sin límite de resolución",
        my_scr_tip.c_str(),
        "Full HD · 1920x1080",
        "2K QHD · 2560x1440",
        "4K UHD · 3840x2160",
        "Ultrawide 21:9 (2560x1080 / 3440x1440)",
        "Escribir una resolución personalizada (ej. 5120x1440)"
    };
    for (int i = 0; i < 7; ++i) {
        if (i % 3 != 0) ImGui::SameLine(0.0f, g);
        float w = (i == 6) ? av : sw3;
        std::string rid = "##res_p_" + std::to_string(i);
        if (PillToggle(rid.c_str(), nullptr, res_pills[i], selected_resolution_idx_ == i, w, 26.0f)) {
            selected_resolution_idx_ = (selected_resolution_idx_ == i && i != 0) ? 0 : i;
            trigger_search(true, false);
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", res_tips[i]);
    }

    if (selected_resolution_idx_ == 6) {
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(14.0f, 6.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 14.0f);
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (ImGui::InputTextWithHint("##CustomRes", "Ancho x Alto (ej. 5120x1440) ↵", custom_resolution_,
                                     sizeof(custom_resolution_), ImGuiInputTextFlags_EnterReturnsTrue)) {
            trigger_search(true, true);
        }
        ImGui::PopStyleVar(2);
    }

    ImGui::Dummy(ImVec2(0.0f, 6.0f));
    ImGui::Separator();
    ImGui::Dummy(ImVec2(0.0f, 6.0f));

    // 4. Calidad y formato
    SectionLabel("CALIDAD Y FORMATO");
    if (PillToggle("##opt_noai", icons::DrawNoAI, "Sin arte IA", hide_ai_art_, mw2, 27.0f)) {
        hide_ai_art_ = !hide_ai_art_;
        save_user_preferences();
        trigger_search(true, false);
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Ocultar imágenes generadas por IA en Wallhaven");
    ImGui::SameLine(0.0f, g);
    if (PillToggle("##opt_png", icons::DrawSparkle, "Solo PNG", only_png_, mw2, 27.0f)) {
        only_png_ = !only_png_;
        trigger_search(true, false);
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Mostrar únicamente archivos PNG sin pérdidas de compresión");
}

void UIManager::render_filters_tab_color() {
    using namespace theme;
    const float av = ImGui::GetContentRegionAvail().x;
    const float g = 6.0f;

    // 1. Cabecera de Paleta Multi-Color (hasta 5) + botón rápido "Usar mi tema"
    {
        char hdr[48];
        std::snprintf(hdr, sizeof(hdr), "PALETA MULTI-COLOR (%zu/5)", selected_color_indices_.size());
        SectionLabel(hdr);
        ImGui::SameLine(std::max(150.0f, av - 110.0f));
        if (PillToggle("##use_theme_pal", icons::DrawPalette, "Usar mi tema", false, 110.0f, 21.0f, kAccent)) {
            apply_current_theme_to_palette();
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("Busca fondos que combinen con el fondo y acento de tu tema actual");
        }
    }

    // Tira activa de colores elegidos (ordenados #1 Principal .. #5)
    if (!selected_color_indices_.empty()) {
        int remove_pos = -1;
        int promote_pos = -1;
        float right_limit = ImGui::GetWindowPos().x + ImGui::GetWindowWidth() - 18.0f;
        for (size_t k = 0; k < selected_color_indices_.size(); ++k) {
            int idx = selected_color_indices_[k];
            if (idx <= 0 || idx >= kNumColorPresets) continue;
            if (k > 0 && ImGui::GetItemRectMax().x + 6.0f + 108.0f < right_limit) {
                ImGui::SameLine(0.0f, 6.0f);
            }
            std::string lbl = std::to_string(k + 1) + " · " + kColorPresets[idx].name;
            std::string cid = "##pal_slot_" + std::to_string(k);
            const char* tip = (k == 0)
                ? "Color principal (#1) · Clic en × para quitar"
                : "Clic para subir a Principal (#1) · Clic en × para quitar";
            auto act = RenderSmartFilterChip(cid.c_str(), lbl, { kColorPresets[idx].col_u32 }, false, tip);
            if (act == ChipAction::ClickedRemove) remove_pos = static_cast<int>(k);
            else if (act == ChipAction::ClickedBody && k > 0) promote_pos = static_cast<int>(k);
        }
        if (remove_pos >= 0) {
            selected_color_indices_.erase(selected_color_indices_.begin() + remove_pos);
            trigger_search(true, false);
        } else if (promote_pos > 0) {
            promote_palette_color(static_cast<size_t>(promote_pos));
        }

        // Selector de modo de precisión cuando hay 2 o más colores
        if (selected_color_indices_.size() >= 2) {
            ImGui::Dummy(ImVec2(0.0f, 2.0f));
            const float mw2 = std::floor((av - g) * 0.5f);
            if (PillToggle("##pal_strict", icons::DrawCheck, "Precisa (todos)", palette_strict_, mw2, 25.0f)) {
                if (!palette_strict_) {
                    palette_strict_ = true;
                    trigger_search(true, false);
                }
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Exige que TODOS los colores seleccionados aparezcan en el fondo (CIEDE2000)");
            }
            ImGui::SameLine(0.0f, g);
            if (PillToggle("##pal_harm", icons::DrawSparkle, "Armónica (afinidad)", !palette_strict_, mw2, 25.0f)) {
                if (palette_strict_) {
                    palette_strict_ = false;
                    trigger_search(true, false);
                }
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Ideal para 3 a 5 colores: prioriza 5/5 > 4/5 > 3/5 por cercanía perceptual");
            }
        }
    } else {
        FontScope fs(fonts().regular, kFontSmall);
        ImGui::TextColored(v4(kTextSubtle), "Haz clic en hasta 5 tonos para buscar esa paleta exacta.");
    }

    // Tira de colores excluidos (si los hay)
    if (!excluded_color_indices_.empty()) {
        ImGui::Dummy(ImVec2(0.0f, 2.0f));
        SectionLabel("COLORES EVITADOS");
        int rm_excl = -1;
        float right_limit = ImGui::GetWindowPos().x + ImGui::GetWindowWidth() - 18.0f;
        for (size_t k = 0; k < excluded_color_indices_.size(); ++k) {
            int idx = excluded_color_indices_[k];
            if (idx <= 0 || idx >= kNumColorPresets) continue;
            if (k > 0 && ImGui::GetItemRectMax().x + 6.0f + 100.0f < right_limit) {
                ImGui::SameLine(0.0f, 6.0f);
            }
            std::string cid = "##ex_slot_" + std::to_string(k);
            auto act = RenderSmartFilterChip(cid.c_str(), std::string("Sin ") + kColorPresets[idx].name,
                                             { kColorPresets[idx].col_u32 }, true, "Clic en × para volver a permitir este color");
            if (act == ChipAction::ClickedRemove || act == ChipAction::ClickedBody) {
                rm_excl = static_cast<int>(k);
            }
        }
        if (rm_excl >= 0) {
            excluded_color_indices_.erase(excluded_color_indices_.begin() + rm_excl);
            trigger_search(true, false);
        }
    }

    ImGui::Dummy(ImVec2(0.0f, 4.0f));
    {
        FontScope fs(fonts().regular, kFontCaption);
        ImGui::TextColored(v4(kTextMuted), "Clic izq.: incluir (1–5) · Clic der.: evitar · '+' ver los 29 tonos");
    }

    int clicked_sw = 0;
    SwatchAction sw_act = RenderMultiColorSwatchGrid(
        "multi_pal", selected_color_indices_, excluded_color_indices_, &expand_all_colors_, 26.0f, 6.0f, clicked_sw
    );
    if (sw_act == SwatchAction::ToggleInclude && clicked_sw > 0) {
        toggle_palette_color(clicked_sw);
    } else if (sw_act == SwatchAction::ToggleExclude && clicked_sw > 0) {
        toggle_excluded_color(clicked_sw);
    }

    ImGui::Dummy(ImVec2(0.0f, 8.0f));
    ImGui::Separator();
    ImGui::Dummy(ImVec2(0.0f, 6.0f));

    // 2. Temperatura cromática y Luminosidad perceptual (OLED / Claros)
    SectionLabel("TEMPERATURA");
    struct Tone { const char* id; const char* label; IconFn icon; ImU32 tint; const char* desc; };
    const Tone tones[4] = {
        { "##t_all",  "Todos",          icons::DrawSparkle,   0,                            "Sin filtro de temperatura cromática" },
        { "##t_warm", "Cálidos",        icons::DrawFlame,     IM_COL32(251, 146, 60, 255),  "Rojos, naranjas, dorados y rosas" },
        { "##t_cool", "Fríos",          icons::DrawSnowflake, IM_COL32(56, 189, 248, 255),  "Azules, cianes, turquesas y violetas" },
        { "##t_mono", "Blanco y negro", icons::DrawContrast,  IM_COL32(210, 215, 225, 255), "Escala de grises pura sin tintes" }
    };
    const float tw2 = std::floor((av - g) * 0.5f);
    for (int i = 0; i < 4; ++i) {
        if (i % 2 != 0) ImGui::SameLine(0.0f, g);
        bool active = (selected_temp_idx_ == i);
        if (PillToggle(tones[i].id, tones[i].icon, tones[i].label, active, tw2, 26.0f, (active || i == 0) ? 0 : tones[i].tint)) {
            selected_temp_idx_ = (active && i != 0) ? 0 : i;
            if (selected_temp_idx_ != 0) {
                selected_color_indices_.clear();
            }
            trigger_search(true, false);
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tones[i].desc);
    }

    ImGui::Dummy(ImVec2(0.0f, 5.0f));
    SectionLabel("LUMINOSIDAD");
    struct LumOpt { const char* id; const char* label; IconFn icon; ImU32 tint; const char* tip; };
    const LumOpt lums[3] = {
        { "##l_any",  "Cualquiera",     icons::DrawSparkle, 0,                            "Mostrar fondos claros y oscuros" },
        { "##l_dark", "Oscuros / OLED", icons::DrawMoon,    IM_COL32(165, 180, 252, 255), "Baja luminancia perceptual (L* <= 35): ideal de noche y OLED" },
        { "##l_bri",  "Claros",         icons::DrawSun,     IM_COL32(250, 204, 21, 255),  "Fondos luminosos y diurnos" }
    };
    const float lw = std::floor((av - 2.0f * g) / 3.0f);
    for (int i = 0; i < 3; ++i) {
        if (i > 0) ImGui::SameLine(0.0f, g);
        bool active = (selected_lum_idx_ == i);
        if (PillToggle(lums[i].id, lums[i].icon, lums[i].label, active, lw, 26.0f, (active || i == 0) ? 0 : lums[i].tint)) {
            selected_lum_idx_ = (active && i != 0) ? 0 : i;
            trigger_search(true, false);
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", lums[i].tip);
    }
}

void UIManager::render_filters_tab_content() {
    using namespace theme;
    const float av = ImGui::GetContentRegionAvail().x;
    const float g = 6.0f;

    // 1. Relación de aspecto multi-selección en píldoras de 1 clic
    {
        SectionLabel("RELACIÓN DE ASPECTO (MÚLTIPLE)");
        if (!selected_ratios_.empty()) {
            ImGui::SameLine(std::max(180.0f, av - 72.0f));
            if (PillToggle("##clr_rat", icons::DrawReset, "Todas", false, 72.0f, 20.0f)) {
                selected_ratios_.clear();
                trigger_search(true, false);
            }
        }
    }
    struct RatioPill { const char* id; const char* lbl; const char* api; const char* tip; };
    static constexpr RatioPill kRatioPills[9] = {
        { "##rp_169",  "16:9",       "16x9",      "Panorámico estándar" },
        { "##rp_219",  "21:9",       "21x9",      "Ultrawide" },
        { "##rp_1610", "16:10",      "16x10",     "Portátil / Monitor 16:10" },
        { "##rp_329",  "32:9",       "32x9",      "Super Ultrawide / Doble monitor" },
        { "##rp_916",  "9:16",       "9x16",      "Vertical / Móvil" },
        { "##rp_43",   "4:3",        "4x3",       "Clásico" },
        { "##rp_11",   "1:1",        "1x1",       "Cuadrado" },
        { "##rp_land", "Horizontal", "landscape", "Cualquier formato horizontal" },
        { "##rp_port", "Vertical",   "portrait",  "Cualquier formato vertical" }
    };
    const float rw3 = std::floor((av - 2.0f * g) / 3.0f);
    for (int i = 0; i < 9; ++i) {
        if (i % 3 != 0) ImGui::SameLine(0.0f, g);
        bool sel = is_ratio_selected(kRatioPills[i].api);
        if (PillToggle(kRatioPills[i].id, nullptr, kRatioPills[i].lbl, sel, rw3, 26.0f)) {
            toggle_ratio_filter(kRatioPills[i].api);
            trigger_search(true, false);
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s (puedes combinar varias)", kRatioPills[i].tip);
    }

    ImGui::Dummy(ImVec2(0.0f, 6.0f));
    ImGui::Separator();
    ImGui::Dummy(ImVec2(0.0f, 6.0f));

    // 2. Categorías
    SectionLabel("CATEGORÍAS");
    struct BaseCat {
        const char* id; const char* label; IconFn icon; bool* v; const char* tip; ImU32 tint;
    };
    BaseCat base_cats[4] = {
        { "##cat_gen", "General",   icons::DrawSparkle, &cat_general_, "Arte digital, paisajes, objetos y catálogo general", 0 },
        { "##cat_ani", "Anime",     icons::DrawAnime,   &cat_anime_,   "Anime, manga e ilustración japonesa", 0 },
        { "##cat_peo", "Personas",  icons::DrawUser,    &cat_people_,  "Retratos, modelos y fotografía", 0 },
        { "##cat_ske", "Sugerente", icons::DrawAlert,   &cat_sketchy_, "Incluir contenido sugerente (Sketchy)", IM_COL32(239, 68, 68, 255) }
    };
    const float cw2 = std::floor((av - g) * 0.5f);
    for (int i = 0; i < 4; ++i) {
        if (i % 2 != 0) ImGui::SameLine(0.0f, g);
        if (PillToggle(base_cats[i].id, base_cats[i].icon, base_cats[i].label, *base_cats[i].v, cw2, 27.0f, *base_cats[i].v ? base_cats[i].tint : 0)) {
            *base_cats[i].v = !*base_cats[i].v;
            trigger_search(true, false);
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", base_cats[i].tip);
    }

    ImGui::Dummy(ImVec2(0.0f, 6.0f));
    ImGui::Separator();
    ImGui::Dummy(ImVec2(0.0f, 6.0f));

    // 3. Temáticas combinables (multi-selección real)
    const bool any_thematic = cat_nature_ || cat_gaming_ || cat_cyberpunk_ || cat_digital_art_ ||
                              cat_space_ || cat_vehicles_ || cat_fantasy_ || cat_minimalism_ ||
                              cat_animals_ || cat_architecture_;
    {
        SectionLabel("TEMÁTICAS (COMBINABLES)");
        if (any_thematic) {
            ImGui::SameLine(std::max(175.0f, av - 76.0f));
            if (PillToggle("##clr_them", icons::DrawReset, "Limpiar", false, 76.0f, 20.0f)) {
                clear_thematic_categories();
                trigger_search(true, false);
            }
        }
    }
    struct ThematicCat {
        const char* id; const char* label; IconFn icon; bool* v; const char* tip;
    };
    ThematicCat thematic_cats[10] = {
        { "##cat_m",  "Paisajes",     icons::DrawMountain,     &cat_nature_,       "Añade +landscape (puedes combinar varias temáticas)" },
        { "##cat_g",  "Videojuegos",  icons::DrawGamepad,      &cat_gaming_,       "Añade +\"video games\"" },
        { "##cat_c",  "Cyberpunk",    icons::DrawBolt,         &cat_cyberpunk_,    "Añade +cyberpunk" },
        { "##cat_d",  "Arte Digital", icons::DrawPalette,      &cat_digital_art_,  "Añade +\"digital art\"" },
        { "##cat_s",  "Espacio",      icons::DrawSpace,        &cat_space_,        "Añade +space" },
        { "##cat_v",  "Vehículos",    icons::DrawVehicles,     &cat_vehicles_,     "Añade +car" },
        { "##cat_f",  "Fantasía",     icons::DrawFantasy,      &cat_fantasy_,      "Añade +fantasy" },
        { "##cat_mn", "Minimalista",  icons::DrawMinimalism,   &cat_minimalism_,   "Añade +minimalism" },
        { "##cat_an", "Animales",     icons::DrawAnimals,      &cat_animals_,      "Añade +animals" },
        { "##cat_ar", "Arquitectura", icons::DrawArchitecture, &cat_architecture_, "Añade +architecture" }
    };
    for (int i = 0; i < 10; ++i) {
        if (i % 2 != 0) ImGui::SameLine(0.0f, g);
        if (PillToggle(thematic_cats[i].id, thematic_cats[i].icon, thematic_cats[i].label, *thematic_cats[i].v, cw2, 27.0f)) {
            *thematic_cats[i].v = !*thematic_cats[i].v;
            trigger_search(true, false);
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", thematic_cats[i].tip);
    }
}

void UIManager::render_filters_drawer() {
    using namespace theme;
    ImGuiViewport* vp = ImGui::GetMainViewport();
    const bool pinned = is_filters_pinned_active(vp->WorkSize.x);
    float t = pinned ? 1.0f : Animate(ImGui::GetID("##FilterDrawerSlide"), show_filters_ ? 1.0f : 0.0f, 13.0f);
    if (t <= 0.01f) {
        return;
    }

    const float margin = pinned ? 10.0f : 12.0f;
    const float drawer_w = pinned
        ? std::clamp(vp->WorkSize.x * 0.30f, 360.0f, 412.0f)
        : std::clamp(vp->WorkSize.x * 0.34f, 368.0f, 430.0f);
    const float drawer_h = std::max(260.0f, vp->WorkSize.y - margin * 2.0f);
    const float target_x = vp->WorkPos.x + vp->WorkSize.x - drawer_w - margin;
    const float start_x = vp->WorkPos.x + vp->WorkSize.x + 12.0f;
    const float cur_x = start_x + (target_x - start_x) * t;
    const float cur_y = vp->WorkPos.y + margin;

    // Velo suave translúcido solo cuando es flotante (cuando está anclado deja ver la galería libremente)
    if (show_filters_ && !pinned) {
        ImGui::SetNextWindowPos(vp->WorkPos);
        ImGui::SetNextWindowSize(vp->WorkSize);
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.015f, 0.02f, 0.035f, 0.40f * t));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
        ImGuiWindowFlags veil_flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                                      ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings |
                                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoInputs;
        ImGui::Begin("##FilterDrawerVeil", nullptr, veil_flags);
        ImGui::End();
        ImGui::PopStyleVar(2);
        ImGui::PopStyleColor();
    }

    ImGui::SetNextWindowPos(ImVec2(cur_x, cur_y), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(drawer_w, drawer_h), ImGuiCond_Always);

    ImGui::PushStyleColor(ImGuiCol_WindowBg, v4(kSurface));
    ImGui::PushStyleColor(ImGuiCol_Border, v4(kBorderHi));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 18.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18.0f, 16.0f));

    ImGuiWindowFlags drawer_flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                                    ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse |
                                    ImGuiWindowFlags_NoSavedSettings;

    if (ImGui::Begin("##FilterDrawerWindow", nullptr, drawer_flags)) {
        // En modo flotante, cerrar al hacer clic fuera (si no hay un popup abierto)
        if (show_filters_ && !pinned && ImGui::IsMouseClicked(ImGuiMouseButton_Left) &&
            !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId)) {
            ImVec2 mp = ImGui::GetIO().MousePos;
            ImVec2 w0 = ImGui::GetWindowPos();
            ImVec2 w1(w0.x + ImGui::GetWindowSize().x, w0.y + ImGui::GetWindowSize().y);
            bool in_top_bar = (mp.y < vp->WorkPos.y + 56.0f);
            if (!in_top_bar && (mp.x < w0.x || mp.x > w1.x || mp.y < w0.y || mp.y > w1.y)) {
                show_filters_ = false;
            }
        }

        const int active_filters = get_active_filter_count();
        auto& cfg = Config::instance();

        // --- Cabecera fija del drawer ---
        {
            float hh = 28.0f;
            ImVec2 p = ImGui::GetCursorScreenPos();
            ImDrawList* dl = ImGui::GetWindowDrawList();
            {
                FontScope fs(fonts().semibold, 16.0f);
                ImVec2 tsz = ImGui::CalcTextSize("Filtros");
                dl->AddText(ImVec2(p.x, std::round(p.y + (hh - tsz.y) * 0.5f)), kText, "Filtros");
            }

            const float close_w = 28.0f;
            const float pin_w = 28.0f;
            const float reset_w = 92.0f;
            const float right_edge = ImGui::GetContentRegionMax().x;
            const bool can_pin = (vp->WorkSize.x >= 1120.0f);

            ImGui::SetCursorPosX(right_edge - close_w - 6.0f - pin_w - 6.0f - reset_w);
            if (theme::Button("##DrawerReset", icons::DrawReset, "Limpiar", ImVec2(reset_w, hh),
                              ButtonKind::Ghost, active_filters > 0)) {
                reset_filters();
                trigger_search(true, true);
            }
            ImGui::SameLine(0.0f, 6.0f);
            if (PillToggle("##DrawerPin", icons::DrawPin, "", cfg.pin_filters_panel && can_pin, pin_w, hh)) {
                cfg.pin_filters_panel = !cfg.pin_filters_panel;
                save_user_preferences();
                if (cfg.pin_filters_panel && !can_pin) {
                    show_toast("Anclado listo (se activa en ventanas de ≥ 1120 px de ancho)", true, 3.0f);
                }
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip(cfg.pin_filters_panel
                    ? "Desanclar panel (volver a modo flotante)"
                    : "Anclar panel a la derecha sin tapar la galería");
            }
            ImGui::SameLine(0.0f, 6.0f);
            if (theme::Button("##DrawerClose", icons::DrawClose, "", ImVec2(close_w, hh), ButtonKind::Secondary)) {
                show_filters_ = false;
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Cerrar panel de filtros (Esc)");
        }

        ImGui::Dummy(ImVec2(0.0f, 4.0f));

        // --- Barra de 3 pestañas ergonómicas con contador por sección ---
        {
            const int c_basic = get_basic_filter_count();
            const int c_color = get_color_filter_count();
            const int c_cont  = get_content_filter_count();
            std::string l_basic = c_basic > 0 ? ("Básico · " + std::to_string(c_basic)) : "Básico";
            std::string l_color = c_color > 0 ? ("Color · " + std::to_string(c_color)) : "Color";
            std::string l_cont  = c_cont > 0  ? ("Contenido · " + std::to_string(c_cont)) : "Contenido";

            const float av = ImGui::GetContentRegionAvail().x;
            const float tg = 5.0f;
            const float tw = std::floor((av - 2.0f * tg) / 3.0f);

            if (PillToggle("##ftab_basic", icons::DrawFilterSliders, l_basic.c_str(),
                           active_filter_tab_ == FilterDrawerTab::Basic, tw, 30.0f)) {
                active_filter_tab_ = FilterDrawerTab::Basic;
            }
            ImGui::SameLine(0.0f, tg);
            if (PillToggle("##ftab_color", icons::DrawPalette, l_color.c_str(),
                           active_filter_tab_ == FilterDrawerTab::Color, tw, 30.0f)) {
                active_filter_tab_ = FilterDrawerTab::Color;
            }
            ImGui::SameLine(0.0f, tg);
            if (PillToggle("##ftab_cont", icons::DrawSparkle, l_cont.c_str(),
                           active_filter_tab_ == FilterDrawerTab::Content, tw, 30.0f)) {
                active_filter_tab_ = FilterDrawerTab::Content;
            }
        }

        ImGui::Dummy(ImVec2(0.0f, 4.0f));
        ImGui::Separator();
        ImGui::Dummy(ImVec2(0.0f, 4.0f));

        // --- Cuerpo limpio por pestaña (prácticamente sin scroll) ---
        ImGui::BeginChild("##DrawerScrollBody", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None);
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(6.0f, 6.0f));
        {
            if (active_filter_tab_ == FilterDrawerTab::Basic) {
                render_filters_tab_basic();
            } else if (active_filter_tab_ == FilterDrawerTab::Color) {
                render_filters_tab_color();
            } else {
                render_filters_tab_content();
            }
            ImGui::Dummy(ImVec2(0.0f, 10.0f));
        }
        ImGui::PopStyleVar();
        ImGui::EndChild();
    }
    ImGui::End();

    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);
}

namespace {

float compute_popup_fade_alpha(const char* popup_id, bool& was_open, std::chrono::steady_clock::time_point& opened_at) {
    bool is_open = ImGui::IsPopupOpen(popup_id);
    if (!is_open) {
        was_open = false;
        return 1.0f;
    }
    auto now = std::chrono::steady_clock::now();
    if (!was_open) {
        was_open = true;
        opened_at = now;
    }
    float elapsed = std::chrono::duration<float>(now - opened_at).count();
    float u = std::clamp(elapsed / 0.12f, 0.0f, 1.0f);
    if (u < 1.0f) {
        theme::mark_animating();
    }
    float inv = 1.0f - u;
    return 1.0f - inv * inv * inv;
}

} // namespace

void UIManager::render_visual_comfort_popup() {
    using namespace theme;
    ImGuiViewport* vp = ImGui::GetMainViewport();
    const float max_pop_h = std::max(280.0f, vp->WorkSize.y - 72.0f);
    const bool is_open = ImGui::IsPopupOpen("##VisualComfortPopup");
    const float pop_alpha = compute_popup_fade_alpha("##VisualComfortPopup", theme_popup_fade_.was_open, theme_popup_fade_.opened_at);
    if (is_open) {
        if (theme_popup_anchor_.x > 0.0f && theme_popup_anchor_.y > 0.0f) {
            float sx = std::min(theme_popup_anchor_.x, vp->WorkPos.x + vp->WorkSize.x - 392.0f);
            ImGui::SetNextWindowPos(ImVec2(std::max(vp->WorkPos.x + 10.0f, sx), theme_popup_anchor_.y - 8.0f),
                                    ImGuiCond_Always, ImVec2(0.0f, 1.0f));
        }
        ImGui::SetNextWindowSizeConstraints(ImVec2(376.0f, 0.0f), ImVec2(396.0f, max_pop_h));
    }
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, pop_alpha);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16.0f, 14.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.0f, 8.0f));

    if (ImGui::BeginPopup("##VisualComfortPopup")) {
        auto& cfg = Config::instance();
        const float w_pop = 344.0f;
        ImGui::Dummy(ImVec2(w_pop, 0.0f));

        // 3 pestañas limpias: [ Temas | Personalizado | Interfaz ] (evita saltos de altura)
        {
            const float tg = 5.0f;
            const float tw = std::floor((w_pop - 2.0f * tg) / 3.0f);
            if (PillToggle("##ap_tab_thm", icons::DrawPalette, "Temas",
                           active_appearance_tab_ == AppearanceTab::Themes, tw, 28.0f)) {
                active_appearance_tab_ = AppearanceTab::Themes;
            }
            ImGui::SameLine(0.0f, tg);
            if (PillToggle("##ap_tab_cus", icons::DrawSparkle, "Personalizado",
                           active_appearance_tab_ == AppearanceTab::Custom, tw, 28.0f)) {
                active_appearance_tab_ = AppearanceTab::Custom;
            }
            ImGui::SameLine(0.0f, tg);
            if (PillToggle("##ap_tab_ui", icons::DrawDesktop, "Interfaz",
                           active_appearance_tab_ == AppearanceTab::Interface, tw, 28.0f)) {
                active_appearance_tab_ = AppearanceTab::Interface;
            }
        }

        ImGui::Separator();

        struct AccentPreset { const char* name; const char* hex; };
        static constexpr AccentPreset kAccentSwatches[14] = {
            { "Índigo (#7c83ff)",       "#7c83ff" },
            { "Cobalto (#3b82f6)",      "#3b82f6" },
            { "Cielo (#38bdf8)",        "#38bdf8" },
            { "Turquesa (#2dd4bf)",     "#2dd4bf" },
            { "Salvia (#67b8a5)",       "#67b8a5" },
            { "Esmeralda (#34d399)",    "#34d399" },
            { "Lima (#a3e635)",         "#a3e635" },
            { "Ámbar Arena (#d9a16b)",  "#d9a16b" },
            { "Oro (#f59e0b)",          "#f59e0b" },
            { "Terracota (#ea7c57)",    "#ea7c57" },
            { "Coral (#fb7185)",        "#fb7185" },
            { "Carmesí (#ef4444)",      "#ef4444" },
            { "Lavanda (#c084fc)",      "#c084fc" },
            { "Rosa Polvo (#e6a9a7)",   "#e6a9a7" }
        };

        const ImGuiColorEditFlags picker_flags =
            ImGuiColorEditFlags_NoAlpha |
            ImGuiColorEditFlags_PickerHueWheel |
            ImGuiColorEditFlags_DisplayHex;

        if (active_appearance_tab_ == AppearanceTab::Themes) {
            SectionLabel("TEMAS CURADOS");
            const float bw = std::floor((w_pop - 6.0f) * 0.5f);
            for (int i = 0; i < kNumAtmospheres; ++i) {
                if (i % 2 != 0) ImGui::SameLine(0.0f, 6.0f);
                auto atm = static_cast<ThemeAtmosphere>(i);
                bool active = (!cfg.custom_theme_enabled && cfg.theme_preset == i);
                std::string id = "##atm_" + std::to_string(i);
                if (RenderThemePresetButton(id.c_str(), atmosphere_name(atm),
                                            atmosphere_preview_bg(atm), atmosphere_preview_swatch(atm),
                                            active, bw, 31.0f)) {
                    apply_theme_atmosphere(i);
                }
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("%s", atmosphere_description(atm));
                }
            }

            ImGui::Separator();
            {
                SectionLabel("COLOR DE ACENTO");
                if (cfg.custom_accent_enabled) {
                    ImGui::SameLine(std::max(170.0f, w_pop - 94.0f));
                    if (PillToggle("##reset_acc_t", icons::DrawReset, "Del tema", false, 94.0f, 20.0f)) {
                        cfg.custom_accent_enabled = false;
                        auto atm = static_cast<ThemeAtmosphere>(std::clamp(cfg.theme_preset, 0, kNumAtmospheres - 1));
                        parse_hex_rgb(atmosphere_default_accent_hex(atm), custom_accent_rgb_);
                        request_theme_refresh(true, /*animate=*/true);
                    }
                    if (ImGui::IsItemHovered()) {
                        ImGui::SetTooltip("Restaurar el color de acento original del tema");
                    }
                }
            }

            const float acc_d = 24.0f;
            const float acc_gap = std::floor((w_pop - acc_d * 7.0f) / 6.0f);
            std::string cur_acc_hex = format_hex_rgb(custom_accent_rgb_);
            for (int i = 0; i < 14; ++i) {
                if (i % 7 != 0) ImGui::SameLine(0.0f, acc_gap);
                float ar[3] = {};
                parse_hex_rgb(kAccentSwatches[i].hex, ar);
                ImU32 acol = make_col(ar[0], ar[1], ar[2]);
                bool sel = (cur_acc_hex == kAccentSwatches[i].hex);
                std::string aid = "##acc_sw_" + std::to_string(i);
                if (RenderColorSwatch(aid.c_str(), acol, sel, false, kAccentSwatches[i].name, acc_d)) {
                    custom_accent_rgb_[0] = ar[0];
                    custom_accent_rgb_[1] = ar[1];
                    custom_accent_rgb_[2] = ar[2];
                    cfg.custom_accent_enabled = true;
                    request_theme_refresh(true, /*animate=*/true);
                }
            }
        } else if (active_appearance_tab_ == AppearanceTab::Custom) {
            SectionLabel("TEMA PERSONALIZADO");

            if (ToggleSwitch("##sw_custom_theme", &cfg.custom_theme_enabled,
                             "Permite elegir cualquier color de fondo y paneles con rueda cromática y HEX")) {
                if (cfg.custom_theme_enabled) {
                    col_to_rgb(kBg, custom_bg_rgb_);
                    col_to_rgb(kSurface, custom_surface_rgb_);
                    col_to_rgb(kAccent, custom_accent_rgb_);
                }
                request_theme_refresh(true);
            }
            ImGui::SameLine(0.0f, 8.0f);
            ImGui::TextUnformatted("Activar fondo personalizado");

            if (cfg.custom_theme_enabled) {
                // Bases rápidas para iniciar un tema propio sin empezar desde cero
                struct BgSeed { const char* name; const char* hex; };
                static constexpr BgSeed kBgSeeds[8] = {
                    { "OLED Negro (#000000)",       "#000000" },
                    { "Noche Índigo (#0d0f14)",     "#0d0f14" },
                    { "Grafito Cálido (#141210)",   "#141210" },
                    { "Bosque Pino (#0c1211)",      "#0c1211" },
                    { "Pizarra Nórdica (#191e28)",  "#191e28" },
                    { "Amatista (#16131f)",         "#16131f" },
                    { "Abismo Marino (#0b1526)",    "#0b1526" },
                    { "Papel Cálido (#f2efe9)",     "#f2efe9" }
                };
                const float bg_d = 22.0f;
                const float bg_gap = std::floor((w_pop - bg_d * 8.0f) / 7.0f);
                std::string cur_bg_hex = format_hex_rgb(custom_bg_rgb_);
                for (int i = 0; i < 8; ++i) {
                    if (i > 0) ImGui::SameLine(0.0f, bg_gap);
                    float sr[3] = {};
                    parse_hex_rgb(kBgSeeds[i].hex, sr);
                    ImU32 scol = make_col(sr[0], sr[1], sr[2]);
                    bool sel = (cur_bg_hex == kBgSeeds[i].hex);
                    std::string sid = "##bg_seed_" + std::to_string(i);
                    if (RenderColorSwatch(sid.c_str(), scol, sel, false, kBgSeeds[i].name, bg_d)) {
                        custom_bg_rgb_[0] = sr[0];
                        custom_bg_rgb_[1] = sr[1];
                        custom_bg_rgb_[2] = sr[2];
                        request_theme_refresh(true, /*animate=*/true);
                    }
                }

                ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 10.0f);
                ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(10.0f, 6.0f));
                ImGui::SetNextItemWidth(w_pop - 122.0f);
                if (ImGui::ColorEdit3("Color de fondo##FullCustomBg", custom_bg_rgb_, picker_flags)) {
                    request_theme_refresh(false);
                    theme_prefs_dirty_ = true;
                }
                if (ImGui::IsItemDeactivatedAfterEdit()) {
                    request_theme_refresh(true);
                }

                if (ToggleSwitch("##sw_custom_surf", &cfg.custom_panels_enabled,
                                 "Ajusta el color de barras y paneles aparte del color de fondo")) {
                    if (cfg.custom_panels_enabled) {
                        col_to_rgb(kSurface, custom_surface_rgb_);
                    }
                    request_theme_refresh(true);
                }
                ImGui::SameLine(0.0f, 8.0f);
                ImGui::TextUnformatted("Color de paneles independiente");

                if (cfg.custom_panels_enabled) {
                    ImGui::SetNextItemWidth(w_pop - 122.0f);
                    if (ImGui::ColorEdit3("Color de paneles##FullCustomSurf", custom_surface_rgb_, picker_flags)) {
                        request_theme_refresh(false);
                        theme_prefs_dirty_ = true;
                    }
                    if (ImGui::IsItemDeactivatedAfterEdit()) {
                        request_theme_refresh(true);
                    }
                } else {
                    FontScope fs(fonts().regular, kFontCaption);
                    ImGui::TextColored(v4(kTextSubtle), "Paneles, bordes y contraste se calculan automáticamente.");
                }
                ImGui::PopStyleVar(2);
            } else {
                FontScope fs(fonts().regular, kFontSmall);
                ImGui::TextColored(v4(kTextSubtle), "Activa el interruptor para personalizar libremente fondo y paneles.");
            }

            ImGui::Separator();
            {
                SectionLabel("COLOR DE ACENTO (RUEDA Y HEX)");
                if (cfg.custom_accent_enabled) {
                    ImGui::SameLine(std::max(170.0f, w_pop - 94.0f));
                    if (PillToggle("##reset_acc_c", icons::DrawReset, "Del tema", false, 94.0f, 20.0f)) {
                        cfg.custom_accent_enabled = false;
                        auto atm = static_cast<ThemeAtmosphere>(std::clamp(cfg.theme_preset, 0, kNumAtmospheres - 1));
                        parse_hex_rgb(atmosphere_default_accent_hex(atm), custom_accent_rgb_);
                        request_theme_refresh(true);
                    }
                }
            }
            ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 10.0f);
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(10.0f, 6.0f));
            ImGui::SetNextItemWidth(w_pop - 122.0f);
            if (ImGui::ColorEdit3("Color de acento##DetailedAccent", custom_accent_rgb_, picker_flags)) {
                cfg.custom_accent_enabled = true;
                request_theme_refresh(false);
                theme_prefs_dirty_ = true;
            }
            if (ImGui::IsItemDeactivatedAfterEdit()) {
                request_theme_refresh(true);
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Haz clic en el cuadro de color para abrir la rueda HSV o edita el HEX");
            }
            ImGui::PopStyleVar(2);
        } else {
            SectionLabel("COMODIDAD VISUAL");

            if (ToggleSwitch("##sw_clean_gallery", &cfg.clean_gallery_view,
                             "Muestra tarjetas limpias y revela la resolución y colores al pasar el cursor")) {
                save_user_preferences();
            }
            ImGui::SameLine(0.0f, 8.0f);
            ImGui::TextUnformatted("Vista limpia de galería");

            if (ToggleSwitch("##sw_fs_controls", &cfg.auto_hide_fullscreen_controls,
                             "En pantalla completa oculta suavemente los botones tras unos segundos sin mover el ratón")) {
                save_user_preferences();
            }
            ImGui::SameLine(0.0f, 8.0f);
            ImGui::TextUnformatted("Ocultar controles en pantalla completa");

            if (ToggleSwitch("##sw_pin_filters", &cfg.pin_filters_panel,
                             "En ventanas anchas (≥ 1120 px) fija el panel de filtros a la derecha sin tapar la galería")) {
                save_user_preferences();
            }
            ImGui::SameLine(0.0f, 8.0f);
            ImGui::TextUnformatted("Anclar panel de filtros en pantallas anchas");
        }

        ImGui::EndPopup();
    } else if (theme_prefs_dirty_) {
        request_theme_refresh(true);
        theme_prefs_dirty_ = false;
    }
    ImGui::PopStyleVar(3);
}

void UIManager::render_desktop_automation_popup() {
    using namespace theme;
    ImGuiViewport* vp = ImGui::GetMainViewport();
    const float max_pop_h = std::max(280.0f, vp->WorkSize.y - 76.0f);
    const bool is_open = ImGui::IsPopupOpen("##DesktopAutoPopup");
    const float pop_alpha = compute_popup_fade_alpha("##DesktopAutoPopup", desktop_popup_fade_.was_open, desktop_popup_fade_.opened_at);
    if (is_open) {
        if (desktop_popup_anchor_.x > 0.0f && desktop_popup_anchor_.y > 0.0f) {
            float sx = std::min(desktop_popup_anchor_.x, vp->WorkPos.x + vp->WorkSize.x - 404.0f);
            ImGui::SetNextWindowPos(ImVec2(std::max(vp->WorkPos.x + 10.0f, sx), desktop_popup_anchor_.y - 8.0f),
                                    ImGuiCond_Always, ImVec2(0.0f, 1.0f));
        }
        ImGui::SetNextWindowSizeConstraints(ImVec2(388.0f, 0.0f), ImVec2(408.0f, max_pop_h));
    }
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, pop_alpha);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16.0f, 14.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.0f, 8.0f));

    if (ImGui::BeginPopup("##DesktopAutoPopup")) {
        auto& cfg = Config::instance();
        const float w_pop = 356.0f;
        ImGui::Dummy(ImVec2(w_pop, 0.0f));

        // 2 pestañas limpias: [ Pantallas | Rotación ]
        {
            const float tg = 6.0f;
            const float tw = std::floor((w_pop - tg) * 0.5f);
            if (PillToggle("##desk_tab_disp", icons::DrawDesktop, "Pantallas",
                           active_desktop_tab_ == DesktopTab::Displays, tw, 29.0f)) {
                active_desktop_tab_ = DesktopTab::Displays;
            }
            ImGui::SameLine(0.0f, tg);
            std::string rot_lbl = cfg.slideshow_interval_minutes > 0
                ? ("Rotación · " + (cfg.slideshow_interval_minutes >= 60
                      ? (std::to_string(cfg.slideshow_interval_minutes / 60) + "h")
                      : (std::to_string(cfg.slideshow_interval_minutes) + "m")))
                : "Rotación";
            if (PillToggle("##desk_tab_rot", icons::DrawClock, rot_lbl.c_str(),
                           active_desktop_tab_ == DesktopTab::Rotation, tw, 29.0f)) {
                active_desktop_tab_ = DesktopTab::Rotation;
            }
        }

        ImGui::Separator();

        if (active_desktop_tab_ == DesktopTab::Displays) {
            SectionLabel("PANTALLA DE DESTINO");
            if (PillToggle("##mon_all", icons::DrawDesktop, "Todas las pantallas", cfg.target_monitor.empty(), w_pop, 28.0f)) {
                cfg.target_monitor.clear();
                save_user_preferences();
            }
            for (size_t i = 0; i < detected_monitors_.size(); ++i) {
                const auto& m = detected_monitors_[i];
                std::string id = "##mon_" + std::to_string(i);
                bool sel = (cfg.target_monitor == m.name);
                if (PillToggle(id.c_str(), icons::DrawDesktop, m.label.c_str(), sel, w_pop, 28.0f)) {
                    cfg.target_monitor = sel ? "" : m.name;
                    save_user_preferences();
                }
            }
            if (theme::Button("##RefreshMons", icons::DrawReset, "Actualizar pantallas", ImVec2(w_pop, 26.0f), ButtonKind::Ghost)) {
                refresh_monitors();
            }

            // Historial reciente: restaurar fondo anterior en 1 clic
            auto prev_opt = LibraryManager::instance().peek_previous_applied();
            if (prev_opt.has_value()) {
                ImGui::Separator();
                SectionLabel("HISTORIAL RECIENTE");
                std::string prev_name = !prev_opt->id.empty()
                    ? ("#" + prev_opt->id)
                    : fs::path(prev_opt->path).filename().string();
                std::string undo_lbl = "Restaurar anterior (" + prev_name + ") · Ctrl+Z";
                if (theme::Button("##UndoWallpaperBtn", icons::DrawReset, undo_lbl.c_str(), ImVec2(w_pop, 32.0f), ButtonKind::Secondary)) {
                    undo_last_wallpaper_async();
                    ImGui::CloseCurrentPopup();
                }
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("Volver inmediatamente a: %s", prev_opt->path.c_str());
                }
            }

            ImGui::Separator();
            {
                SectionLabel("CARPETA DE DESCARGA");
                if (has_native_dir_picker_) {
                    bool picker_busy = false;
                    if (dir_picker_state_) {
                        std::lock_guard<std::mutex> lock(dir_picker_state_->mutex);
                        picker_busy = dir_picker_state_->running;
                    }
                    ImGui::SameLine(std::max(170.0f, w_pop - 96.0f));
                    if (theme::Button("##BrowseWallDir", icons::DrawFolder,
                                      picker_busy ? "Abriendo…" : "Explorar…",
                                      ImVec2(96.0f, 22.0f), ButtonKind::Secondary, !picker_busy)) {
                        launch_directory_picker_async();
                    }
                    if (ImGui::IsItemHovered()) {
                        ImGui::SetTooltip("Elegir carpeta con el selector gráfico del sistema");
                    }
                }
            }

            {
                const float save_w = 74.0f;
                const float gap_d = 6.0f;
                ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 10.0f);
                ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(10.0f, 6.0f));
                ImGui::SetNextItemWidth(w_pop - save_w - gap_d);
                bool enter_dir = ImGui::InputTextWithHint(
                    "##WallpaperDirInput", "~/Imágenes/Wallpapers",
                    wallpaper_dir_buf_, sizeof(wallpaper_dir_buf_),
                    ImGuiInputTextFlags_EnterReturnsTrue
                );
                ImGui::PopStyleVar(2);

                ImGui::SameLine(0.0f, gap_d);
                bool save_dir = theme::Button("##ApplyWallDirBtn", nullptr, "Guardar", ImVec2(save_w, 28.0f), ButtonKind::Primary);
                if (enter_dir || save_dir) {
                    apply_wallpaper_dir_input(wallpaper_dir_buf_, true);
                }
            }

            if (!wallpaper_dir_error_.empty()) {
                FontScope fserr(fonts().regular, kFontCaption);
                ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + w_pop);
                ImGui::TextColored(v4(kDanger), "%s", wallpaper_dir_error_.c_str());
                ImGui::PopTextWrapPos();
            }

            // Presets rápidos de carpeta
            {
                fs::path p_def = Config::get_default_wallpaper_path();
                fs::path p_pic = Config::detect_pictures_directory();
                fs::path p_home_w = Config::get_home_directory() / "Wallpapers";
                struct DirPreset { const char* id; const char* lbl; fs::path path; };
                const DirPreset presets[3] = {
                    { "##dp_def",  "Predeterminada", p_def },
                    { "##dp_pic",  "Imágenes",       p_pic },
                    { "##dp_home", "~/Wallpapers",   p_home_w }
                };
                const float pw = std::floor((w_pop - 2.0f * 5.0f) / 3.0f);
                for (int i = 0; i < 3; ++i) {
                    if (i > 0) ImGui::SameLine(0.0f, 5.0f);
                    bool is_cur = (cfg.wallpaper_dir == presets[i].path);
                    if (PillToggle(presets[i].id, nullptr, presets[i].lbl, is_cur, pw, 24.0f)) {
                        apply_wallpaper_dir_input(presets[i].path.string(), true);
                    }
                    if (ImGui::IsItemHovered()) {
                        ImGui::SetTooltip("%s", presets[i].path.string().c_str());
                    }
                }
            }

            ImGui::Separator();
            SectionLabel("INTEGRACIÓN CON EL ESCRITORIO");
            if (ToggleSwitch("##sw_desktop_accent", &cfg.sync_desktop_accent,
                             "Actualiza el color de acento del sistema (KDE Plasma o comando externo) al aplicar un fondo")) {
                save_user_preferences();
            }
            ImGui::SameLine(0.0f, 8.0f);
            ImGui::TextUnformatted("Adaptar acento del sistema al fondo");

            ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 10.0f);
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(12.0f, 6.0f));
            ImGui::SetNextItemWidth(w_pop);
            if (ImGui::InputTextWithHint("##PostApplyCmd", "Comando tras aplicar: matugen image %f / wal -i %f",
                                         post_apply_cmd_buf_, sizeof(post_apply_cmd_buf_), ImGuiInputTextFlags_EnterReturnsTrue)) {
                save_user_preferences();
                show_overlay_toast("Comando tras aplicar guardado", ToastKind::Success, 2.5f);
            }
            if (ImGui::IsItemDeactivatedAfterEdit()) {
                save_user_preferences();
            }
            ImGui::PopStyleVar(2);
        } else {
            SectionLabel("INTERVALO");
            struct RotOpt { const char* lbl; int mins; };
            const RotOpt rots[5] = { { "Apagado", 0 }, { "5m", 5 }, { "15m", 15 }, { "30m", 30 }, { "1h", 60 } };
            float rw = std::floor((w_pop - 4.0f * 5.0f) / 5.0f);
            for (int i = 0; i < 5; ++i) {
                if (i > 0) ImGui::SameLine(0.0f, 5.0f);
                std::string rid = std::string("##rot_") + rots[i].lbl;
                if (PillToggle(rid.c_str(), nullptr, rots[i].lbl, cfg.slideshow_interval_minutes == rots[i].mins, rw, 27.0f)) {
                    cfg.slideshow_interval_minutes = rots[i].mins;
                    reset_auto_rotate_timer();
                    save_user_preferences();
                    if (bg_timer_enabled_ && cfg.slideshow_interval_minutes > 0) {
                        std::string msg;
                        (void)LibraryManager::configure_background_rotation(cfg.slideshow_interval_minutes, platform::get_executable_path(), true, msg);
                    }
                }
            }

            ImGui::Dummy(ImVec2(0.0f, 2.0f));
            SectionLabel("FUENTE DE FONDOS");
            const char* src_names[3] = { "Favoritos", "Local", "Búsqueda" };
            float sw = std::floor((w_pop - 2.0f * 6.0f) / 3.0f);
            for (int i = 0; i < 3; ++i) {
                if (i > 0) ImGui::SameLine(0.0f, 6.0f);
                std::string sid = "##rsrc_" + std::to_string(i);
                if (PillToggle(sid.c_str(), nullptr, src_names[i], cfg.slideshow_source == i, sw, 26.0f)) {
                    cfg.slideshow_source = i;
                    save_user_preferences();
                }
            }

            if (LibraryManager::is_systemd_user_available()) {
                ImGui::Separator();
                SectionLabel("SEGUNDO PLANO");
                bool prev_bg = bg_timer_enabled_;
                if (ToggleSwitch("##sw_bg_timer", &bg_timer_enabled_,
                                 "Instala un temporizador ligero de systemd --user que cambia el fondo incluso con la app cerrada")) {
                    std::string msg;
                    int mins = cfg.slideshow_interval_minutes > 0 ? cfg.slideshow_interval_minutes : 30;
                    bool ok = LibraryManager::configure_background_rotation(
                        mins, platform::get_executable_path(), bg_timer_enabled_, msg
                    );
                    if (!ok) {
                        bg_timer_enabled_ = prev_bg;
                    }
                    show_overlay_toast(msg, ok ? ToastKind::Success : ToastKind::Error, 3.8f);
                }
                ImGui::SameLine(0.0f, 8.0f);
                ImGui::TextUnformatted("Continuar al cerrar (systemd --user)");

                FontScope fsn(fonts().regular, kFontCaption);
                ImGui::TextColored(v4(kTextSubtle), bg_timer_enabled_
                    ? "Temporizador systemd --user activo en segundo plano."
                    : "Solo rota mientras WallFinder esté abierto.");
            }

            ImGui::Dummy(ImVec2(0.0f, 4.0f));
            if (theme::Button("##RotateNowBtn", icons::DrawSparkle, "Cambiar ahora", ImVec2(w_pop, 34.0f), ButtonKind::Primary)) {
                trigger_random_rotation_async();
                ImGui::CloseCurrentPopup();
            }
        }

        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(3);
}

void UIManager::render_shortcuts_help_popup() {
    using namespace theme;
    ImGuiViewport* vp = ImGui::GetMainViewport();
    const float max_pop_h = std::max(260.0f, vp->WorkSize.y - 76.0f);
    const bool is_open = ImGui::IsPopupOpen("##ShortcutsHelpPopup");
    const float pop_alpha = compute_popup_fade_alpha("##ShortcutsHelpPopup", shortcuts_popup_fade_.was_open, shortcuts_popup_fade_.opened_at);
    if (is_open) {
        if (shortcuts_popup_anchor_.x > 0.0f && shortcuts_popup_anchor_.y > 0.0f) {
            float sx = std::max(vp->WorkPos.x + 340.0f, std::min(shortcuts_popup_anchor_.x, vp->WorkPos.x + vp->WorkSize.x - 12.0f));
            ImGui::SetNextWindowPos(ImVec2(sx, shortcuts_popup_anchor_.y - 8.0f),
                                    ImGuiCond_Always, ImVec2(1.0f, 1.0f));
        }
        ImGui::SetNextWindowSizeConstraints(ImVec2(328.0f, 0.0f), ImVec2(348.0f, max_pop_h));
    }
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, pop_alpha);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16.0f, 14.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.0f, 6.0f));

    if (ImGui::BeginPopup("##ShortcutsHelpPopup")) {
        const float w_pop = 296.0f;
        ImGui::Dummy(ImVec2(w_pop, 0.0f));

        {
            FontScope fsh(fonts().semibold, kFontBase);
            ImGui::TextColored(v4(kText), "Atajos de teclado");
        }
        ImGui::Separator();

        ImDrawList* dl = ImGui::GetWindowDrawList();
        auto shortcut_row = [&](const char* desc, const char* keys) {
            const float row_h = 22.0f;
            ImVec2 origin = ImGui::GetCursorScreenPos();
            {
                FontScope fsl(fonts().regular, kFontSmall);
                ImVec2 dsz = ImGui::CalcTextSize(desc);
                dl->AddText(ImVec2(origin.x, std::round(origin.y + (row_h - dsz.y) * 0.5f)),
                            ImGui::GetColorU32(kTextMuted), desc);
            }
            {
                FontScope fsk(fonts().semibold, kFontCaption);
                ImVec2 ksz = ImGui::CalcTextSize(keys);
                const float kw = ksz.x + 14.0f;
                const float kh = 20.0f;
                ImVec2 ka(origin.x + w_pop - kw, std::round(origin.y + (row_h - kh) * 0.5f));
                ImVec2 kb(ka.x + kw, ka.y + kh);
                dl->AddRectFilled(ka, kb, ImGui::GetColorU32(kSurface2), 6.0f);
                dl->AddRect(ka, kb, ImGui::GetColorU32(kBorderHi), 6.0f);
                dl->AddText(ImVec2(std::round(ka.x + 7.0f), std::round(ka.y + (kh - ksz.y) * 0.5f)),
                            ImGui::GetColorU32(kText), keys);
            }
            ImGui::Dummy(ImVec2(w_pop, row_h));
        };

        SectionLabel("NAVEGACIÓN");
        shortcut_row("Buscar fondos", "/  o  Ctrl+F");
        shortcut_row("Explorar / Favoritos / Local", "Ctrl+1 · 2 · 3");
        shortcut_row("Deshacer fondo anterior", "Ctrl+Z");
        shortcut_row("Zoom de tarjetas", "Ctrl + / − / 0");

        ImGui::Dummy(ImVec2(0.0f, 2.0f));
        SectionLabel("CUADRÍCULA");
        shortcut_row("Mover selección", "Flechas / WASD");
        shortcut_row("Vista previa / Aplicar directo", "Enter / Shift+Enter");
        shortcut_row("Guardar en Favoritos", "L");

        ImGui::Dummy(ImVec2(0.0f, 2.0f));
        SectionLabel("VISOR Y PANTALLA COMPLETA");
        shortcut_row("Anterior / Siguiente", "← / →  o  Rueda");
        shortcut_row("Pantalla completa / Panel", "F  /  D");
        shortcut_row("Guardar / Aplicar / Zoom 1:1", "S  /  Enter  /  0");

        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(3);
}

void UIManager::render_gallery_toast_overlay(ImVec2 gallery_min, ImVec2 gallery_max) {
    using namespace theme;
    ToastState snap;
    {
        std::lock_guard<std::mutex> lock(toast_mutex_);
        if (!toast_.active) return;
        snap = toast_;
    }

    auto now = std::chrono::steady_clock::now();
    constexpr float kFadeInDur = 0.18f;
    constexpr float kFadeOutDur = 0.26f;

    float alpha = 1.0f;
    float slide_y = 0.0f;
    if (now >= snap.expires_at) {
        float out_el = std::chrono::duration<float>(now - snap.expires_at).count();
        float u = std::clamp(out_el / kFadeOutDur, 0.0f, 1.0f);
        if (u >= 1.0f) {
            dismiss_toast();
            return;
        }
        float inv = 1.0f - u;
        alpha = inv * inv;
        slide_y = 6.0f * u;
        theme::mark_animating();
    } else {
        float in_el = std::chrono::duration<float>(now - snap.created_at).count();
        if (in_el < kFadeInDur) {
            float u = std::clamp(in_el / kFadeInDur, 0.0f, 1.0f);
            float inv = 1.0f - u;
            alpha = 1.0f - inv * inv * inv;
            slide_y = 6.0f * (1.0f - alpha);
            theme::mark_animating();
        }
    }

    const float gallery_w = gallery_max.x - gallery_min.x;
    const float gallery_h = gallery_max.y - gallery_min.y;
    if (gallery_w < 220.0f || gallery_h < 72.0f) return;

    const float pill_h = 36.0f;
    const float max_pill_w = std::max(220.0f, gallery_w - 32.0f);
    const float retry_w = snap.show_retry ? 86.0f : 0.0f;
    const float close_w = 22.0f;

    FontScope fsm(fonts().medium, kFontSmall + 0.5f);
    ImVec2 full_msg_sz = ImGui::CalcTextSize(snap.message.c_str());
    float fixed_w = 14.0f + 15.0f + 8.0f + (snap.show_retry ? (10.0f + retry_w) : 0.0f) + 8.0f + close_w + 10.0f;
    float msg_max_w = std::max(80.0f, max_pill_w - fixed_w);

    std::string shown_msg = snap.message;
    if (full_msg_sz.x > msg_max_w && shown_msg.size() > 6) {
        while (shown_msg.size() > 4 && ImGui::CalcTextSize((shown_msg + "…").c_str()).x > msg_max_w) {
            shown_msg.pop_back();
            while (!shown_msg.empty() && (static_cast<unsigned char>(shown_msg.back()) & 0xC0) == 0x80) {
                shown_msg.pop_back();
            }
        }
        shown_msg += "…";
    }
    ImVec2 msg_sz = ImGui::CalcTextSize(shown_msg.c_str());
    const float pill_w = std::min(max_pill_w, fixed_w + msg_sz.x);

    ImVec2 win_pos(
        std::round(gallery_min.x + (gallery_w - pill_w) * 0.5f),
        std::round(gallery_max.y - pill_h - 14.0f + slide_y)
    );

    ImGui::SetNextWindowPos(win_pos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(pill_w, pill_h), ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, alpha);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);

    ImGuiWindowFlags toast_flags =
        ImGuiWindowFlags_NoDecoration |
        ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoScrollbar |
        ImGuiWindowFlags_NoScrollWithMouse |
        ImGuiWindowFlags_NoFocusOnAppearing |
        ImGuiWindowFlags_NoNav |
        ImGuiWindowFlags_NoBackground;

    if (ImGui::Begin("##GalleryToastOverlay", nullptr, toast_flags)) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImVec2 a = win_pos;
        ImVec2 b(win_pos.x + pill_w, win_pos.y + pill_h);
        const float r = pill_h * 0.5f;

        ImU32 accent_col = kAccentHover;
        IconFn icon_fn = icons::DrawSparkle;
        switch (snap.kind) {
            case ToastKind::Success: accent_col = kSuccess; icon_fn = icons::DrawCheck; break;
            case ToastKind::Warning: accent_col = kWarning; icon_fn = icons::DrawAlert; break;
            case ToastKind::Error:   accent_col = kDanger;  icon_fn = icons::DrawAlert; break;
            case ToastKind::Info:
            default:                 accent_col = kAccentHover; icon_fn = icons::DrawSparkle; break;
        }

        // Sombra sutil + cápsula translúcida bien contrastada
        dl->AddRectFilled(ImVec2(a.x, a.y + 2.0f), ImVec2(b.x, b.y + 3.0f),
                          ImGui::GetColorU32(IM_COL32(0, 0, 0, is_light_theme() ? 42 : 115)), r);
        ImVec4 bg_v4 = v4(kSurface);
        bg_v4.w = 0.96f;
        dl->AddRectFilled(a, b, ImGui::GetColorU32(bg_v4), r);

        ImU32 border_c = (snap.kind == ToastKind::Error || snap.kind == ToastKind::Warning)
            ? Lerp(kBorderHi, accent_col, 0.58f)
            : kBorderHi;
        dl->AddRect(a, b, ImGui::GetColorU32(border_c), r, 0, 1.15f);

        const float cy = std::round((a.y + b.y) * 0.5f);
        float cx = a.x + 14.0f;

        ImGui::BeginGroup();
        icon_fn(dl, ImVec2(cx + 7.5f, cy), 14.5f, ImGui::GetColorU32(accent_col));
        cx += 15.0f + 8.0f;
        dl->AddText(ImVec2(cx, std::round(cy - msg_sz.y * 0.5f)), ImGui::GetColorU32(kText), shown_msg.c_str());
        cx += msg_sz.x;

        if (snap.show_retry) {
            cx += 10.0f;
            ImGui::SetCursorScreenPos(ImVec2(cx, cy - 12.0f));
            if (theme::Button("##ToastRetryBtn", nullptr, "Reintentar", ImVec2(retry_w, 24.0f), ButtonKind::Primary)) {
                dismiss_toast();
                if (snap.retry_is_load_more) {
                    has_more_ = true;
                    last_load_more_time_ = {};
                    load_more();
                } else {
                    trigger_search(true, true);
                }
            }
            if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            cx += retry_w;
        }

        // Botón discreto '×' para descartar al instante
        ImVec2 close_pos(b.x - 10.0f - close_w, cy - close_w * 0.5f);
        ImGui::SetCursorScreenPos(close_pos);
        if (ImGui::InvisibleButton("##ToastCloseBtn", ImVec2(close_w, close_w))) {
            dismiss_toast();
        }
        bool close_hov = ImGui::IsItemHovered();
        ImVec2 close_c(close_pos.x + close_w * 0.5f, cy);
        if (close_hov) {
            dl->AddCircleFilled(close_c, 9.5f, ImGui::GetColorU32(kSurface3), 16);
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        }
        icons::DrawClose(dl, close_c, 9.5f, ImGui::GetColorU32(close_hov ? kText : kTextMuted));

        // Anclar límites de ventana en ImGui sin avisos de cursor
        ImGui::SetCursorScreenPos(win_pos);
        ImGui::Dummy(ImVec2(pill_w, pill_h));
        ImGui::EndGroup();

        // Pausar la expiración mientras el ratón esté encima para poder pulsar Reintentar cómodamente
        if (ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem)) {
            std::lock_guard<std::mutex> lock(toast_mutex_);
            if (toast_.active) {
                toast_.expires_at = std::max(toast_.expires_at, now + std::chrono::milliseconds(600));
            }
        }
    }
    ImGui::End();
    ImGui::PopStyleVar(3);
}

void UIManager::render_delete_confirm_modal() {
    if (!has_pending_delete_) return;
    if (request_delete_popup_) {
        ImGui::OpenPopup("Eliminar fondo del disco");
        request_delete_popup_ = false;
    }

    ImVec2 center = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(430.0f, 0.0f), ImGuiCond_Always);

    bool open = true;
    if (ImGui::BeginPopupModal("Eliminar fondo del disco", &open, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoCollapse)) {
        std::string fname = fs::path(pending_delete_item_.local_path).filename().string();
        ImGui::TextWrapped("¿Seguro que deseas eliminar permanentemente este archivo de tu carpeta de fondos?");
        ImGui::Dummy(ImVec2(0.0f, 6.0f));
        ImGui::TextColored(theme::v4(theme::kAccentHover), "%s", fname.c_str());
        ImGui::Dummy(ImVec2(0.0f, 10.0f));
        ImGui::Separator();
        ImGui::Dummy(ImVec2(0.0f, 8.0f));

        float avail = ImGui::GetContentRegionAvail().x;
        float bw = std::floor((avail - 10.0f) * 0.5f);
        if (theme::Button("##CancelDel", nullptr, "Cancelar", ImVec2(bw, 34.0f), theme::ButtonKind::Secondary)) {
            has_pending_delete_ = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine(0.0f, 10.0f);
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.75f, 0.22f, 0.26f, 1.0f));
        if (theme::Button("##ConfirmDel", icons::DrawClose, "Eliminar", ImVec2(bw, 34.0f), theme::ButtonKind::Primary)) {
            bool ok = LibraryManager::delete_local_wallpaper(pending_delete_item_.local_path, Config::instance().wallpaper_dir);
            if (ok) {
                show_toast("Eliminado: " + fname, true, 3.0f);
                if (active_tab_ == ActiveTab::Downloads) {
                    refresh_local_tab_items();
                } else {
                    cached_downloads_count_ = LibraryManager::instance().scan_downloaded_wallpapers(Config::instance().wallpaper_dir).size();
                }
            } else {
                show_toast("No se pudo eliminar el archivo.", false, 3.5f);
            }
            has_pending_delete_ = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::PopStyleColor();
        ImGui::EndPopup();
    } else if (!open) {
        has_pending_delete_ = false;
    }
}

void UIManager::render_status_bar() {
    using namespace theme;
    ImVec2 pos = ImGui::GetCursorScreenPos();
    float bar_w = ImGui::GetContentRegionAvail().x;
    float bar_h = 36.0f;
    float pill_h = 26.0f;
    float pill_y = pos.y + (bar_h - pill_h) * 0.5f;
    ImDrawList* dl = ImGui::GetWindowDrawList();

    dl->AddRectFilled(pos, ImVec2(pos.x + bar_w, pos.y + bar_h), kSurface, bar_h * 0.5f);
    dl->AddRect(pos, ImVec2(pos.x + bar_w, pos.y + bar_h), kBorder, bar_h * 0.5f);

    FontScope fs(fonts().medium, kFontSmall);
    float line_h = ImGui::GetTextLineHeight();
    float cy = pos.y + bar_h * 0.5f;
    float text_y = std::round(cy - line_h * 0.5f);
    const auto& cfg_sb = Config::instance();

    auto draw_tactile_pill_bg = [&](ImVec2 a, ImVec2 b, bool hovered, bool active_pop, ImGuiID anim_id) {
        float t_hov = Animate(anim_id, hovered ? 1.0f : 0.0f, 18.0f);
        float t_act = Animate(anim_id + 1, active_pop ? 1.0f : 0.0f, 14.0f);
        ImU32 bg = Lerp(Lerp(kSurface2, kSurface3, t_hov), Lerp(kAccentSoft, kAccentSoftH, t_hov), t_act);
        ImU32 brd = Lerp(Lerp(kBorder, kBorderHi, t_hov), kAccentRing, t_act);
        dl->AddRectFilled(a, b, bg, pill_h * 0.5f);
        dl->AddRect(a, b, brd, pill_h * 0.5f);
    };

    float x = pos.x + 8.0f;

    // 1. Píldora 'Escritorio ▴' (entorno/monitor + punto verde de rotación solo si está activa)
    {
        DesktopEnvironment de = wallpaper_setter_.get_desktop_environment();
        std::string de_lbl = (de == DesktopEnvironment::UNKNOWN || bar_w < 840.0f)
            ? std::string("Escritorio")
            : to_string(de);
        if (!cfg_sb.target_monitor.empty() && bar_w >= 820.0f) {
            de_lbl += " · " + cfg_sb.target_monitor;
        }
        const int rot_mins = cfg_sb.slideshow_interval_minutes;
        std::string rot_badge;
        if (rot_mins > 0) {
            rot_badge = (rot_mins >= 60) ? (std::to_string(rot_mins / 60) + "h") : (std::to_string(rot_mins) + "m");
        }

        ImVec2 de_sz = ImGui::CalcTextSize(de_lbl.c_str());
        ImVec2 rot_sz = !rot_badge.empty() ? ImGui::CalcTextSize(rot_badge.c_str()) : ImVec2(0.0f, 0.0f);
        float rot_extra = !rot_badge.empty() ? (8.0f + 6.0f + 4.0f + rot_sz.x) : 0.0f;
        float de_btn_w = 10.0f + 14.0f + 6.0f + de_sz.x + rot_extra + 6.0f + 9.0f + 10.0f;

        ImVec2 bmin(x, pill_y);
        ImVec2 bmax(x + de_btn_w, pill_y + pill_h);
        desktop_popup_anchor_ = bmin;

        ImGui::SetCursorScreenPos(bmin);
        bool open_de_pop = ImGui::InvisibleButton("##DeAutoBtn", ImVec2(de_btn_w, pill_h));
        bool de_hov = ImGui::IsItemHovered();
        bool de_open = ImGui::IsPopupOpen("##DesktopAutoPopup");
        draw_tactile_pill_bg(bmin, bmax, de_hov, de_open, ImGui::GetItemID() + 100);

        float cx_cur = bmin.x + 10.0f;
        icons::DrawDesktop(dl, ImVec2(cx_cur + 7.0f, cy), 13.5f, cfg_sb.sync_desktop_accent ? kSuccess : kAccentHover);
        cx_cur += 14.0f + 6.0f;
        dl->AddText(ImVec2(cx_cur, text_y), (de_hov || de_open) ? kText : kTextMuted, de_lbl.c_str());
        cx_cur += de_sz.x;

        if (!rot_badge.empty()) {
            cx_cur += 8.0f;
            dl->AddCircleFilled(ImVec2(cx_cur + 3.0f, cy), 3.0f, kSuccess, 12);
            cx_cur += 6.0f + 4.0f;
            dl->AddText(ImVec2(cx_cur, text_y), kSuccess, rot_badge.c_str());
            cx_cur += rot_sz.x;
        }
        icons::DrawChevronUp(dl, ImVec2(cx_cur + 10.5f, cy), 9.0f, kTextSubtle);

        if (de_hov) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            ImGui::SetTooltip("Escritorio (Pantallas, carpeta de descarga y rotación automática)");
        }
        if (open_de_pop) {
            refresh_monitors();
            bg_timer_enabled_ = LibraryManager::is_background_rotation_enabled();
            std::string disp_dir = Config::format_display_path(cfg_sb.wallpaper_dir);
            size_t n = std::min(disp_dir.size(), sizeof(wallpaper_dir_buf_) - 1);
            std::memcpy(wallpaper_dir_buf_, disp_dir.data(), n);
            wallpaper_dir_buf_[n] = '\0';
            wallpaper_dir_error_.clear();
            ImGui::OpenPopup("##DesktopAutoPopup");
        }
        render_desktop_automation_popup();
        x += de_btn_w + 6.0f;
    }

    // 2. Píldora 'Temas ▴' (etiqueta fija "Temas" + icono paleta + puntito sutil de acento, ancho invariable)
    {
        const char* thm_lbl = "Temas";
        ImVec2 thm_sz = ImGui::CalcTextSize(thm_lbl);
        float atm_btn_w = 10.0f + 13.5f + 6.0f + thm_sz.x + 7.0f + 7.0f + 6.0f + 9.0f + 10.0f;

        ImVec2 bmin(x, pill_y);
        ImVec2 bmax(x + atm_btn_w, pill_y + pill_h);
        theme_popup_anchor_ = bmin;

        ImGui::SetCursorScreenPos(bmin);
        bool open_atm = ImGui::InvisibleButton("##ComfortBtn", ImVec2(atm_btn_w, pill_h));
        bool atm_hov = ImGui::IsItemHovered();
        bool atm_open = ImGui::IsPopupOpen("##VisualComfortPopup");
        draw_tactile_pill_bg(bmin, bmax, atm_hov, atm_open, ImGui::GetItemID() + 100);

        float cx_cur = bmin.x + 10.0f;
        icons::DrawPalette(dl, ImVec2(cx_cur + 6.75f, cy), 13.5f, kAccent);
        cx_cur += 13.5f + 6.0f;
        dl->AddText(ImVec2(cx_cur, text_y), (atm_hov || atm_open) ? kText : kTextMuted, thm_lbl);
        cx_cur += thm_sz.x + 7.0f;
        dl->AddCircleFilled(ImVec2(cx_cur + 3.5f, cy), 3.3f, kAccent, 14);
        dl->AddCircle(ImVec2(cx_cur + 3.5f, cy), 3.3f, kBorderHi, 14, 0.8f);
        cx_cur += 7.0f;
        icons::DrawChevronUp(dl, ImVec2(cx_cur + 10.5f, cy), 9.0f, kTextSubtle);

        if (atm_hov) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            ImGui::SetTooltip("Temas, colores personalizados y comodidad visual");
        }
        if (open_atm) {
            ImGui::OpenPopup("##VisualComfortPopup");
        }
        render_visual_comfort_popup();
        x += atm_btn_w + 6.0f;
    }

    // 3. Píldora 'Carpeta' (siempre visible, ruta completa en tooltip)
    {
        const char* dir_lbl = "Carpeta";
        ImVec2 dir_sz = ImGui::CalcTextSize(dir_lbl);
        float dir_btn_w = 10.0f + 13.5f + 6.0f + dir_sz.x + 11.0f;
        ImVec2 bmin(x, pill_y);
        ImVec2 bmax(x + dir_btn_w, pill_y + pill_h);

        ImGui::SetCursorScreenPos(bmin);
        bool open_dir = ImGui::InvisibleButton("##OpenDir", ImVec2(dir_btn_w, pill_h));
        bool dir_hov = ImGui::IsItemHovered();
        draw_tactile_pill_bg(bmin, bmax, dir_hov, false, ImGui::GetItemID() + 100);

        icons::DrawFolder(dl, ImVec2(bmin.x + 10.0f + 6.75f, cy), 13.5f, kWarning);
        dl->AddText(ImVec2(bmin.x + 10.0f + 13.5f + 6.0f, text_y), dir_hov ? kText : kTextMuted, dir_lbl);

        if (dir_hov) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            ImGui::SetTooltip("Abrir carpeta de descargas\n%s", cfg_sb.wallpaper_dir.string().c_str());
        }
        if (open_dir) {
            std::error_code ec;
            fs::create_directories(cfg_sb.wallpaper_dir, ec);
            platform::open_external(cfg_sb.wallpaper_dir.string());
        }
        x += dir_btn_w + 6.0f;
    }

    // 4. Píldora rápida '↺' (solo visible si existe un fondo anterior en el historial)
    if (auto prev_opt = LibraryManager::instance().peek_previous_applied(); prev_opt.has_value()) {
        const float undo_w = 28.0f;
        ImVec2 bmin(x, pill_y);
        ImVec2 bmax(x + undo_w, pill_y + pill_h);

        ImGui::SetCursorScreenPos(bmin);
        bool undo_click = ImGui::InvisibleButton("##UndoBtnBar", ImVec2(undo_w, pill_h));
        bool undo_hov = ImGui::IsItemHovered();
        draw_tactile_pill_bg(bmin, bmax, undo_hov, false, ImGui::GetItemID() + 100);

        icons::DrawReset(dl, ImVec2(bmin.x + undo_w * 0.5f, cy), 13.0f, undo_hov ? kText : kTextMuted);
        if (undo_hov) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            std::string prev_name = !prev_opt->id.empty()
                ? ("#" + prev_opt->id)
                : fs::path(prev_opt->path).filename().string();
            ImGui::SetTooltip("Restaurar fondo anterior (%s) · Ctrl+Z", prev_name.c_str());
        }
        if (undo_click) {
            undo_last_wallpaper_async();
        }
        x += undo_w + 6.0f;
    }

    // DERECHA: Botón circular '?' + Badge de actualización (si aplica) + Contador discreto
    float rx_end = pos.x + bar_w - 8.0f;

    // Botón circular '?'
    {
        const float help_sz = pill_h;
        ImVec2 hmin(rx_end - help_sz, pill_y);
        ImVec2 hmax(rx_end, pill_y + help_sz);
        shortcuts_popup_anchor_ = hmax;

        ImGui::SetCursorScreenPos(hmin);
        bool help_click = ImGui::InvisibleButton("##ShortcutsHelpBtn", ImVec2(help_sz, help_sz));
        bool help_hov = ImGui::IsItemHovered();
        bool help_open = ImGui::IsPopupOpen("##ShortcutsHelpPopup");
        draw_tactile_pill_bg(hmin, hmax, help_hov, help_open, ImGui::GetItemID() + 100);

        {
            FontScope fsq(fonts().semibold, kFontSmall);
            ImVec2 qsz = ImGui::CalcTextSize("?");
            dl->AddText(ImVec2(std::round(hmin.x + (help_sz - qsz.x) * 0.5f), std::round(cy - qsz.y * 0.5f)),
                        (help_hov || help_open) ? kText : kTextMuted, "?");
        }
        if (help_hov) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            ImGui::SetTooltip("Atajos de teclado (?)");
        }
        if (help_click || request_shortcuts_popup_) {
            request_shortcuts_popup_ = false;
            if (help_open) {
                ImGui::CloseCurrentPopup();
            } else {
                ImGui::OpenPopup("##ShortcutsHelpPopup");
            }
        }
        render_shortcuts_help_popup();
        rx_end -= help_sz + 8.0f;
    }

    // Badge de actualización (solo si existe nueva versión)
    if (update_available_.load(std::memory_order_acquire)) {
        std::string tag_copy;
        std::string url_copy;
        {
            std::lock_guard<std::mutex> lock(update_mutex_);
            tag_copy = latest_version_tag_;
            url_copy = release_url_;
        }
        std::string upd_lbl = "★ " + tag_copy;
        ImVec2 upd_sz = ImGui::CalcTextSize(upd_lbl.c_str());
        float btn_w = upd_sz.x + 20.0f;
        if (rx_end - btn_w > x + 8.0f) {
            ImVec2 b0(rx_end - btn_w, pill_y + 1.0f);
            ImVec2 b1(rx_end, pill_y + pill_h - 1.0f);
            ImGui::SetCursorScreenPos(b0);
            bool upd_clicked = ImGui::InvisibleButton("##UpdateBadgeBtn", ImVec2(btn_w, pill_h - 2.0f));
            bool upd_hover = ImGui::IsItemHovered();
            dl->AddRectFilled(b0, b1, upd_hover ? kAccentHover : kAccentSoft, (pill_h - 2.0f) * 0.5f);
            dl->AddRect(b0, b1, kAccentRing, (pill_h - 2.0f) * 0.5f);
            dl->AddText(ImVec2(b0.x + 10.0f, std::round(cy - upd_sz.y * 0.5f)), upd_hover ? kAccentText : kText, upd_lbl.c_str());
            if (upd_hover) {
                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                ImGui::SetTooltip("Nueva versión disponible (%s) en GitHub Releases", tag_copy.c_str());
            }
            if (upd_clicked && !url_copy.empty()) {
                platform::open_external(url_copy);
            }
            rx_end -= btn_w + 10.0f;
        }
    }

    // Contador discreto de fondos visibles
    {
        size_t count = 0;
        {
            std::lock_guard<std::mutex> lock(items_mutex_);
            count = items_.size();
        }
        if (count > 0 || !is_searching_.load(std::memory_order_relaxed)) {
            std::string count_str = std::to_string(count) + (count == 1 ? " fondo" : " fondos");
            ImVec2 count_sz = ImGui::CalcTextSize(count_str.c_str());
            if (rx_end - count_sz.x > x + 12.0f) {
                dl->AddText(ImVec2(rx_end - count_sz.x, text_y), kTextSubtle, count_str.c_str());
            }
        }
    }

    ImGui::SetCursorScreenPos(pos);
    ImGui::Dummy(ImVec2(bar_w, bar_h));
}

} // namespace wallpaper
