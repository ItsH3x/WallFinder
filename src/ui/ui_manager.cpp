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

struct RatioOption {
    const char* label;
    const char* api_val;
};
const RatioOption kRatioOptions[] = {
    { "Cualquiera",             "" },
    { "16:9 Panorámico",        "16x9" },
    { "21:9 Ultrawide",         "21x9" },
    { "32:9 Super Ultrawide",   "32x9" },
    { "16:10 Portátil",         "16x10" },
    { "4:3 Clásico",            "4x3" },
    { "9:16 Vertical (Móvil)",  "9x16" },
    { "1:1 Cuadrado",           "1x1" },
    { "Horizontal (Todos)",     "landscape" },
    { "Vertical (Todos)",       "portrait" }
};
constexpr int kNumRatioOptions = static_cast<int>(sizeof(kRatioOptions) / sizeof(kRatioOptions[0]));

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
        dl->AddCircleFilled(center, radius, hovered ? theme::kSurface3 : theme::kSurface2, 28);
        dl->AddCircle(center, radius, theme::kBorderHi, 28, 1.0f);
        float d = radius * 0.62f;
        dl->AddLine(ImVec2(center.x - d, center.y + d), ImVec2(center.x + d, center.y - d),
                    hovered ? theme::kText : theme::kTextMuted, 1.6f);
    } else {
        dl->AddCircleFilled(center, radius, color_u32, 28);
        dl->AddCircle(center, radius, theme::kBorderHi, 28, 1.0f);
    }

    float ring_r = diameter * 0.5f;
    ImU32 ring_col = theme::kText;
    ImU32 ring_trans = ring_col & ~IM_COL32_A_MASK;
    if (t_sel > 0.01f) {
        dl->AddCircle(center, ring_r, theme::Lerp(ring_trans, ring_col, t_sel), 28, 2.0f);
    } else if (hovered) {
        dl->AddCircle(center, ring_r, theme::Lerp(ring_trans, ring_col, 0.45f), 28, 1.5f);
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
    dl->AddRectFilled(a, b, bg, r);
    dl->AddRect(a, b, border, r, 0, active ? 1.4f : 1.0f);

    float cy = std::round((a.y + b.y) * 0.5f);
    // Insignia bicromática: círculo de fondo + punto de acento integrado
    ImVec2 dot_c(a.x + 16.0f, cy);
    dl->AddCircleFilled(dot_c, 7.5f, preview_bg, 22);
    dl->AddCircle(dot_c, 7.5f, theme::kBorderHi, 22, 1.1f);
    dl->AddCircleFilled(ImVec2(dot_c.x + 3.0f, dot_c.y + 2.0f), 4.0f, preview_accent, 18);
    dl->AddCircle(ImVec2(dot_c.x + 3.0f, dot_c.y + 2.0f), 4.0f, IM_COL32(0, 0, 0, 55), 18, 0.8f);

    ImVec2 tsz = ImGui::CalcTextSize(label);
    ImU32 txt = theme::Lerp(theme::kTextMuted, theme::kText, std::max(t_act, t_hov * 0.65f));
    dl->AddText(ImVec2(a.x + 30.0f, std::round(cy - tsz.y * 0.5f)), txt, label);

    if (hovered) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    }
    return clicked;
}

bool RenderSwatchGrid(const char* id_prefix, int* selected_idx, bool* expanded, bool show_expand_btn, float diameter, float gap) {
    bool changed = false;
    int visible_count = (*expanded) ? kNumColorPresets : kNumCompactColors;
    // Si el color activo pertenece al bloque extendido, mostrar todos para que siempre se vea su selección
    if (*selected_idx >= kNumCompactColors) {
        visible_count = kNumColorPresets;
    }

    float avail = ImGui::GetContentRegionAvail().x;
    float x0 = ImGui::GetCursorPosX();
    float x = 0.0f;

    ImGui::PushID(id_prefix);
    for (int i = 0; i < visible_count; ++i) {
        if (i > 0) {
            if (x + gap + diameter <= avail) {
                ImGui::SameLine(0.0f, gap);
                x += gap;
            } else {
                ImGui::SetCursorPosX(x0);
                x = 0.0f;
            }
        }
        ImGui::PushID(i);
        bool sel = (*selected_idx == i);
        if (RenderColorSwatch("##sw", kColorPresets[i].col_u32, sel, i == 0,
                              i == 0 ? "Sin filtro de color" : kColorPresets[i].name, diameter)) {
            *selected_idx = (sel && i != 0) ? 0 : i;
            changed = true;
        }
        ImGui::PopID();
        x += diameter;
    }

    if (show_expand_btn) {
        if (x + gap + diameter <= avail) {
            ImGui::SameLine(0.0f, gap);
        } else {
            ImGui::SetCursorPosX(x0);
        }
        if (ImGui::InvisibleButton("##exp_pal", ImVec2(diameter, diameter))) {
            *expanded = !(*expanded);
        }
        bool eh = ImGui::IsItemHovered();
        ImVec2 emin = ImGui::GetItemRectMin();
        ImVec2 ec(emin.x + diameter * 0.5f, emin.y + diameter * 0.5f);
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddCircleFilled(ec, diameter * 0.5f, eh ? theme::kSurface3 : theme::kSurface2, 24);
        dl->AddCircle(ec, diameter * 0.5f, eh ? theme::kAccentRing : theme::kBorderHi, 24, 1.2f);
        if (*expanded) {
            icons::DrawMinus(dl, ec, 12.0f, eh ? theme::kText : theme::kTextMuted);
        } else {
            icons::DrawPlus(dl, ec, 12.0f, eh ? theme::kAccentHover : theme::kTextMuted);
        }
        if (eh) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            ImGui::SetTooltip(*expanded
                ? "Compactar paleta a 12 colores principales"
                : "Desplegar los 29 colores oficiales de Wallhaven");
        }
    }

    ImGui::PopID();
    return changed;
}

// Chip removible para la barra de filtros activos
bool RenderRemovableChip(const char* id, const std::string& label, ImU32 dot_color = 0) {
    FontScope fs(fonts().medium, theme::kFontCaption + 0.5f);
    ImVec2 tsz = ImGui::CalcTextSize(label.c_str());
    float dot_space = (dot_color != 0) ? 14.0f : 0.0f;
    float h = 25.0f;
    float w = 11.0f + dot_space + tsz.x + 8.0f + 12.0f + 8.0f;

    ImGui::PushID(id);
    bool clicked = ImGui::InvisibleButton("##chip_rm", ImVec2(w, h));
    bool hov = ImGui::IsItemHovered();
    ImGui::PopID();

    ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(a, b, hov ? theme::kAccentSoftH : theme::kAccentSoft, h * 0.5f);
    dl->AddRect(a, b, hov ? theme::kAccentHover : theme::kAccentRing, h * 0.5f);

    float cy = std::round((a.y + b.y) * 0.5f);
    float x = a.x + 11.0f;
    if (dot_color != 0) {
        dl->AddCircleFilled(ImVec2(x + 4.0f, cy), 4.5f, dot_color, 14);
        dl->AddCircle(ImVec2(x + 4.0f, cy), 4.5f, IM_COL32(255, 255, 255, 90), 14, 1.0f);
        x += dot_space;
    }
    dl->AddText(ImVec2(x, std::round(cy - tsz.y * 0.5f)), theme::kText, label.c_str());
    icons::DrawClose(dl, ImVec2(b.x - 13.0f, cy), 10.5f, hov ? IM_COL32(255, 255, 255, 255) : theme::kTextMuted);
    if (hov) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        ImGui::SetTooltip("Clic para quitar este filtro");
    }
    return clicked;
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
    std::snprintf(accent_hook_buf_, sizeof(accent_hook_buf_), "%s", cfg.accent_hook_command.c_str());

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

int UIManager::get_active_filter_count() const noexcept {
    int count = 0;
    if (selected_resolution_idx_ != 0) ++count;
    if (selected_ratio_idx_ != 0) ++count;
    if (selected_sort_idx_ != 0 || selected_top_range_idx_ != 5) ++count;
    if (hide_ai_art_) ++count;
    if (only_png_) ++count;
    if (!cat_general_ || !cat_anime_ || !cat_people_ || cat_sketchy_) ++count;
    if (cat_nature_ || cat_gaming_ || cat_cyberpunk_ || cat_digital_art_ ||
        cat_space_ || cat_vehicles_ || cat_fantasy_ || cat_minimalism_ ||
        cat_animals_ || cat_architecture_) ++count;
    if (selected_temp_idx_ != 0) ++count;
    if (selected_lum_idx_ != 0) ++count;
    if (selected_color_1_idx_ != 0) ++count;
    if (combine_colors_ && selected_color_2_idx_ != 0) ++count;
    return count;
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
    cfg.accent_hook_command = accent_hook_buf_;
    cfg.custom_bg_hex = theme::format_hex_rgb(custom_bg_rgb_);
    cfg.custom_surface_hex = theme::format_hex_rgb(custom_surface_rgb_);
    cfg.custom_accent_hex = theme::format_hex_rgb(custom_accent_rgb_);
    (void)cfg.save();
}

void UIManager::sync_theme_pickers_from_config() {
    auto& cfg = Config::instance();
    auto atm = static_cast<theme::ThemeAtmosphere>(std::clamp(cfg.theme_atmosphere, 0, theme::kNumAtmospheres - 1));
    if (!cfg.custom_bg_enabled || !theme::parse_hex_rgb(cfg.custom_bg_hex, custom_bg_rgb_)) {
        theme::parse_hex_rgb(theme::atmosphere_default_bg_hex(atm), custom_bg_rgb_);
    }
    if (!cfg.custom_surface_enabled || !theme::parse_hex_rgb(cfg.custom_surface_hex, custom_surface_rgb_)) {
        theme::parse_hex_rgb(theme::atmosphere_default_surface_hex(atm), custom_surface_rgb_);
    }
    if (!cfg.custom_accent_enabled || !theme::parse_hex_rgb(cfg.custom_accent_hex, custom_accent_rgb_)) {
        theme::parse_hex_rgb(theme::atmosphere_default_accent_hex(atm), custom_accent_rgb_);
    }
}

void UIManager::apply_visual_theme_from_config(bool persist_now) {
    auto& cfg = Config::instance();
    int clamped = std::clamp(cfg.theme_atmosphere, 0, theme::kNumAtmospheres - 1);
    cfg.theme_atmosphere = clamped;
    auto atm = static_cast<theme::ThemeAtmosphere>(clamped);

    theme::apply_atmosphere(atm);

    if (cfg.custom_bg_enabled) {
        theme::apply_custom_background(custom_bg_rgb_[0], custom_bg_rgb_[1], custom_bg_rgb_[2]);
        if (cfg.custom_surface_enabled) {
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

    setup_style();

    if (persist_now) {
        save_user_preferences();
        theme_prefs_dirty_ = false;
    }
}

void UIManager::apply_theme_atmosphere(int atmosphere_idx) {
    int clamped = std::clamp(atmosphere_idx, 0, theme::kNumAtmospheres - 1);
    auto& cfg = Config::instance();
    cfg.theme_atmosphere = clamped;
    cfg.custom_bg_enabled = false;
    cfg.custom_surface_enabled = false;
    cfg.custom_accent_enabled = false;
    auto atm = static_cast<theme::ThemeAtmosphere>(clamped);
    theme::parse_hex_rgb(theme::atmosphere_default_bg_hex(atm), custom_bg_rgb_);
    theme::parse_hex_rgb(theme::atmosphere_default_surface_hex(atm), custom_surface_rgb_);
    theme::parse_hex_rgb(theme::atmosphere_default_accent_hex(atm), custom_accent_rgb_);
    apply_visual_theme_from_config(true);
    show_toast(std::string("Tema: ") + theme::atmosphere_name(atm), true, 2.2f);
}

void UIManager::apply_mood_preset(int preset_id) {
    active_tab_ = ActiveTab::Explore;
    reset_filters();
    search_text_[0] = '\0';

    switch (preset_id) {
        case 0: // Noche tranquila (OLED)
            selected_lum_idx_ = 1; // Oscuros / OLED
            hide_ai_art_ = true;
            selected_sort_idx_ = 0; // Más populares
            selected_top_range_idx_ = 3; // 3M
            show_toast("Ambiente: Noche OLED", true, 2.2f);
            break;
        case 1: // Naturaleza serena
            cat_nature_ = true;
            cat_anime_ = false;
            cat_people_ = false;
            selected_ratio_idx_ = 1; // 16:9
            hide_ai_art_ = true;
            show_toast("Ambiente: Naturaleza Serena", true, 2.2f);
            break;
        case 2: // Minimalista limpio
            cat_minimalism_ = true;
            hide_ai_art_ = true;
            selected_sort_idx_ = 4; // Más guardados
            show_toast("Ambiente: Minimalista", true, 2.2f);
            break;
        case 3: // 4K Nítido
            selected_resolution_idx_ = 4; // 4K UHD
            resolution_at_least_ = true;
            hide_ai_art_ = true;
            show_toast("Ambiente: 4K Nítido sin IA", true, 2.2f);
            break;
        case 4: // Sorpresa
        default:
            selected_sort_idx_ = 6; // Aleatorio (con seed)
            show_toast("Ambiente: Sorpresa Aleatoria", true, 2.2f);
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
    int mins = Config::instance().auto_rotate_minutes;
    if (mins > 0) {
        next_auto_rotate_time_ = std::chrono::steady_clock::now() + std::chrono::minutes(mins);
    }
}

void UIManager::check_auto_rotation() {
    int mins = Config::instance().auto_rotate_minutes;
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

    int src = Config::instance().auto_rotate_source;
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
    selected_color_1_idx_ = 0;
    selected_color_2_idx_ = 0;
    combine_colors_ = false;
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
    auto rgb = color::parse_hex(hex_no_hash);
    if (!rgb) return;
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

    active_tab_ = ActiveTab::Explore;
    active_color_tab_ = ColorFilterTab::ByColor;
    combine_colors_ = false;
    selected_color_2_idx_ = 0;
    selected_temp_idx_ = 0;
    selected_color_1_idx_ = best_idx;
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
        items_ = std::move(filtered);
        loaded_item_ids_.clear();
        for (const auto& it : items_) loaded_item_ids_.insert(it.id);
        items_snapshot_ = std::make_shared<const std::vector<WallpaperItem>>(items_);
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
    if (window_) {
        save_user_preferences();
    }
    if (api_pool_) {
        api_pool_->shutdown();
    }
    if (thread_pool_) {
        thread_pool_->shutdown();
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
    if (assets.empty()) return;
    fs::path logo_path = assets / "wallfinder_brand.png";
    if (!fs::exists(logo_path)) return;

    int channels = 0;
    unsigned char* pixels = stbi_load(logo_path.string().c_str(), &logo_width_, &logo_height_, &channels, 4);
    if (!pixels) return;

    if (glfwGetCurrentContext() != nullptr) {
        GLuint tex_id = 0;
        glGenTextures(1, &tex_id);
        glBindTexture(GL_TEXTURE_2D, tex_id);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, logo_width_, logo_height_, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
        glBindTexture(GL_TEXTURE_2D, 0);
        logo_texture_id_ = tex_id;
    }
    stbi_image_free(pixels);
}

void UIManager::check_for_updates_async() {
    if (!api_pool_) return;
    if (!Config::instance().check_updates_on_startup) return;

    std::string repo = Config::instance().github_repo;
    api_pool_->enqueue_priority(TaskPriority::Low, false, [this, repo]() {
        VersionInfo info = VersionChecker::check_latest(repo, "1.0.0", 5);
        if (info.check_completed && !info.check_failed) {
            update_checked_ = true;
            if (info.update_available) {
                update_available_ = true;
                latest_version_tag_ = info.latest_version;
                release_url_ = info.release_url;
                show_toast("Nueva versión disponible en GitHub: " + info.latest_version, true, 8.0f);
            }
        }
    });
}

void UIManager::setup_style() {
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

    // Etiquetas temáticas con sintaxis exacta de Wallhaven (+tag / +"tag compuesto")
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

    int r_idx = std::clamp(selected_ratio_idx_, 0, kNumRatioOptions - 1);
    query.ratio = kRatioOptions[r_idx].api_val;

    std::string cats;
    cats += (cat_general_ ? '1' : '0');
    cats += (cat_anime_ ? '1' : '0');
    cats += (cat_people_ ? '1' : '0');
    if (cats == "000") cats = "111";
    query.categories = cats;

    // Respetar estrictamente el criterio de ordenación elegido por el usuario (incluyendo toplist con palabras clave)
    int sort = std::clamp(selected_sort_idx_, 0, kNumSortOptions - 1);
    query.sorting = kSortOptions[sort].key;
    int tr_idx = std::clamp(selected_top_range_idx_, 0, kNumTopRanges - 1);
    query.top_range = kTopRanges[tr_idx].api_val;
    if (query.sorting == "random" && page > 1) {
        query.random_seed = active_random_seed_;
    }

    auto preset_hex = [](int idx) -> std::string {
        return (idx > 0 && idx < kNumColorPresets) ? kColorPresets[idx].hex : "";
    };
    std::string c1 = preset_hex(selected_color_1_idx_);
    std::string c2 = preset_hex(selected_color_2_idx_);

    if (combine_colors_ && !c1.empty() && !c2.empty()) {
        query.color = c1;
        query.color_secondary = c2;
        query.combine_colors = true;
    } else if (!c1.empty()) {
        query.color = c1;
    } else if (combine_colors_ && !c2.empty()) {
        query.color = c2;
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
    selected_ratio_idx_ = 0;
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
    selected_color_1_idx_ = 0;
    selected_color_2_idx_ = 0;
    combine_colors_ = false;
    active_color_tab_ = ColorFilterTab::ByColor;
    if ( std::string_view(search_text_).rfind("like:", 0) == 0 ) {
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
        search_debounce_deadline_ = std::chrono::steady_clock::now() + std::chrono::milliseconds(220);
        search_pending_ = true;
        show_toast("Aplicando filtros…", true, 0.8f);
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

    {
        std::lock_guard<std::mutex> lock(items_mutex_);
        items_.clear();
        loaded_item_ids_.clear();
        items_snapshot_ = std::make_shared<const std::vector<WallpaperItem>>();
    }
    show_toast("Buscando fondos…", true, 2.0f);

    SearchQuery query = build_query(1);
    auto& pool = api_pool_ ? api_pool_ : thread_pool_;
    pool->enqueue_priority(TaskPriority::High, true, [this, query, gen]() {
        if (gen != search_generation_.load()) {
            return;
        }

        auto is_cancelled = [this, gen]() -> bool {
            return gen != search_generation_.load();
        };

        SearchPage page = provider_->search_page(query, is_cancelled);
        if (gen != search_generation_.load()) {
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
        }

        next_page_ = page.next_page;
        has_more_ = page.has_more;
        is_searching_ = false;

        if (page.http_status == 429) {
            show_toast("Límite de peticiones de Wallhaven (429). Espera unos segundos…", false, 5.0f);
        } else if (total_count > 0) {
            show_toast(std::to_string(total_count) + " fondos cargados", true, 2.5f);
        } else if (!page.error_message.empty()) {
            show_toast("Error de conexión: " + page.error_message, false, 4.5f);
        } else {
            show_toast("Sin resultados: prueba ajustando algún filtro", false, 3.5f);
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

    auto& pool = api_pool_ ? api_pool_ : thread_pool_;
    pool->enqueue_priority(TaskPriority::Normal, false, [this, query, gen]() {
        if (gen != search_generation_.load()) {
            is_loading_more_ = false;
            return;
        }

        auto is_cancelled = [this, gen]() -> bool {
            return gen != search_generation_.load();
        };

        SearchPage page = provider_->search_page(query, is_cancelled);
        if (gen != search_generation_.load()) {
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
            show_toast("Límite de peticiones de Wallhaven (429). Espera unos segundos…", false, 5.0f);
        }
        glfwPostEmptyEvent();
    });
}

void UIManager::show_toast(const std::string& message, bool is_success, float duration_seconds) {
    {
        std::lock_guard<std::mutex> lock(toast_mutex_);
        toast_message_ = message;
        toast_is_success_ = is_success;
        toast_expiry_ = std::chrono::steady_clock::now() +
                        std::chrono::milliseconds(static_cast<int>(duration_seconds * 1000.0f));
    }
    if (window_) {
        glfwPostEmptyEvent();
    }
}

std::string UIManager::get_toast(bool& out_is_success) {
    std::lock_guard<std::mutex> lock(toast_mutex_);
    auto now = std::chrono::steady_clock::now();
    out_is_success = toast_is_success_;
    if (now > toast_expiry_) {
        out_is_success = true;
        return "Listo";
    }
    return toast_message_;
}

void UIManager::run() {
    if (!window_) {
        return;
    }

    int keep_awake_frames = 4;

    while (!glfwWindowShouldClose(window_)) {
        check_auto_rotation();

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

        if (has_async_work || had_ui_anim || keep_awake_frames > 0) {
            glfwPollEvents();
            if (has_async_work || had_ui_anim) {
                keep_awake_frames = 3;
            } else {
                --keep_awake_frames;
            }
        } else {
            double wait_sec = 0.25;
            {
                std::lock_guard<std::mutex> lock(toast_mutex_);
                auto now = std::chrono::steady_clock::now();
                if (toast_expiry_ > now) {
                    double rem = std::chrono::duration<double>(toast_expiry_ - now).count();
                    wait_sec = std::clamp(rem + 0.02, 0.02, 0.25);
                }
            }
            if (Config::instance().auto_rotate_minutes > 0) {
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
            if (active_tab_ != ActiveTab::Explore) { active_tab_ = ActiveTab::Explore; trigger_search(true, true); }
        }
        if (ImGui::IsKeyPressed(ImGuiKey_2) && !preview_modal_.is_open()) {
            if (active_tab_ != ActiveTab::Favorites) { active_tab_ = ActiveTab::Favorites; refresh_local_tab_items(); }
        }
        if (ImGui::IsKeyPressed(ImGuiKey_3) && !preview_modal_.is_open()) {
            if (active_tab_ != ActiveTab::Downloads) { active_tab_ = ActiveTab::Downloads; refresh_local_tab_items(); }
        }
    }
    if (!io.WantTextInput && !preview_modal_.is_open() && ImGui::IsKeyPressed(ImGuiKey_Slash)) {
        focus_search_ = true;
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
    ImGui::SetNextWindowPos(viewport->WorkPos);
    ImGui::SetNextWindowSize(viewport->WorkSize);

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
    const float status_bar_height = 34.0f;
    float content_height = std::max(80.0f, ImGui::GetContentRegionAvail().y - status_bar_height - 10.0f);

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(2.0f, 6.0f));
    ImGui::BeginChild("ScrollableGridRegion", ImVec2(0, content_height), ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar();
    {
        if (scroll_grid_to_top_) {
            ImGui::SetScrollY(0.0f);
            grid_view_.reset_focus();
            scroll_grid_to_top_ = false;
        }

        std::shared_ptr<const std::vector<WallpaperItem>> snapshot;
        {
            std::lock_guard<std::mutex> lock(items_mutex_);
            snapshot = items_snapshot_;
        }
        static const std::vector<WallpaperItem> kEmptyItems;
        const auto& items_ref = snapshot ? *snapshot : kEmptyItems;

        const char* empty_title = "No se encontraron fondos de pantalla";
        const char* empty_sub = "Prueba buscando con otros términos o ajustando los filtros activos.";
        if (active_tab_ == ActiveTab::Favorites && LibraryManager::instance().favorites_count() == 0) {
            empty_title = "Aún no tienes fondos favoritos";
            empty_sub = "Pulsa el icono ♥ sobre cualquier fondo en Explorar para guardarlo aquí incluso sin conexión.";
        } else if (active_tab_ == ActiveTab::Downloads && cached_downloads_count_ == 0) {
            empty_title = "Tu carpeta de fondos está vacía";
            empty_sub = "Los fondos que guardes o apliques aparecerán automáticamente en esta pestaña.";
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
        if (get_active_filter_count() > 0 || search_text_[0] != '\0') {
            gcb.on_reset_filters = [this]() {
                search_text_[0] = '\0';
                reset_filters();
                trigger_search(true, true);
            };
        }
        gcb.is_applying_id = [this](const std::string& id) {
            std::lock_guard<std::mutex> lock(applying_mutex_);
            return applying_ids_.find(id) != applying_ids_.end();
        };

        const bool grid_kb_enabled = !preview_modal_.is_open() && !show_filters_ && !has_pending_delete_;
        grid_view_.render(
            items_ref,
            *texture_cache_,
            card_zoom_width_,
            is_searching_.load(),
            is_loading_more_.load(),
            has_more_.load(),
            empty_title,
            empty_sub,
            gcb,
            Config::instance().relaxed_mode,
            grid_kb_enabled
        );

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

    // 6. Drawer lateral flotante de filtros (se desliza suavemente sin mover la cuadrícula)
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

    // --- 1. Marca WallFinder ---
    if (!theme::is_light_theme() && logo_texture_id_ != 0 && logo_width_ > 0 && logo_height_ > 0) {
        float aspect = static_cast<float>(logo_width_) / static_cast<float>(logo_height_);
        float target_h = 26.0f;
        float target_w = target_h * aspect;
        ImVec2 p = ImGui::GetCursorScreenPos();
        float logo_y = std::round(p.y + (bar_h - target_h) * 0.5f);
        ImTextureRef tex_ref(static_cast<ImTextureID>(logo_texture_id_));
        dl->AddImage(tex_ref, ImVec2(p.x, logo_y), ImVec2(p.x + target_w, logo_y + target_h));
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
        std::string loc_lbl = cached_downloads_count_ > 0 ? ("Local (" + std::to_string(cached_downloads_count_) + ")") : "Local";

        if (PillToggle("##TabExplore", icons::DrawSparkle, "Explorar", active_tab_ == ActiveTab::Explore, 0.0f, bar_h)) {
            if (active_tab_ != ActiveTab::Explore) {
                active_tab_ = ActiveTab::Explore;
                trigger_search(true, true);
            }
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Explorar catálogo online de Wallhaven (Ctrl+1)");

        ImGui::SameLine(0.0f, 6.0f);
        if (PillToggle("##TabFavs", active_tab_ == ActiveTab::Favorites ? icons::DrawHeartFilled : icons::DrawHeartOutline,
                       fav_lbl.c_str(), active_tab_ == ActiveTab::Favorites, 0.0f, bar_h,
                       fav_n > 0 ? IM_COL32(244, 63, 94, 255) : 0)) {
            active_tab_ = ActiveTab::Favorites;
            refresh_local_tab_items();
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Tus fondos favoritos guardados (disponibles sin conexión · Ctrl+2)");

        ImGui::SameLine(0.0f, 6.0f);
        if (PillToggle("##TabLocal", icons::DrawFolder, loc_lbl.c_str(), active_tab_ == ActiveTab::Downloads, 0.0f, bar_h)) {
            active_tab_ = ActiveTab::Downloads;
            refresh_local_tab_items();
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

    // Cuando no hay filtros activos: mostrar tira tranquila de Ambientes rápidos (1 clic) en Explorar, o acción de carpeta en Local
    if (active_cnt == 0 && !has_like) {
        if (active_tab_ == ActiveTab::Explore) {
            ImGui::Dummy(ImVec2(0.0f, 3.0f));
            float avail_x = ImGui::GetContentRegionAvail().x;
            float max_x = ImGui::GetCursorScreenPos().x + avail_x;
            {
                FontScope fs(fonts().semibold, kFontCaption);
                ImGui::AlignTextToFramePadding();
                ImGui::PushStyleColor(ImGuiCol_Text, v4(kTextSubtle));
                ImGui::TextUnformatted("AMBIENTE");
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
        place_next(150.0f);
        if (RenderRemovableChip("##ch_like", lbl)) {
            search_text_[0] = '\0';
            trigger_search(true, true);
        }
    }

    if (selected_resolution_idx_ != 0) {
        const char* rnames[] = { "", "Mi pantalla", "1080p", "1440p", "4K", "Ultrawide", custom_resolution_ };
        std::string lbl = std::string(resolution_at_least_ ? "≥ " : "= ") + rnames[std::clamp(selected_resolution_idx_, 0, 6)];
        place_next(110.0f);
        if (RenderRemovableChip("##ch_res", lbl)) {
            selected_resolution_idx_ = 0;
            trigger_search(true, false);
        }
    }

    if (selected_ratio_idx_ != 0) {
        std::string lbl = kRatioOptions[std::clamp(selected_ratio_idx_, 0, kNumRatioOptions - 1)].label;
        place_next(120.0f);
        if (RenderRemovableChip("##ch_rat", lbl)) {
            selected_ratio_idx_ = 0;
            trigger_search(true, false);
        }
    }

    if (hide_ai_art_) {
        place_next(90.0f);
        if (RenderRemovableChip("##ch_noai", "Sin IA")) {
            hide_ai_art_ = false;
            save_user_preferences();
            trigger_search(true, false);
        }
    }

    if (only_png_) {
        place_next(95.0f);
        if (RenderRemovableChip("##ch_png", "Solo PNG")) {
            only_png_ = false;
            trigger_search(true, false);
        }
    }

    if (selected_color_1_idx_ > 0) {
        std::string lbl = kColorPresets[selected_color_1_idx_].name;
        if (combine_colors_ && selected_color_2_idx_ > 0) {
            lbl += std::string(" + ") + kColorPresets[selected_color_2_idx_].name;
        }
        place_next(130.0f);
        if (RenderRemovableChip("##ch_col", lbl, kColorPresets[selected_color_1_idx_].col_u32)) {
            selected_color_1_idx_ = 0;
            selected_color_2_idx_ = 0;
            combine_colors_ = false;
            trigger_search(true, false);
        }
    }

    if (selected_temp_idx_ > 0) {
        const char* tnames[] = { "", "Tono Cálido", "Tono Frío", "Monocromo" };
        place_next(115.0f);
        if (RenderRemovableChip("##ch_tmp", tnames[std::clamp(selected_temp_idx_, 0, 3)])) {
            selected_temp_idx_ = 0;
            trigger_search(true, false);
        }
    }

    if (selected_lum_idx_ > 0) {
        const char* lnames[] = { "", "Oscuros / OLED", "Claros" };
        place_next(125.0f);
        if (RenderRemovableChip("##ch_lum", lnames[std::clamp(selected_lum_idx_, 0, 2)])) {
            selected_lum_idx_ = 0;
            trigger_search(true, false);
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
            place_next(110.0f);
            if (RenderRemovableChip(tp.id, tp.name)) {
                *(tp.flag) = false;
                trigger_search(true, false);
            }
        }
    }

    if (!cat_general_ || !cat_anime_ || !cat_people_ || cat_sketchy_) {
        std::string clbl = "Contenido personalizado";
        if (cat_sketchy_) clbl = "+Sketchy activo";
        place_next(150.0f);
        if (RenderRemovableChip("##ch_cats", clbl)) {
            cat_general_ = cat_anime_ = cat_people_ = true;
            cat_sketchy_ = false;
            trigger_search(true, false);
        }
    }

    if (selected_sort_idx_ != 0 || selected_top_range_idx_ != 5) {
        std::string slbl = kSortOptions[std::clamp(selected_sort_idx_, 0, kNumSortOptions - 1)].label;
        if (selected_sort_idx_ == 0) {
            slbl += std::string(" · ") + kTopRanges[std::clamp(selected_top_range_idx_, 0, kNumTopRanges - 1)].short_lbl;
        }
        place_next(135.0f);
        if (RenderRemovableChip("##ch_srt", slbl)) {
            selected_sort_idx_ = 0;
            selected_top_range_idx_ = 5;
            trigger_search(true, false);
        }
    }

    place_next(110.0f);
    if (theme::Button("##ClearAllChips", icons::DrawReset, "Limpiar", ImVec2(94.0f, 25.0f), theme::ButtonKind::Ghost)) {
        reset_filters();
        trigger_search(true, true);
    }

    ImGui::Dummy(ImVec2(0.0f, 4.0f));
}

void UIManager::render_filters_panel() {
    using namespace theme;
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(6.0f, 6.0f));

    auto styled_combo_begin = []() {
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(14.0f, 8.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 16.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 12.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(6.0f, 6.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(4.0f, 2.0f));
        ImGui::PushStyleColor(ImGuiCol_Button, v4(kSurface2));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, v4(kSurface3));
    };
    auto styled_combo_end = []() {
        ImGui::PopStyleColor(2);
        ImGui::PopStyleVar(5);
    };
    auto combo = [&](const char* id, int* idx, const char* const* items, int count, const char* const* hints) {
        bool changed = false;
        ImGui::SetNextItemWidth(-FLT_MIN);
        FontScope fs(fonts().medium, kFontSmall + 0.5f);
        if (ImGui::BeginCombo(id, items[*idx], ImGuiComboFlags_HeightLarge)) {
            ImGui::PopStyleVar(1);
            for (int i = 0; i < count; ++i) {
                bool sel = (*idx == i);
                ImGui::PushID(i);
                ImVec2 p = ImGui::GetCursorScreenPos();
                if (ImGui::Selectable("##opt", sel, 0, ImVec2(0.0f, 29.0f))) {
                    *idx = i;
                    changed = true;
                }
                if (hints && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", hints[i]);
                ImDrawList* dl = ImGui::GetWindowDrawList();
                ImVec2 tsz = ImGui::CalcTextSize(items[i]);
                dl->AddText(ImVec2(p.x + 10.0f, std::round(p.y + (29.0f - tsz.y) * 0.5f)), sel ? kText : kTextMuted, items[i]);
                if (sel) {
                    float rx = p.x + ImGui::GetContentRegionAvail().x - 14.0f;
                    icons::DrawCheck(dl, ImVec2(rx, p.y + 14.5f), 13.0f, kAccentHover);
                    ImGui::SetItemDefaultFocus();
                }
                ImGui::PopID();
            }
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(4.0f, 2.0f));
            ImGui::EndCombo();
        }
        return changed;
    };

    auto render_section_resolution_order = [&]() {
        // Cabecera RESOLUCIÓN + conmutador [ ≥ Mínima | = Exacta ]
        SectionLabel("RESOLUCIÓN");
        ImGui::SameLine(std::max(110.0f, ImGui::GetContentRegionMax().x - 134.0f));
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

        std::string my_scr_lbl = "Mi pantalla · " + std::to_string(monitor_native_w_) + "x" + std::to_string(monitor_native_h_);
        const char* res_items[7] = {
            "Cualquiera",
            my_scr_lbl.c_str(),
            "Full HD · 1920x1080",
            "2K QHD · 2560x1440",
            "4K UHD · 3840x2160",
            "Ultrawide · 21:9",
            "Personalizada…"
        };
        styled_combo_begin();
        if (combo("##ResCombo", &selected_resolution_idx_, res_items, 7, nullptr)) {
            trigger_search(true, false);
        }
        styled_combo_end();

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

        ImGui::Dummy(ImVec2(0.0f, 3.0f));
        SectionLabel("RELACIÓN DE ASPECTO");
        const char* ratio_labels[kNumRatioOptions];
        for (int i = 0; i < kNumRatioOptions; ++i) ratio_labels[i] = kRatioOptions[i].label;
        styled_combo_begin();
        if (combo("##RatioCombo", &selected_ratio_idx_, ratio_labels, kNumRatioOptions, nullptr)) {
            trigger_search(true, false);
        }
        styled_combo_end();

        ImGui::Dummy(ImVec2(0.0f, 3.0f));
        SectionLabel("ORDENAR POR");
        const char* sort_labels[kNumSortOptions];
        const char* sort_hints[kNumSortOptions];
        for (int i = 0; i < kNumSortOptions; ++i) {
            sort_labels[i] = kSortOptions[i].label;
            sort_hints[i] = kSortOptions[i].hint;
        }
        styled_combo_begin();
        if (combo("##SortCombo", &selected_sort_idx_, sort_labels, kNumSortOptions, sort_hints)) {
            trigger_search(true, false);
        }
        styled_combo_end();

        // Ventana de tiempo nativa para TopList (1d..1y)
        if (selected_sort_idx_ == 0 && active_tab_ == ActiveTab::Explore) {
            float avail_tr = ImGui::GetContentRegionAvail().x;
            float tr_gap = 4.0f;
            float tr_w = std::floor((avail_tr - tr_gap * (kNumTopRanges - 1)) / kNumTopRanges);
            for (int i = 0; i < kNumTopRanges; ++i) {
                if (i > 0) ImGui::SameLine(0.0f, tr_gap);
                if (PillToggle(kTopRanges[i].api_val, nullptr, kTopRanges[i].short_lbl, selected_top_range_idx_ == i, tr_w, 22.0f)) {
                    selected_top_range_idx_ = i;
                    trigger_search(true, false);
                }
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", kTopRanges[i].tip);
            }
        }

        ImGui::Dummy(ImVec2(0.0f, 3.0f));
        SectionLabel("FILTROS DE CALIDAD");
        float qw = std::floor((ImGui::GetContentRegionAvail().x - 6.0f) * 0.5f);
        if (PillToggle("##opt_noai", icons::DrawNoAI, "Sin Arte IA", hide_ai_art_, qw, 25.0f)) {
            hide_ai_art_ = !hide_ai_art_;
            save_user_preferences();
            trigger_search(true, false);
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Ocultar imágenes generadas por IA en Wallhaven (ai_art_filter=1)");
        ImGui::SameLine(0.0f, 6.0f);
        if (PillToggle("##opt_png", icons::DrawSparkle, "Solo PNG", only_png_, qw, 25.0f)) {
            only_png_ = !only_png_;
            trigger_search(true, false);
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Exigir formato PNG sin pérdidas de compresión (type:png)");
    };

    auto render_section_categories = [&]() {
        SectionLabel("TIPO DE CONTENIDO");
        struct BaseCat {
            const char* id; const char* label; IconFn icon; bool* v; const char* tip; ImU32 tint;
        };
        BaseCat base_cats[4] = {
            { "##cat_gen", "General",  icons::DrawSparkle, &cat_general_, "Arte digital, paisajes, objetos y catálogo general", 0 },
            { "##cat_ani", "Anime",    icons::DrawAnime,   &cat_anime_,   "Anime, manga e ilustración japonesa", 0 },
            { "##cat_peo", "Personas", icons::DrawUser,    &cat_people_,  "Retratos, modelos y fotografía", 0 },
            { "##cat_ske", "Sketchy",  icons::DrawAlert,   &cat_sketchy_, "Contenido sugerente / Sketchy de Wallhaven", IM_COL32(239, 68, 68, 255) }
        };

        const float g = 6.0f;
        float avail = ImGui::GetContentRegionAvail().x;
        int cols_base = std::clamp(static_cast<int>((avail + g) / (98.0f + g)), 2, 4);
        float w_base = std::floor((avail - (cols_base - 1) * g) / cols_base);
        for (int i = 0; i < 4; ++i) {
            if (i % cols_base != 0) ImGui::SameLine(0.0f, g);
            if (PillToggle(base_cats[i].id, base_cats[i].icon, base_cats[i].label, *base_cats[i].v, w_base, 25.0f, *base_cats[i].v ? base_cats[i].tint : 0)) {
                *base_cats[i].v = !*base_cats[i].v;
                trigger_search(true, false);
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", base_cats[i].tip);
        }

        ImGui::Dummy(ImVec2(0.0f, 5.0f));
        SectionLabel("TEMÁTICA (ETIQUETAS EXACTAS)");
        struct ThematicCat {
            const char* id; const char* label; IconFn icon; bool* v; const char* tip;
        };
        ThematicCat thematic_cats[10] = {
            { "##cat_m",  "Paisajes",     icons::DrawMountain,     &cat_nature_,       "Etiqueta +landscape en Wallhaven" },
            { "##cat_g",  "Videojuegos",  icons::DrawGamepad,      &cat_gaming_,       "Etiqueta +\"video games\" en Wallhaven" },
            { "##cat_c",  "Cyberpunk",    icons::DrawBolt,         &cat_cyberpunk_,    "Etiqueta +cyberpunk en Wallhaven" },
            { "##cat_d",  "Arte Digital", icons::DrawPalette,      &cat_digital_art_,  "Etiqueta +\"digital art\" en Wallhaven" },
            { "##cat_s",  "Espacio",      icons::DrawSpace,        &cat_space_,        "Etiqueta +space en Wallhaven" },
            { "##cat_v",  "Vehículos",    icons::DrawVehicles,     &cat_vehicles_,     "Etiqueta +car en Wallhaven" },
            { "##cat_f",  "Fantasía",     icons::DrawFantasy,      &cat_fantasy_,      "Etiqueta +fantasy en Wallhaven" },
            { "##cat_mn", "Minimalista",  icons::DrawMinimalism,   &cat_minimalism_,   "Etiqueta +minimalism en Wallhaven" },
            { "##cat_an", "Animales",     icons::DrawAnimals,      &cat_animals_,      "Etiqueta +animals en Wallhaven" },
            { "##cat_ar", "Arquitectura", icons::DrawArchitecture, &cat_architecture_, "Etiqueta +architecture en Wallhaven" }
        };

        int cols = std::clamp(static_cast<int>((avail + g) / (104.0f + g)), 2, 4);
        float w = std::floor((avail - (cols - 1) * g) / cols);
        for (int i = 0; i < 10; ++i) {
            if (i % cols != 0) ImGui::SameLine(0.0f, g);
            if (PillToggle(thematic_cats[i].id, thematic_cats[i].icon, thematic_cats[i].label, *thematic_cats[i].v, w, 25.0f)) {
                bool was_active = *thematic_cats[i].v;
                clear_thematic_categories();
                if (!was_active) *thematic_cats[i].v = true;
                trigger_search(true, false);
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", thematic_cats[i].tip);
        }
    };

    auto render_sub_tone_and_light = [&]() {
        struct Tone { const char* id; const char* label; IconFn icon; ImU32 tint; const char* desc; };
        const Tone tones[4] = {
            { "##t_all",  "Todos",     icons::DrawSparkle,   0,                            "Sin filtro de temperatura cromática" },
            { "##t_warm", "Cálidos",   icons::DrawFlame,     IM_COL32(251, 146, 60, 255),  "Rojos, naranjas, dorados y rosas" },
            { "##t_cool", "Fríos",     icons::DrawSnowflake, IM_COL32(56, 189, 248, 255),  "Azules, cianes, turquesas y violetas" },
            { "##t_mono", "Monocromo", icons::DrawContrast,  IM_COL32(210, 215, 225, 255), "Blanco y negro / escala de grises pura sin tintes" }
        };
        const float g = 5.0f;
        float avail = ImGui::GetContentRegionAvail().x;
        int cols = (avail >= 360.0f) ? 4 : 2;
        float w = std::floor((avail - (cols - 1) * g) / cols);
        for (int i = 0; i < 4; ++i) {
            if (i % cols != 0) ImGui::SameLine(0.0f, g);
            bool active = (selected_temp_idx_ == i);
            if (PillToggle(tones[i].id, tones[i].icon, tones[i].label, active, w, 25.0f, (active || i == 0) ? 0 : tones[i].tint)) {
                selected_temp_idx_ = (active && i != 0) ? 0 : i;
                if (selected_temp_idx_ != 0) {
                    selected_color_1_idx_ = 0;
                    selected_color_2_idx_ = 0;
                    combine_colors_ = false;
                }
                trigger_search(true, false);
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tones[i].desc);
        }

        ImGui::Dummy(ImVec2(0.0f, 4.0f));
        SectionLabel("LUMINOSIDAD PERCEPTUAL (MODO NOCHE / OLED)");
        struct LumOpt { const char* id; const char* label; IconFn icon; ImU32 tint; const char* tip; };
        const LumOpt lums[3] = {
            { "##l_any",  "Cualquier luz",  icons::DrawSparkle, 0,                            "Mostrar fondos claros y oscuros" },
            { "##l_dark", "Oscuros / OLED", icons::DrawMoon,    IM_COL32(165, 180, 252, 255), "Baja luminancia perceptual (L* <= 35): ideal de noche y paneles OLED" },
            { "##l_bri",  "Claros",         icons::DrawSun,     IM_COL32(250, 204, 21, 255),  "Fondos luminosos y diurnos" }
        };
        float lw = std::floor((avail - 2.0f * g) / 3.0f);
        for (int i = 0; i < 3; ++i) {
            if (i > 0) ImGui::SameLine(0.0f, g);
            bool active = (selected_lum_idx_ == i);
            if (PillToggle(lums[i].id, lums[i].icon, lums[i].label, active, lw, 25.0f, (active || i == 0) ? 0 : lums[i].tint)) {
                selected_lum_idx_ = (active && i != 0) ? 0 : i;
                trigger_search(true, false);
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", lums[i].tip);
        }
    };

    auto render_sub_color = [&]() {
        if (!combine_colors_) {
            if (RenderSwatchGrid("c1", &selected_color_1_idx_, &expand_all_colors_, true, 22.0f, 5.0f)) {
                if (selected_color_1_idx_ != 0) selected_temp_idx_ = 0;
                trigger_search(true, false);
            }

            ImGui::Dummy(ImVec2(0.0f, 3.0f));
            FontScope fs(fonts().regular, kFontSmall);
            ImGui::PushStyleColor(ImGuiCol_Text, v4(kTextSubtle));
            ImGui::PushTextWrapPos(0.0f);
            if (selected_color_1_idx_ > 0) {
                ImGui::Text("Color activo: %s (#%s) · Reordenado por fidelidad CIEDE2000.",
                            kColorPresets[selected_color_1_idx_].name, kColorPresets[selected_color_1_idx_].hex);
            } else {
                ImGui::TextUnformatted("Elige uno de los colores oficiales (pulsa '+' para ver los 29) o activa Bicolor.");
            }
            ImGui::PopTextWrapPos();
            ImGui::PopStyleColor();
        } else {
            if (ImGui::BeginTable("BicolorSideBySide", 2, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_NoSavedSettings)) {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                {
                    FontScope fs(fonts().semibold, kFontCaption);
                    ImGui::TextUnformatted("1. Dominante");
                    if (RenderSwatchGrid("c1", &selected_color_1_idx_, &expand_all_colors_, true, 20.0f, 4.0f)) {
                        if (selected_color_1_idx_ != 0) selected_temp_idx_ = 0;
                        trigger_search(true, false);
                    }
                }
                ImGui::TableSetColumnIndex(1);
                {
                    FontScope fs(fonts().semibold, kFontCaption);
                    ImGui::TextUnformatted("2. Acento");
                    if (RenderSwatchGrid("c2", &selected_color_2_idx_, &expand_all_colors_, false, 20.0f, 4.0f)) {
                        if (selected_color_2_idx_ != 0) selected_temp_idx_ = 0;
                        trigger_search(true, false);
                    }
                }
                ImGui::EndTable();
            }
        }
    };

    auto render_section_color_tone = [&]() {
        SectionLabel("COLOR, TONO Y LUZ");

        bool is_color = (active_color_tab_ == ColorFilterTab::ByColor);
        bool is_tone = (active_color_tab_ == ColorFilterTab::ByTone);

        if (PillToggle("##tab_by_color", icons::DrawPalette, "Por color", is_color, 98.0f, 24.0f)) {
            active_color_tab_ = ColorFilterTab::ByColor;
        }
        ImGui::SameLine(0.0f, 6.0f);
        if (PillToggle("##tab_by_tone", icons::DrawMoon, "Tono y luz", is_tone, 104.0f, 24.0f)) {
            active_color_tab_ = ColorFilterTab::ByTone;
        }

        if (active_color_tab_ == ColorFilterTab::ByColor) {
            ImGui::SameLine(0.0f, 12.0f);
            ImGui::PushID("BicolorToggleBox");
            if (ToggleSwitch("##bicolor", &combine_colors_,
                             "Combina un color dominante con un color secundario de acento")) {
                if (!combine_colors_) selected_color_2_idx_ = 0;
                else if (selected_color_1_idx_ != 0) selected_temp_idx_ = 0;
                trigger_search(true, false);
            }
            ImGui::SameLine(0.0f, 6.0f);
            FontScope fs(fonts().medium, kFontSmall);
            ImGui::PushStyleColor(ImGuiCol_Text, v4(combine_colors_ ? kText : kTextMuted));
            ImGui::TextUnformatted("Bicolor");
            ImGui::PopStyleColor();
            if (ImGui::IsItemClicked()) {
                combine_colors_ = !combine_colors_;
                if (!combine_colors_) selected_color_2_idx_ = 0;
                trigger_search(true, false);
            }
            ImGui::PopID();
        }

        ImGui::Dummy(ImVec2(0.0f, 3.0f));
        if (active_color_tab_ == ColorFilterTab::ByColor) {
            render_sub_color();
        } else {
            render_sub_tone_and_light();
        }
    };

    // Disposición ergonómica en 1 columna aireada dentro del drawer flotante
    render_section_resolution_order();
    ImGui::Dummy(ImVec2(0.0f, 8.0f));
    ImGui::Separator();
    ImGui::Dummy(ImVec2(0.0f, 8.0f));
    render_section_categories();
    ImGui::Dummy(ImVec2(0.0f, 8.0f));
    ImGui::Separator();
    ImGui::Dummy(ImVec2(0.0f, 8.0f));
    render_section_color_tone();

    ImGui::PopStyleVar(); // ItemSpacing
}

void UIManager::render_filters_drawer() {
    using namespace theme;
    float t = Animate(ImGui::GetID("##FilterDrawerSlide"), show_filters_ ? 1.0f : 0.0f, 13.0f);
    if (t <= 0.01f) {
        return;
    }

    ImGuiViewport* vp = ImGui::GetMainViewport();
    const float margin = 12.0f;
    const float drawer_w = std::clamp(vp->WorkSize.x * 0.34f, 350.0f, 430.0f);
    const float drawer_h = std::max(260.0f, vp->WorkSize.y - margin * 2.0f);
    const float target_x = vp->WorkPos.x + vp->WorkSize.x - drawer_w - margin;
    const float start_x = vp->WorkPos.x + vp->WorkSize.x + 12.0f;
    const float cur_x = start_x + (target_x - start_x) * t;
    const float cur_y = vp->WorkPos.y + margin;

    // Velo suave translúcido detrás del drawer; hacer clic fuera lo cierra con calma
    ImDrawList* bg_dl = ImGui::GetForegroundDrawList();
    // (Dibujamos el velo como ventana sin foco debajo del drawer para capturar clics fuera sin bloquear el drawer)
    if (show_filters_) {
        ImGui::SetNextWindowPos(vp->WorkPos);
        ImGui::SetNextWindowSize(vp->WorkSize);
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.015f, 0.02f, 0.035f, 0.42f * t));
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
    (void)bg_dl;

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
        // Cerrar al hacer clic fuera del drawer (si no hay un combo abierto)
        if (show_filters_ && ImGui::IsMouseClicked(ImGuiMouseButton_Left) &&
            !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId)) {
            ImVec2 mp = ImGui::GetIO().MousePos;
            ImVec2 w0 = ImGui::GetWindowPos();
            ImVec2 w1(w0.x + ImGui::GetWindowSize().x, w0.y + ImGui::GetWindowSize().y);
            // Permitir también clic en el propio botón Filtros de la barra superior (que alterna show_filters_)
            bool in_top_bar = (mp.y < vp->WorkPos.y + 56.0f);
            if (!in_top_bar && (mp.x < w0.x || mp.x > w1.x || mp.y < w0.y || mp.y > w1.y)) {
                show_filters_ = false;
            }
        }

        const int active_filters = get_active_filter_count();

        // --- Cabecera fija del drawer ---
        {
            float hh = 28.0f;
            ImVec2 p = ImGui::GetCursorScreenPos();
            ImDrawList* dl = ImGui::GetWindowDrawList();
            {
                FontScope fs(fonts().semibold, 15.5f);
                ImVec2 tsz = ImGui::CalcTextSize("Filtros y precisión");
                dl->AddText(ImVec2(p.x, std::round(p.y + (hh - tsz.y) * 0.5f)), kText, "Filtros y precisión");
            }

            float close_w = 28.0f;
            float reset_w = 104.0f;
            float right_edge = ImGui::GetContentRegionMax().x;

            ImGui::SetCursorPosX(right_edge - close_w - 6.0f - reset_w);
            if (theme::Button("##DrawerReset", icons::DrawReset, "Limpiar", ImVec2(reset_w, hh),
                              ButtonKind::Ghost, active_filters > 0)) {
                reset_filters();
                trigger_search(true, true);
            }
            ImGui::SameLine(0.0f, 6.0f);
            if (theme::Button("##DrawerClose", icons::DrawClose, "", ImVec2(close_w, hh), ButtonKind::Secondary)) {
                show_filters_ = false;
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Cerrar panel de filtros (Esc)");
        }

        {
            FontScope fs(fonts().regular, kFontSmall);
            std::string sub = active_filters == 0
                ? "Ajusta la búsqueda sin perder de vista la galería"
                : (std::to_string(active_filters) + (active_filters == 1 ? " filtro activo" : " filtros activos"));
            ImGui::TextColored(v4(active_filters > 0 ? kAccentHover : kTextSubtle), "%s", sub.c_str());
        }

        ImGui::Dummy(ImVec2(0.0f, 4.0f));
        ImGui::Separator();
        ImGui::Dummy(ImVec2(0.0f, 4.0f));

        // --- Región desplazable interior del drawer ---
        ImGui::BeginChild("##DrawerScrollBody", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None);
        {
            // Preajustes rápidos de Ambiente (1 clic)
            SectionLabel("AMBIENTES RÁPIDOS (1 CLIC)");
            struct MoodBtn { const char* id; const char* lbl; IconFn icon; int id_val; };
            const MoodBtn moods[5] = {
                { "##dm_0", "Noche OLED",  icons::DrawMoon,       0 },
                { "##dm_1", "Naturaleza",  icons::DrawMountain,   1 },
                { "##dm_2", "Minimalista", icons::DrawMinimalism, 2 },
                { "##dm_3", "4K Nítido",   icons::DrawSparkle,    3 },
                { "##dm_4", "Sorpresa",    icons::DrawReset,      4 }
            };
            float av = ImGui::GetContentRegionAvail().x;
            float mw = std::floor((av - 6.0f) * 0.5f);
            for (int i = 0; i < 5; ++i) {
                if (i % 2 != 0) ImGui::SameLine(0.0f, 6.0f);
                if (PillToggle(moods[i].id, moods[i].icon, moods[i].lbl, false, (i == 4) ? av : mw, 26.0f)) {
                    apply_mood_preset(moods[i].id_val);
                }
            }

            ImGui::Dummy(ImVec2(0.0f, 8.0f));
            ImGui::Separator();
            ImGui::Dummy(ImVec2(0.0f, 8.0f));

            render_filters_panel();
            ImGui::Dummy(ImVec2(0.0f, 12.0f));
        }
        ImGui::EndChild();
    }
    ImGui::End();

    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);
}

void UIManager::render_visual_comfort_popup() {
    using namespace theme;
    ImGuiViewport* vp = ImGui::GetMainViewport();
    const float max_pop_h = std::max(280.0f, vp->WorkSize.y - 72.0f);
    ImGui::SetNextWindowSizeConstraints(ImVec2(376.0f, 0.0f), ImVec2(396.0f, max_pop_h));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16.0f, 14.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.0f, 8.0f));

    if (ImGui::BeginPopup("##VisualComfortPopup")) {
        auto& cfg = Config::instance();
        const float w_pop = 344.0f;
        ImGui::Dummy(ImVec2(w_pop, 0.0f));

        // 1. Temas curados (8 atmósferas con previsualización bicromática) + Modo Full Custom
        SectionLabel("TEMAS VISUALES (8 CURADOS + FULL CUSTOM)");
        const float bw = std::floor((w_pop - 6.0f) * 0.5f);
        for (int i = 0; i < kNumAtmospheres; ++i) {
            if (i % 2 != 0) ImGui::SameLine(0.0f, 6.0f);
            auto atm = static_cast<ThemeAtmosphere>(i);
            bool active = (!cfg.custom_bg_enabled && cfg.theme_atmosphere == i);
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

        // Botón modo Full Custom (fondo, paneles y acento 100% libres)
        ImU32 live_bg_col = make_col(custom_bg_rgb_[0], custom_bg_rgb_[1], custom_bg_rgb_[2]);
        ImU32 live_acc_col = make_col(custom_accent_rgb_[0], custom_accent_rgb_[1], custom_accent_rgb_[2]);
        if (RenderThemePresetButton("##full_custom_btn", "Modo Full Custom (Fondo y Acento libres)",
                                    live_bg_col, live_acc_col, cfg.custom_bg_enabled, w_pop, 32.0f)) {
            cfg.custom_bg_enabled = !cfg.custom_bg_enabled;
            if (cfg.custom_bg_enabled) {
                col_to_rgb(kBg, custom_bg_rgb_);
                col_to_rgb(kSurface, custom_surface_rgb_);
                col_to_rgb(kAccent, custom_accent_rgb_);
            }
            apply_visual_theme_from_config(true);
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("Elige cualquier color de fondo, paneles y acento con rueda cromática y código HEX");
        }

        const ImGuiColorEditFlags picker_flags =
            ImGuiColorEditFlags_NoAlpha |
            ImGuiColorEditFlags_PickerHueWheel |
            ImGuiColorEditFlags_DisplayHex;

        // 2. Controles de Fondo y Superficie en Modo Full Custom
        if (cfg.custom_bg_enabled) {
            ImGui::Separator();
            SectionLabel("FONDO Y SUPERFICIE (FULL CUSTOM)");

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
                    apply_visual_theme_from_config(true);
                }
            }

            ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 10.0f);
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(10.0f, 6.0f));
            ImGui::SetNextItemWidth(w_pop - 110.0f);
            if (ImGui::ColorEdit3("Fondo##FullCustomBg", custom_bg_rgb_, picker_flags)) {
                apply_visual_theme_from_config(false);
                theme_prefs_dirty_ = true;
            }
            if (ImGui::IsItemDeactivatedAfterEdit()) {
                apply_visual_theme_from_config(true);
            }

            if (ToggleSwitch("##sw_custom_surf", &cfg.custom_surface_enabled,
                             "Permite ajustar el color de las barras y paneles de forma independiente al fondo")) {
                if (cfg.custom_surface_enabled) {
                    col_to_rgb(kSurface, custom_surface_rgb_);
                }
                apply_visual_theme_from_config(true);
            }
            ImGui::SameLine(0.0f, 8.0f);
            ImGui::TextUnformatted("Personalizar color de paneles aparte");

            if (cfg.custom_surface_enabled) {
                ImGui::SetNextItemWidth(w_pop - 110.0f);
                if (ImGui::ColorEdit3("Paneles##FullCustomSurf", custom_surface_rgb_, picker_flags)) {
                    apply_visual_theme_from_config(false);
                    theme_prefs_dirty_ = true;
                }
                if (ImGui::IsItemDeactivatedAfterEdit()) {
                    apply_visual_theme_from_config(true);
                }
            } else {
                FontScope fs(fonts().regular, kFontCaption);
                ImGui::TextColored(v4(kTextSubtle), "Paneles, bordes y contraste de texto se calculan automáticamente.");
            }
            ImGui::PopStyleVar(2);
        }

        // 3. Selector detallado de Color de Acento (funciona sobre CUALQUIER tema curado o Full Custom)
        ImGui::Separator();
        {
            SectionLabel("COLOR DE ACENTO DETALLADO");
            if (cfg.custom_accent_enabled) {
                ImGui::SameLine(std::max(170.0f, w_pop - 94.0f));
                if (PillToggle("##reset_acc", icons::DrawReset, "Del tema", false, 94.0f, 20.0f)) {
                    cfg.custom_accent_enabled = false;
                    auto atm = static_cast<ThemeAtmosphere>(std::clamp(cfg.theme_atmosphere, 0, kNumAtmospheres - 1));
                    parse_hex_rgb(atmosphere_default_accent_hex(atm), custom_accent_rgb_);
                    apply_visual_theme_from_config(true);
                }
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("Restaurar el color de acento original del tema");
                }
            }
        }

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
                apply_visual_theme_from_config(true);
            }
        }

        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 10.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(10.0f, 6.0f));
        ImGui::SetNextItemWidth(w_pop - 110.0f);
        if (ImGui::ColorEdit3("Acento##DetailedAccent", custom_accent_rgb_, picker_flags)) {
            cfg.custom_accent_enabled = true;
            apply_visual_theme_from_config(false);
            theme_prefs_dirty_ = true;
        }
        if (ImGui::IsItemDeactivatedAfterEdit()) {
            apply_visual_theme_from_config(true);
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("Haz clic en el cuadro de color para abrir la rueda HSV o edita el código HEX directamente");
        }
        ImGui::PopStyleVar(2);

        // 4. Opciones de confort y modo Zen
        ImGui::Separator();
        SectionLabel("EXPERIENCIA RELAJADA");

        if (ToggleSwitch("##sw_relaxed", &cfg.relaxed_mode,
                         "Tarjetas más aireadas con metadatos ocultos en reposo y revelados al pasar el cursor")) {
            save_user_preferences();
        }
        ImGui::SameLine(0.0f, 8.0f);
        ImGui::TextUnformatted("Modo Relajado (cuadrícula limpia)");

        if (ToggleSwitch("##sw_zen_hud", &cfg.auto_hide_fullscreen_hud,
                         "En Pantalla Completa oculta suavemente los controles tras ~2.5 s sin mover el ratón")) {
            save_user_preferences();
        }
        ImGui::SameLine(0.0f, 8.0f);
        ImGui::TextUnformatted("HUD Zen auto-ocultable en pantalla completa");

        ImGui::EndPopup();
    } else if (theme_prefs_dirty_) {
        save_user_preferences();
        theme_prefs_dirty_ = false;
    }
    ImGui::PopStyleVar(2);
}

void UIManager::render_desktop_automation_popup() {
    using namespace theme;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16.0f, 14.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.0f, 8.0f));
    if (ImGui::BeginPopup("##DesktopAutoPopup")) {
        auto& cfg = Config::instance();

        SectionLabel("PANTALLA DESTINO (MULTI-MONITOR)");
        float w_pop = 344.0f;
        ImGui::Dummy(ImVec2(w_pop, 0.0f));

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
        if (theme::Button("##RefreshMons", icons::DrawReset, "Reescanear pantallas", ImVec2(w_pop, 26.0f), ButtonKind::Ghost)) {
            refresh_monitors();
        }

        // Historial: volver al fondo anterior en 1 clic
        auto prev_opt = LibraryManager::instance().peek_previous_applied();
        if (prev_opt.has_value()) {
            ImGui::Separator();
            SectionLabel("HISTORIAL DE FONDOS APLICADOS");
            std::string prev_name = !prev_opt->id.empty()
                ? ("#" + prev_opt->id)
                : fs::path(prev_opt->path).filename().string();
            std::string undo_lbl = "Volver al fondo anterior (" + prev_name + ")";
            if (theme::Button("##UndoWallpaperBtn", icons::DrawReset, undo_lbl.c_str(), ImVec2(w_pop, 32.0f), ButtonKind::Secondary)) {
                undo_last_wallpaper_async();
                ImGui::CloseCurrentPopup();
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Restaurar inmediatamente: %s", prev_opt->path.c_str());
            }
        }

        ImGui::Separator();
        SectionLabel("SINCRONIZACIÓN DE COLOR DE ACENTO");
        if (ToggleSwitch("##sw_accent", &cfg.sync_accent_color,
                         "Actualiza automáticamente el color de acento (KDE Plasma 6 o comando hook) al aplicar un fondo")) {
            save_user_preferences();
        }
        ImGui::SameLine(0.0f, 8.0f);
        ImGui::TextUnformatted("Sincronizar color de acento con el fondo");

        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(12.0f, 6.0f));
        ImGui::SetNextItemWidth(w_pop);
        if (ImGui::InputTextWithHint("##AccentHook", "Hook opcional: matugen image %f / wal -i %f",
                                     accent_hook_buf_, sizeof(accent_hook_buf_), ImGuiInputTextFlags_EnterReturnsTrue)) {
            save_user_preferences();
            show_toast("Hook de color guardado", true, 2.5f);
        }
        if (ImGui::IsItemDeactivatedAfterEdit()) {
            save_user_preferences();
        }
        ImGui::PopStyleVar();

        ImGui::Separator();
        SectionLabel("ROTACIÓN AUTOMÁTICA DE FONDOS");
        struct RotOpt { const char* lbl; int mins; };
        const RotOpt rots[5] = { { "Off", 0 }, { "5m", 5 }, { "15m", 15 }, { "30m", 30 }, { "1h", 60 } };
        float rw = std::floor((w_pop - 4.0f * 5.0f) / 5.0f);
        for (int i = 0; i < 5; ++i) {
            if (i > 0) ImGui::SameLine(0.0f, 5.0f);
            std::string rid = std::string("##rot_") + rots[i].lbl;
            if (PillToggle(rid.c_str(), nullptr, rots[i].lbl, cfg.auto_rotate_minutes == rots[i].mins, rw, 26.0f)) {
                cfg.auto_rotate_minutes = rots[i].mins;
                reset_auto_rotate_timer();
                save_user_preferences();
                if (bg_timer_enabled_ && cfg.auto_rotate_minutes > 0) {
                    std::string msg;
                    (void)LibraryManager::configure_background_rotation(cfg.auto_rotate_minutes, platform::get_executable_path(), true, msg);
                }
            }
        }

        const char* src_names[3] = { "Favoritos", "Descargados", "Resultados" };
        float sw = std::floor((w_pop - 2.0f * 6.0f) / 3.0f);
        for (int i = 0; i < 3; ++i) {
            if (i > 0) ImGui::SameLine(0.0f, 6.0f);
            std::string sid = "##rsrc_" + std::to_string(i);
            if (PillToggle(sid.c_str(), nullptr, src_names[i], cfg.auto_rotate_source == i, sw, 25.0f)) {
                cfg.auto_rotate_source = i;
                save_user_preferences();
            }
        }

        // Integración 1-clic con systemd --user para rotar incluso con WallFinder cerrado
        if (LibraryManager::is_systemd_user_available()) {
            bool prev_bg = bg_timer_enabled_;
            if (ToggleSwitch("##sw_bg_timer", &bg_timer_enabled_,
                             "Instala un temporizador ligero de systemd --user que ejecuta --apply-random con la app cerrada")) {
                std::string msg;
                int mins = cfg.auto_rotate_minutes > 0 ? cfg.auto_rotate_minutes : 30;
                bool ok = LibraryManager::configure_background_rotation(
                    mins, platform::get_executable_path(), bg_timer_enabled_, msg
                );
                if (!ok) {
                    bg_timer_enabled_ = prev_bg;
                }
                show_toast(msg, ok, 3.8f);
            }
            ImGui::SameLine(0.0f, 8.0f);
            ImGui::TextUnformatted("Rotar en segundo plano (systemd)");
        }

        if (theme::Button("##RotateNowBtn", icons::DrawSparkle, "Aplicar fondo aleatorio ahora", ImVec2(w_pop, 32.0f), ButtonKind::Secondary)) {
            trigger_random_rotation_async();
            ImGui::CloseCurrentPopup();
        }

        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(2);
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
    float bar_h = 34.0f;
    ImDrawList* dl = ImGui::GetWindowDrawList();

    dl->AddRectFilled(pos, ImVec2(pos.x + bar_w, pos.y + bar_h), kSurface, bar_h * 0.5f);
    dl->AddRect(pos, ImVec2(pos.x + bar_w, pos.y + bar_h), kBorder, bar_h * 0.5f);

    FontScope fs(fonts().medium, kFontSmall);
    float line_h = ImGui::GetTextLineHeight();
    float cy = pos.y + bar_h * 0.5f;
    float text_y = std::round(cy - line_h * 0.5f);

    // IZQUIERDA 1: Botón interactivo de Entorno / Pantalla / Historial / Acento / Rotación
    float x = pos.x + 12.0f;
    DesktopEnvironment de = wallpaper_setter_.get_desktop_environment();
    std::string de_str = to_string(de);
    if (!Config::instance().target_monitor.empty()) {
        de_str += " · " + Config::instance().target_monitor;
    }
    if (Config::instance().auto_rotate_minutes > 0) {
        de_str += " · " + std::to_string(Config::instance().auto_rotate_minutes) + "m";
    }
    ImVec2 de_sz = ImGui::CalcTextSize(de_str.c_str());
    float de_btn_w = 14.0f + 7.0f + de_sz.x + 20.0f;

    ImGui::SetCursorScreenPos(ImVec2(x, pos.y + 4.0f));
    bool open_de_pop = ImGui::InvisibleButton("##DeAutoBtn", ImVec2(de_btn_w, bar_h - 8.0f));
    bool de_hov = ImGui::IsItemHovered();
    if (de_hov) {
        dl->AddRectFilled(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), kSurface2, (bar_h - 8.0f) * 0.5f);
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        ImGui::SetTooltip("Multi-Monitor, Historial (Deshacer), Color de Acento y Rotación Automática");
    }
    icons::DrawDesktop(dl, ImVec2(x + 10.0f, cy), 14.0f, Config::instance().sync_accent_color ? kSuccess : kAccentHover);
    dl->AddText(ImVec2(x + 22.0f, text_y), kText, de_str.c_str());
    icons::DrawChevronUp(dl, ImVec2(x + 22.0f + de_sz.x + 9.0f, cy), 10.0f, kTextMuted);

    if (open_de_pop) {
        refresh_monitors();
        bg_timer_enabled_ = LibraryManager::is_background_rotation_enabled();
        ImGui::OpenPopup("##DesktopAutoPopup");
    }
    render_desktop_automation_popup();

    x += de_btn_w + 6.0f;
    dl->AddLine(ImVec2(x, cy - 8.0f), ImVec2(x, cy + 8.0f), kBorderHi, 1.0f);
    x += 8.0f;

    // IZQUIERDA 2: Botón de Apariencia y Confort Visual (Temas, Full Custom, Acento, Modo Relajado, HUD Zen)
    {
        const auto& cfg_sb = Config::instance();
        std::string atm_str = cfg_sb.custom_bg_enabled
            ? std::string("Full Custom")
            : std::string(atmosphere_name(current_atmosphere()));
        if (cfg_sb.relaxed_mode) {
            atm_str += " · Zen";
        }
        ImVec2 atm_sz = ImGui::CalcTextSize(atm_str.c_str());
        float atm_btn_w = 14.0f + 7.0f + atm_sz.x + 16.0f;

        ImGui::SetCursorScreenPos(ImVec2(x, pos.y + 4.0f));
        bool open_atm = ImGui::InvisibleButton("##ComfortBtn", ImVec2(atm_btn_w, bar_h - 8.0f));
        bool atm_hov = ImGui::IsItemHovered();
        if (atm_hov) {
            dl->AddRectFilled(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), kSurface2, (bar_h - 8.0f) * 0.5f);
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            ImGui::SetTooltip("Temas visuales, color de acento detallado, Modo Full Custom y confort Zen");
        }
        icons::DrawPalette(dl, ImVec2(x + 9.0f, cy), 13.5f, kAccent);
        dl->AddText(ImVec2(x + 21.0f, text_y), atm_hov ? kText : kTextMuted, atm_str.c_str());
        icons::DrawChevronUp(dl, ImVec2(x + 21.0f + atm_sz.x + 7.0f, cy), 9.5f, kTextSubtle);

        if (open_atm) {
            ImGui::OpenPopup("##VisualComfortPopup");
        }
        render_visual_comfort_popup();

        x += atm_btn_w + 6.0f;
    }

    if (bar_w >= 1020.0f) {
        dl->AddLine(ImVec2(x, cy - 8.0f), ImVec2(x, cy + 8.0f), kBorderHi, 1.0f);
        x += 8.0f;
        std::string path_str = Config::instance().wallpaper_dir.string();
        if (const char* home = std::getenv("HOME")) {
            std::string h(home);
            if (!h.empty() && path_str.rfind(h, 0) == 0) path_str = "~" + path_str.substr(h.size());
        }
        ImVec2 path_sz = ImGui::CalcTextSize(path_str.c_str());
        ImGui::SetCursorScreenPos(ImVec2(x - 2.0f, pos.y + 4.0f));
        bool open_dir = ImGui::InvisibleButton("##OpenDir", ImVec2(14.0f + 7.0f + path_sz.x + 8.0f, bar_h - 8.0f));
        bool dir_hov = ImGui::IsItemHovered();
        if (dir_hov) {
            dl->AddRectFilled(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), kSurface2, (bar_h - 8.0f) * 0.5f);
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            ImGui::SetTooltip("Abrir la carpeta de fondos descargados");
        }
        icons::DrawFolder(dl, ImVec2(x + 7.0f, cy), 14.0f, kWarning);
        dl->AddText(ImVec2(x + 21.0f, text_y), dir_hov ? kText : kTextMuted, path_str.c_str());
        if (open_dir) {
            std::error_code ec;
            fs::create_directories(Config::instance().wallpaper_dir, ec);
            platform::open_external(Config::instance().wallpaper_dir.string());
        }
        x += 14.0f + 7.0f + path_sz.x + 12.0f;
    }

    // CENTRO: fondos visibles y badge de actualización
    size_t count = 0;
    {
        std::lock_guard<std::mutex> lock(items_mutex_);
        count = items_.size();
    }
    std::string count_str = std::to_string(count) + (count == 1 ? " fondo" : " fondos");
    ImVec2 count_sz = ImGui::CalcTextSize(count_str.c_str());

    float cx = std::round(pos.x + (bar_w - (14.0f + 7.0f + count_sz.x)) * 0.5f);
    if (cx > x + 16.0f) {
        icons::DrawSparkle(dl, ImVec2(cx + 7.0f, cy), 14.0f, kAccentHover);
        dl->AddText(ImVec2(cx + 21.0f, text_y), kTextMuted, count_str.c_str());
    }

    if (update_available_.load()) {
        std::string upd_lbl = "★ Actualización " + latest_version_tag_;
        ImVec2 upd_sz = ImGui::CalcTextSize(upd_lbl.c_str());
        float btn_w = upd_sz.x + 22.0f;
        float btn_x = cx + 21.0f + count_sz.x + 14.0f;
        ImVec2 b0(btn_x, cy - 11.0f);
        ImVec2 b1(btn_x + btn_w, cy + 11.0f);

        ImGui::SetCursorScreenPos(b0);
        bool upd_clicked = ImGui::InvisibleButton("##UpdateBadgeBtn", ImVec2(btn_w, 22.0f));
        bool upd_hover = ImGui::IsItemHovered();
        dl->AddRectFilled(b0, b1, upd_hover ? kAccentHover : kAccentSoft, 11.0f);
        dl->AddRect(b0, b1, kAccent, 11.0f);
        dl->AddText(ImVec2(b0.x + 11.0f, std::round(cy - upd_sz.y * 0.5f)), upd_hover ? kAccentText : kText, upd_lbl.c_str());
        if (upd_hover) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            ImGui::SetTooltip("Nueva versión disponible en GitHub Releases");
        }
        if (upd_clicked && !release_url_.empty()) {
            platform::open_external(release_url_);
        }
    }

    // DERECHA: estado / notificación
    bool is_success = true;
    std::string toast = get_toast(is_success);
    bool busy = is_searching_.load() || is_loading_more_.load();
    ImVec2 toast_sz = ImGui::CalcTextSize(toast.c_str());
    float rx = pos.x + bar_w - 16.0f - toast_sz.x;
    ImU32 col = is_success ? kSuccess : kDanger;
    if (busy) {
        theme::mark_animating();
        float t = static_cast<float>(ImGui::GetTime());
        ImVec2 c(rx - 13.0f, cy);
        dl->PathArcTo(c, 6.0f, t * 7.0f, t * 7.0f + 4.4f, 16);
        dl->PathStroke(kAccentHover, 0, 2.0f);
        col = kTextMuted;
    } else if (is_success) {
        icons::DrawCheck(dl, ImVec2(rx - 13.0f, cy), 13.0f, col);
    } else {
        icons::DrawAlert(dl, ImVec2(rx - 13.0f, cy), 15.0f, col);
    }
    dl->AddText(ImVec2(rx, text_y), busy ? kTextMuted : (is_success ? kTextMuted : kDanger), toast.c_str());

    ImGui::SetCursorScreenPos(pos);
    ImGui::Dummy(ImVec2(bar_w, bar_h));
}

} // namespace wallpaper
