#pragma once

// =============================================================================
// Sistema de diseño: tokens de color dinámicos, atmósferas curadas, modo Full
// Custom (fondo, superficie y acento libres con contraste automático WCAG),
// tipografía y widgets base reutilizables.
// =============================================================================

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <string_view>

namespace wallpaper::theme {

// --- Tipografía ---------------------------------------------------------------
struct Fonts {
    ImFont* regular{nullptr};
    ImFont* medium{nullptr};
    ImFont* semibold{nullptr};
    ImFont* bold{nullptr};
};
inline Fonts& fonts() {
    static Fonts f;
    return f;
}

inline constexpr float kFontBase    = 15.0f;
inline constexpr float kFontSmall   = 12.5f;
inline constexpr float kFontCaption = 11.5f;
inline constexpr float kFontTitle   = 18.0f;

struct FontScope {
    FontScope(ImFont* f, float size) { ImGui::PushFont(f, size); }
    ~FontScope() { ImGui::PopFont(); }
    FontScope(const FontScope&) = delete;
    FontScope& operator=(const FontScope&) = delete;
};

// --- Utilidades puras de color (sin dependencia de contexto ImGui) ------------
inline ImU32 make_col(float r, float g, float b, float a = 1.0f) noexcept {
    auto to_u8 = [](float x) noexcept -> int {
        float c = std::clamp(x, 0.0f, 1.0f);
        return static_cast<int>(std::lround(c * 255.0f));
    };
    return IM_COL32(to_u8(r), to_u8(g), to_u8(b), to_u8(a));
}

inline void col_to_rgb(ImU32 c, float out_rgb[3]) noexcept {
    out_rgb[0] = static_cast<float>((c >> IM_COL32_R_SHIFT) & 0xFF) / 255.0f;
    out_rgb[1] = static_cast<float>((c >> IM_COL32_G_SHIFT) & 0xFF) / 255.0f;
    out_rgb[2] = static_cast<float>((c >> IM_COL32_B_SHIFT) & 0xFF) / 255.0f;
}

inline float relative_luminance(float r, float g, float b) noexcept {
    auto lin = [](float c) noexcept -> float {
        c = std::clamp(c, 0.0f, 1.0f);
        return (c <= 0.04045f) ? (c / 12.92f) : std::pow((c + 0.055f) / 1.055f, 2.4f);
    };
    return 0.2126f * lin(r) + 0.7152f * lin(g) + 0.0722f * lin(b);
}

inline void rgb_to_hsv(float r, float g, float b, float& out_h, float& out_s, float& out_v) noexcept {
    float mx = std::max({r, g, b});
    float mn = std::min({r, g, b});
    float d = mx - mn;
    out_v = mx;
    out_s = (mx > 1e-6f) ? (d / mx) : 0.0f;
    if (d < 1e-6f) {
        out_h = 0.0f;
    } else if (mx == r) {
        out_h = std::fmod((g - b) / d, 6.0f) / 6.0f;
        if (out_h < 0.0f) out_h += 1.0f;
    } else if (mx == g) {
        out_h = ((b - r) / d + 2.0f) / 6.0f;
    } else {
        out_h = ((r - g) / d + 4.0f) / 6.0f;
    }
}

inline void hsv_to_rgb(float h, float s, float v, float& out_r, float& out_g, float& out_b) noexcept {
    h = h - std::floor(h);
    s = std::clamp(s, 0.0f, 1.0f);
    v = std::clamp(v, 0.0f, 1.0f);
    float c = v * s;
    float x = c * (1.0f - std::fabs(std::fmod(h * 6.0f, 2.0f) - 1.0f));
    float m = v - c;
    float rp = 0.0f, gp = 0.0f, bp = 0.0f;
    int seg = static_cast<int>(std::floor(h * 6.0f)) % 6;
    switch (seg) {
        case 0: rp = c; gp = x; bp = 0.0f; break;
        case 1: rp = x; gp = c; bp = 0.0f; break;
        case 2: rp = 0.0f; gp = c; bp = x; break;
        case 3: rp = 0.0f; gp = x; bp = c; break;
        case 4: rp = x; gp = 0.0f; bp = c; break;
        default: rp = c; gp = 0.0f; bp = x; break;
    }
    out_r = rp + m;
    out_g = gp + m;
    out_b = bp + m;
}

inline bool parse_hex_rgb(std::string_view hex, float out_rgb[3]) noexcept {
    if (!hex.empty() && hex[0] == '#') hex.remove_prefix(1);
    if (hex.size() != 6) return false;
    auto hv = [](char c) noexcept -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
        if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
        return -1;
    };
    int d[6];
    for (int i = 0; i < 6; ++i) {
        d[i] = hv(hex[static_cast<size_t>(i)]);
        if (d[i] < 0) return false;
    }
    out_rgb[0] = static_cast<float>(d[0] * 16 + d[1]) / 255.0f;
    out_rgb[1] = static_cast<float>(d[2] * 16 + d[3]) / 255.0f;
    out_rgb[2] = static_cast<float>(d[4] * 16 + d[5]) / 255.0f;
    return true;
}

inline std::string format_hex_rgb(const float rgb[3]) {
    auto u8 = [](float x) -> int {
        return static_cast<int>(std::lround(std::clamp(x, 0.0f, 1.0f) * 255.0f));
    };
    char buf[16];
    std::snprintf(buf, sizeof(buf), "#%02x%02x%02x", u8(rgb[0]), u8(rgb[1]), u8(rgb[2]));
    return buf;
}

// --- Paleta dinámica por Atmósfera Visual (8 Temas Curados + Full Custom) -----
enum class ThemeAtmosphere : int {
    IndigoNight      = 0, // Noche Índigo: oscuro neutro equilibrado con acento índigo
    WarmGraphite     = 1, // Grafito Cálido: luz azul reducida, carbón cálido y acento ámbar arena
    PureOled         = 2, // OLED Puro: negro absoluto (#000000) con superficies tenues sin reflejos
    SereneForest     = 3, // Bosque Sereno: pino profundo y acento salvia relajante
    ArcticNord       = 4, // Nórdico Ártico: pizarra azulada tranquila y cian escarchado
    MidnightAmethyst = 5, // Amatista: carbón ciruela aterciopelado con lavanda suave
    SoftEspresso     = 6, // Espresso Rosa: tostado nocturno acogedor con oro rosa apagado
    WarmPaper        = 7  // Papel Cálido: modo claro suave sin deslumbramiento para el día
};

inline constexpr int kNumAtmospheres = 8;

inline const char* atmosphere_name(ThemeAtmosphere a) noexcept {
    switch (a) {
        case ThemeAtmosphere::WarmGraphite:     return "Grafito Cálido";
        case ThemeAtmosphere::PureOled:         return "OLED Puro";
        case ThemeAtmosphere::SereneForest:     return "Bosque Sereno";
        case ThemeAtmosphere::ArcticNord:       return "Nórdico Ártico";
        case ThemeAtmosphere::MidnightAmethyst: return "Amatista";
        case ThemeAtmosphere::SoftEspresso:     return "Espresso Rosa";
        case ThemeAtmosphere::WarmPaper:        return "Papel Cálido";
        case ThemeAtmosphere::IndigoNight:
        default:                                return "Noche Índigo";
    }
}

inline const char* atmosphere_description(ThemeAtmosphere a) noexcept {
    switch (a) {
        case ThemeAtmosphere::WarmGraphite:     return "Tonos cálidos con menos luz azul, ideal para la noche";
        case ThemeAtmosphere::PureOled:         return "Negro absoluto #000000 sin reflejos para paneles OLED";
        case ThemeAtmosphere::SereneForest:     return "Verde pino muy tenue y acento salvia de baja fatiga visual";
        case ThemeAtmosphere::ArcticNord:       return "Pizarra azulada estilo Nord con acento cian escarchado";
        case ThemeAtmosphere::MidnightAmethyst: return "Carbón violáceo aterciopelado con acento lavanda";
        case ThemeAtmosphere::SoftEspresso:     return "Base café oscura y acogedora con acento rosa cálido";
        case ThemeAtmosphere::WarmPaper:        return "Tema claro color pergamino suave sin deslumbrar de día";
        case ThemeAtmosphere::IndigoNight:
        default:                                return "Oscuro neutro equilibrado con acento índigo-violeta";
    }
}

inline ImU32 atmosphere_preview_bg(ThemeAtmosphere a) noexcept {
    switch (a) {
        case ThemeAtmosphere::WarmGraphite:     return IM_COL32(24, 21, 18, 255);
        case ThemeAtmosphere::PureOled:         return IM_COL32(0, 0, 0, 255);
        case ThemeAtmosphere::SereneForest:     return IM_COL32(14, 22, 20, 255);
        case ThemeAtmosphere::ArcticNord:       return IM_COL32(25, 30, 40, 255);
        case ThemeAtmosphere::MidnightAmethyst: return IM_COL32(22, 19, 31, 255);
        case ThemeAtmosphere::SoftEspresso:     return IM_COL32(24, 19, 22, 255);
        case ThemeAtmosphere::WarmPaper:        return IM_COL32(242, 239, 233, 255);
        case ThemeAtmosphere::IndigoNight:
        default:                                return IM_COL32(13, 15, 20, 255);
    }
}

inline ImU32 atmosphere_preview_swatch(ThemeAtmosphere a) noexcept {
    switch (a) {
        case ThemeAtmosphere::WarmGraphite:     return IM_COL32(217, 161, 107, 255);
        case ThemeAtmosphere::PureOled:         return IM_COL32(124, 138, 255, 255);
        case ThemeAtmosphere::SereneForest:     return IM_COL32(103, 184, 165, 255);
        case ThemeAtmosphere::ArcticNord:       return IM_COL32(136, 192, 208, 255);
        case ThemeAtmosphere::MidnightAmethyst: return IM_COL32(192, 153, 255, 255);
        case ThemeAtmosphere::SoftEspresso:     return IM_COL32(230, 169, 167, 255);
        case ThemeAtmosphere::WarmPaper:        return IM_COL32(91, 107, 192, 255);
        case ThemeAtmosphere::IndigoNight:
        default:                                return IM_COL32(124, 131, 255, 255);
    }
}

inline const char* atmosphere_default_bg_hex(ThemeAtmosphere a) noexcept {
    switch (a) {
        case ThemeAtmosphere::WarmGraphite:     return "#141210";
        case ThemeAtmosphere::PureOled:         return "#000000";
        case ThemeAtmosphere::SereneForest:     return "#0c1211";
        case ThemeAtmosphere::ArcticNord:       return "#191e28";
        case ThemeAtmosphere::MidnightAmethyst: return "#16131f";
        case ThemeAtmosphere::SoftEspresso:     return "#181316";
        case ThemeAtmosphere::WarmPaper:        return "#f2efe9";
        case ThemeAtmosphere::IndigoNight:
        default:                                return "#0d0f14";
    }
}

inline const char* atmosphere_default_surface_hex(ThemeAtmosphere a) noexcept {
    switch (a) {
        case ThemeAtmosphere::WarmGraphite:     return "#1d1a17";
        case ThemeAtmosphere::PureOled:         return "#0b0c10";
        case ThemeAtmosphere::SereneForest:     return "#121b19";
        case ThemeAtmosphere::ArcticNord:       return "#232a38";
        case ThemeAtmosphere::MidnightAmethyst: return "#211c2e";
        case ThemeAtmosphere::SoftEspresso:     return "#241d21";
        case ThemeAtmosphere::WarmPaper:        return "#faf8f4";
        case ThemeAtmosphere::IndigoNight:
        default:                                return "#14171f";
    }
}

inline const char* atmosphere_default_accent_hex(ThemeAtmosphere a) noexcept {
    switch (a) {
        case ThemeAtmosphere::WarmGraphite:     return "#d9a16b";
        case ThemeAtmosphere::PureOled:         return "#7c8aff";
        case ThemeAtmosphere::SereneForest:     return "#67b8a5";
        case ThemeAtmosphere::ArcticNord:       return "#88c0d0";
        case ThemeAtmosphere::MidnightAmethyst: return "#c099ff";
        case ThemeAtmosphere::SoftEspresso:     return "#e6a9a7";
        case ThemeAtmosphere::WarmPaper:        return "#5b6bc0";
        case ThemeAtmosphere::IndigoNight:
        default:                                return "#7c83ff";
    }
}

inline ImU32 kBg          = IM_COL32(13, 15, 20, 255);
inline ImU32 kSurface     = IM_COL32(20, 23, 31, 255);
inline ImU32 kSurface2    = IM_COL32(27, 31, 42, 255);
inline ImU32 kSurface3    = IM_COL32(36, 41, 55, 255);
inline ImU32 kBorder      = IM_COL32(255, 255, 255, 16);
inline ImU32 kBorderHi    = IM_COL32(255, 255, 255, 34);
inline ImU32 kText        = IM_COL32(232, 235, 243, 255);
inline ImU32 kTextMuted   = IM_COL32(146, 153, 172, 255);
inline ImU32 kTextSubtle  = IM_COL32(98, 105, 124, 255);
inline ImU32 kAccent      = IM_COL32(124, 131, 255, 255);
inline ImU32 kAccentHover = IM_COL32(145, 151, 255, 255);
inline ImU32 kAccentDown  = IM_COL32(104, 110, 236, 255);
inline ImU32 kAccentSoft  = IM_COL32(124, 131, 255, 38);
inline ImU32 kAccentSoftH = IM_COL32(124, 131, 255, 62);
inline ImU32 kAccentRing  = IM_COL32(124, 131, 255, 150);
inline ImU32 kAccentText  = IM_COL32(255, 255, 255, 255);
inline ImU32 kSuccess     = IM_COL32(74, 222, 128, 255);
inline ImU32 kDanger      = IM_COL32(248, 113, 113, 255);
inline ImU32 kWarning     = IM_COL32(251, 191, 36, 255);

inline ThemeAtmosphere& active_atmosphere_ref() noexcept {
    static ThemeAtmosphere cur = ThemeAtmosphere::IndigoNight;
    return cur;
}
inline ThemeAtmosphere current_atmosphere() noexcept {
    return active_atmosphere_ref();
}

inline bool& is_light_bg_ref() noexcept {
    static bool light = false;
    return light;
}
inline bool is_light_theme() noexcept {
    return is_light_bg_ref();
}

inline float& light_blend_ref() noexcept {
    static float blend = 0.0f;
    return blend;
}
inline float light_logo_blend() noexcept {
    return light_blend_ref();
}

struct ThemePalette {
    ImU32 bg{0}, surface{0}, surface2{0}, surface3{0};
    ImU32 border{0}, border_hi{0};
    ImU32 text{0}, text_muted{0}, text_subtle{0};
    ImU32 accent{0}, accent_hover{0}, accent_down{0};
    ImU32 accent_soft{0}, accent_soft_h{0}, accent_ring{0}, accent_text{0};
    ImU32 success{0}, danger{0}, warning{0};
    float light_blend{0.0f};
    bool is_light{false};
};

inline ThemePalette capture_palette() noexcept {
    ThemePalette p;
    p.bg            = kBg;
    p.surface       = kSurface;
    p.surface2      = kSurface2;
    p.surface3      = kSurface3;
    p.border        = kBorder;
    p.border_hi     = kBorderHi;
    p.text          = kText;
    p.text_muted    = kTextMuted;
    p.text_subtle   = kTextSubtle;
    p.accent        = kAccent;
    p.accent_hover  = kAccentHover;
    p.accent_down   = kAccentDown;
    p.accent_soft   = kAccentSoft;
    p.accent_soft_h = kAccentSoftH;
    p.accent_ring   = kAccentRing;
    p.accent_text   = kAccentText;
    p.success       = kSuccess;
    p.danger        = kDanger;
    p.warning       = kWarning;
    p.light_blend   = light_blend_ref();
    p.is_light      = is_light_bg_ref();
    return p;
}

inline ImU32 lerp_u32_pure(ImU32 a, ImU32 b, float t) noexcept {
    t = std::clamp(t, 0.0f, 1.0f);
    auto ch = [t](ImU32 c1, ImU32 c2, int shift) noexcept -> ImU32 {
        float v1 = static_cast<float>((c1 >> shift) & 0xFF);
        float v2 = static_cast<float>((c2 >> shift) & 0xFF);
        int res = std::clamp(static_cast<int>(std::lround(v1 + (v2 - v1) * t)), 0, 255);
        return static_cast<ImU32>(res) << shift;
    };
    return ch(a, b, IM_COL32_R_SHIFT) |
           ch(a, b, IM_COL32_G_SHIFT) |
           ch(a, b, IM_COL32_B_SHIFT) |
           ch(a, b, IM_COL32_A_SHIFT);
}

inline void apply_interpolated_palette(const ThemePalette& from, const ThemePalette& to, float t) noexcept {
    t = std::clamp(t, 0.0f, 1.0f);
    kBg          = lerp_u32_pure(from.bg,            to.bg,            t);
    kSurface     = lerp_u32_pure(from.surface,       to.surface,       t);
    kSurface2    = lerp_u32_pure(from.surface2,      to.surface2,      t);
    kSurface3    = lerp_u32_pure(from.surface3,      to.surface3,      t);
    kBorder      = lerp_u32_pure(from.border,        to.border,        t);
    kBorderHi    = lerp_u32_pure(from.border_hi,     to.border_hi,     t);
    kText        = lerp_u32_pure(from.text,          to.text,          t);
    kTextMuted   = lerp_u32_pure(from.text_muted,    to.text_muted,    t);
    kTextSubtle  = lerp_u32_pure(from.text_subtle,   to.text_subtle,   t);
    kAccent      = lerp_u32_pure(from.accent,        to.accent,        t);
    kAccentHover = lerp_u32_pure(from.accent_hover,  to.accent_hover,  t);
    kAccentDown  = lerp_u32_pure(from.accent_down,   to.accent_down,   t);
    kAccentSoft  = lerp_u32_pure(from.accent_soft,   to.accent_soft,   t);
    kAccentSoftH = lerp_u32_pure(from.accent_soft_h, to.accent_soft_h, t);
    kAccentRing  = lerp_u32_pure(from.accent_ring,   to.accent_ring,   t);
    kAccentText  = lerp_u32_pure(from.accent_text,   to.accent_text,   t);
    kSuccess     = lerp_u32_pure(from.success,       to.success,       t);
    kDanger      = lerp_u32_pure(from.danger,        to.danger,        t);
    kWarning     = lerp_u32_pure(from.warning,       to.warning,       t);
    light_blend_ref() = from.light_blend + (to.light_blend - from.light_blend) * t;
    is_light_bg_ref() = (t >= 0.5f) ? to.is_light : from.is_light;
}

// Deriva todos los tokens de acento (normal/hover/down/soft/ring/texto legible) a partir de cualquier RGB
inline void apply_custom_accent(float r, float g, float b) noexcept {
    r = std::clamp(r, 0.0f, 1.0f);
    g = std::clamp(g, 0.0f, 1.0f);
    b = std::clamp(b, 0.0f, 1.0f);

    float h = 0.0f, s = 0.0f, v = 0.0f;
    rgb_to_hsv(r, g, b, h, s, v);
    const bool light_bg = is_light_theme();

    float hr = r, hg = g, hb = b;
    if (light_bg) {
        hsv_to_rgb(h, std::min(1.0f, s * 1.06f), std::max(0.10f, v - 0.08f), hr, hg, hb);
    } else {
        float hv = (v > 0.90f) ? std::max(0.75f, v - 0.08f) : std::min(1.0f, v + (v < 0.28f ? 0.16f : 0.09f));
        float hs = (v > 0.85f) ? (s * 0.88f) : (s * 0.93f);
        hsv_to_rgb(h, hs, hv, hr, hg, hb);
    }

    float dr = r, dg = g, db = b;
    hsv_to_rgb(h, std::min(1.0f, s * 1.06f), std::max(0.08f, v - 0.12f), dr, dg, db);

    kAccent      = make_col(r, g, b, 1.0f);
    kAccentHover = make_col(hr, hg, hb, 1.0f);
    kAccentDown  = make_col(dr, dg, db, 1.0f);
    kAccentSoft  = make_col(r, g, b, light_bg ? 0.16f : 0.15f);
    kAccentSoftH = make_col(r, g, b, light_bg ? 0.26f : 0.25f);
    kAccentRing  = make_col(r, g, b, light_bg ? 0.68f : 0.60f);

    const float lum = relative_luminance(r, g, b);
    kAccentText  = (lum > 0.36f) ? IM_COL32(18, 20, 26, 255) : IM_COL32(255, 255, 255, 255);
}

inline bool apply_custom_accent_hex(std::string_view hex) noexcept {
    float rgb[3];
    if (!parse_hex_rgb(hex, rgb)) return false;
    apply_custom_accent(rgb[0], rgb[1], rgb[2]);
    return true;
}

// Deriva fondo, superficies escalonadas, bordes y tipografía legible a partir de cualquier RGB
inline void apply_custom_background(float r, float g, float b) noexcept {
    r = std::clamp(r, 0.0f, 1.0f);
    g = std::clamp(g, 0.0f, 1.0f);
    b = std::clamp(b, 0.0f, 1.0f);

    const float lum = relative_luminance(r, g, b);
    // Histéresis suave en el umbral claro/oscuro para evitar parpadeos al arrastrar sobre tonos grises medios
    const bool was_light = is_light_bg_ref();
    const bool light = was_light ? (lum > 0.34f) : (lum > 0.42f);
    is_light_bg_ref() = light;
    light_blend_ref() = light ? 1.0f : 0.0f;

    float h = 0.0f, s = 0.0f, v = 0.0f;
    rgb_to_hsv(r, g, b, h, s, v);

    kBg = make_col(r, g, b, 1.0f);

    auto mix_c = [](float a, float b_val, float t) noexcept {
        return a + (b_val - a) * t;
    };

    if (!light) {
        auto step_up = [&](float dv, float sat_mul) noexcept -> ImU32 {
            if (s < 0.04f || v < 0.02f) {
                float nr = std::clamp(r + dv * 0.96f, 0.0f, 1.0f);
                float ng = std::clamp(g + dv * 0.99f, 0.0f, 1.0f);
                float nb = std::clamp(b + dv * 1.06f, 0.0f, 1.0f);
                return make_col(nr, ng, nb, 1.0f);
            }
            float nr = 0.0f, ng = 0.0f, nb = 0.0f;
            hsv_to_rgb(h, s * sat_mul, std::min(0.92f, v + dv), nr, ng, nb);
            return make_col(nr, ng, nb, 1.0f);
        };
        kSurface  = step_up(0.042f, 0.94f);
        kSurface2 = step_up(0.088f, 0.88f);
        kSurface3 = step_up(0.138f, 0.82f);

        float tr = 0.0f, tg = 0.0f, tb = 0.0f;
        hsv_to_rgb(h, std::min(s * 0.14f, 0.10f), 0.94f, tr, tg, tb);
        kBorder     = make_col(tr, tg, tb, 0.085f);
        kBorderHi   = make_col(tr, tg, tb, 0.175f);
        kText       = make_col(tr, tg, tb, 1.0f);
        kTextMuted  = make_col(mix_c(r, tr, 0.62f), mix_c(g, tg, 0.62f), mix_c(b, tb, 0.62f), 1.0f);
        kTextSubtle = make_col(mix_c(r, tr, 0.42f), mix_c(g, tg, 0.42f), mix_c(b, tb, 0.42f), 1.0f);

        kSuccess = IM_COL32(74, 222, 128, 255);
        kDanger  = IM_COL32(248, 113, 113, 255);
        kWarning = IM_COL32(251, 191, 36, 255);
    } else {
        auto step_light = [&](float dv, float sat_mul) noexcept -> ImU32 {
            float nr = 0.0f, ng = 0.0f, nb = 0.0f;
            hsv_to_rgb(h, std::clamp(s * sat_mul, 0.0f, 1.0f), std::clamp(v + dv, 0.08f, 0.99f), nr, ng, nb);
            return make_col(nr, ng, nb, 1.0f);
        };
        if (v < 0.955f) {
            kSurface  = step_light(+0.038f, 0.60f);
            kSurface2 = step_light(-0.048f, 1.05f);
            kSurface3 = step_light(-0.098f, 1.10f);
        } else {
            kSurface  = step_light(-0.030f, 1.05f);
            kSurface2 = step_light(-0.068f, 1.10f);
            kSurface3 = step_light(-0.115f, 1.12f);
        }

        float ir = 0.0f, ig = 0.0f, ib = 0.0f;
        hsv_to_rgb(h, std::min(s * 0.35f, 0.18f), 0.14f, ir, ig, ib);
        kBorder     = make_col(ir, ig, ib, 0.12f);
        kBorderHi   = make_col(ir, ig, ib, 0.24f);
        kText       = make_col(ir, ig, ib, 1.0f);
        kTextMuted  = make_col(mix_c(r, ir, 0.62f), mix_c(g, ig, 0.62f), mix_c(b, ib, 0.62f), 1.0f);
        kTextSubtle = make_col(mix_c(r, ir, 0.42f), mix_c(g, ig, 0.42f), mix_c(b, ib, 0.42f), 1.0f);

        kSuccess = IM_COL32(22, 148, 76, 255);
        kDanger  = IM_COL32(204, 52, 58, 255);
        kWarning = IM_COL32(186, 124, 12, 255);
    }
}

inline bool apply_custom_background_hex(std::string_view hex) noexcept {
    float rgb[3];
    if (!parse_hex_rgb(hex, rgb)) return false;
    apply_custom_background(rgb[0], rgb[1], rgb[2]);
    return true;
}

// Permite personalizar por separado el color base de paneles/tarjetas en modo Full Custom
inline void apply_custom_surface(float sr, float sg, float sb) noexcept {
    sr = std::clamp(sr, 0.0f, 1.0f);
    sg = std::clamp(sg, 0.0f, 1.0f);
    sb = std::clamp(sb, 0.0f, 1.0f);
    const float lum = relative_luminance(sr, sg, sb);
    float h = 0.0f, s = 0.0f, v = 0.0f;
    rgb_to_hsv(sr, sg, sb, h, s, v);

    kSurface = make_col(sr, sg, sb, 1.0f);
    if (lum <= 0.38f) {
        float r2 = 0.0f, g2 = 0.0f, b2 = 0.0f;
        float r3 = 0.0f, g3 = 0.0f, b3 = 0.0f;
        if (s < 0.04f || v < 0.02f) {
            r2 = std::clamp(sr + 0.046f, 0.0f, 1.0f); g2 = std::clamp(sg + 0.048f, 0.0f, 1.0f); b2 = std::clamp(sb + 0.054f, 0.0f, 1.0f);
            r3 = std::clamp(sr + 0.095f, 0.0f, 1.0f); g3 = std::clamp(sg + 0.098f, 0.0f, 1.0f); b3 = std::clamp(sb + 0.106f, 0.0f, 1.0f);
        } else {
            hsv_to_rgb(h, s * 0.92f, std::min(0.92f, v + 0.048f), r2, g2, b2);
            hsv_to_rgb(h, s * 0.85f, std::min(0.95f, v + 0.098f), r3, g3, b3);
        }
        kSurface2 = make_col(r2, g2, b2, 1.0f);
        kSurface3 = make_col(r3, g3, b3, 1.0f);
    } else {
        float r2 = 0.0f, g2 = 0.0f, b2 = 0.0f;
        float r3 = 0.0f, g3 = 0.0f, b3 = 0.0f;
        hsv_to_rgb(h, std::min(1.0f, s * 1.08f), std::max(0.08f, v - 0.055f), r2, g2, b2);
        hsv_to_rgb(h, std::min(1.0f, s * 1.12f), std::max(0.08f, v - 0.110f), r3, g3, b3);
        kSurface2 = make_col(r2, g2, b2, 1.0f);
        kSurface3 = make_col(r3, g3, b3, 1.0f);
    }
}

inline bool apply_custom_surface_hex(std::string_view hex) noexcept {
    float rgb[3];
    if (!parse_hex_rgb(hex, rgb)) return false;
    apply_custom_surface(rgb[0], rgb[1], rgb[2]);
    return true;
}

inline void apply_atmosphere(ThemeAtmosphere a) noexcept {
    active_atmosphere_ref() = a;
    is_light_bg_ref() = false;
    light_blend_ref() = 0.0f;
    switch (a) {
        case ThemeAtmosphere::WarmGraphite:
            kBg          = IM_COL32(20, 18, 16, 255);
            kSurface     = IM_COL32(29, 26, 23, 255);
            kSurface2    = IM_COL32(39, 35, 31, 255);
            kSurface3    = IM_COL32(52, 46, 41, 255);
            kBorder      = IM_COL32(255, 238, 214, 17);
            kBorderHi    = IM_COL32(255, 238, 214, 36);
            kText        = IM_COL32(240, 235, 228, 255);
            kTextMuted   = IM_COL32(168, 158, 146, 255);
            kTextSubtle  = IM_COL32(122, 113, 104, 255);
            kSuccess     = IM_COL32(110, 206, 140, 255);
            kDanger      = IM_COL32(236, 112, 106, 255);
            kWarning     = IM_COL32(245, 195, 92, 255);
            apply_custom_accent(217.0f / 255.0f, 161.0f / 255.0f, 107.0f / 255.0f);
            break;

        case ThemeAtmosphere::PureOled:
            kBg          = IM_COL32(0, 0, 0, 255);
            kSurface     = IM_COL32(11, 12, 16, 255);
            kSurface2    = IM_COL32(19, 21, 28, 255);
            kSurface3    = IM_COL32(30, 33, 44, 255);
            kBorder      = IM_COL32(255, 255, 255, 18);
            kBorderHi    = IM_COL32(255, 255, 255, 38);
            kText        = IM_COL32(234, 237, 246, 255);
            kTextMuted   = IM_COL32(142, 149, 168, 255);
            kTextSubtle  = IM_COL32(92, 99, 118, 255);
            kSuccess     = IM_COL32(74, 222, 128, 255);
            kDanger      = IM_COL32(248, 113, 113, 255);
            kWarning     = IM_COL32(251, 191, 36, 255);
            apply_custom_accent(124.0f / 255.0f, 138.0f / 255.0f, 255.0f / 255.0f);
            break;

        case ThemeAtmosphere::SereneForest:
            kBg          = IM_COL32(12, 18, 17, 255);
            kSurface     = IM_COL32(18, 27, 25, 255);
            kSurface2    = IM_COL32(26, 38, 35, 255);
            kSurface3    = IM_COL32(35, 50, 46, 255);
            kBorder      = IM_COL32(210, 245, 236, 16);
            kBorderHi    = IM_COL32(210, 245, 236, 34);
            kText        = IM_COL32(228, 240, 237, 255);
            kTextMuted   = IM_COL32(140, 168, 161, 255);
            kTextSubtle  = IM_COL32(92, 118, 112, 255);
            kSuccess     = IM_COL32(94, 214, 148, 255);
            kDanger      = IM_COL32(240, 118, 118, 255);
            kWarning     = IM_COL32(242, 196, 98, 255);
            apply_custom_accent(103.0f / 255.0f, 184.0f / 255.0f, 165.0f / 255.0f);
            break;

        case ThemeAtmosphere::ArcticNord:
            kBg          = IM_COL32(25, 30, 40, 255);
            kSurface     = IM_COL32(35, 42, 56, 255);
            kSurface2    = IM_COL32(45, 54, 71, 255);
            kSurface3    = IM_COL32(58, 69, 90, 255);
            kBorder      = IM_COL32(216, 232, 246, 18);
            kBorderHi    = IM_COL32(216, 232, 246, 38);
            kText        = IM_COL32(236, 239, 244, 255);
            kTextMuted   = IM_COL32(162, 174, 194, 255);
            kTextSubtle  = IM_COL32(114, 127, 150, 255);
            kSuccess     = IM_COL32(163, 190, 140, 255);
            kDanger      = IM_COL32(191, 97, 106, 255);
            kWarning     = IM_COL32(235, 203, 139, 255);
            apply_custom_accent(136.0f / 255.0f, 192.0f / 255.0f, 208.0f / 255.0f);
            break;

        case ThemeAtmosphere::MidnightAmethyst:
            kBg          = IM_COL32(22, 19, 31, 255);
            kSurface     = IM_COL32(33, 28, 46, 255);
            kSurface2    = IM_COL32(44, 38, 61, 255);
            kSurface3    = IM_COL32(58, 50, 79, 255);
            kBorder      = IM_COL32(232, 218, 255, 17);
            kBorderHi    = IM_COL32(232, 218, 255, 36);
            kText        = IM_COL32(238, 234, 248, 255);
            kTextMuted   = IM_COL32(164, 156, 186, 255);
            kTextSubtle  = IM_COL32(114, 106, 136, 255);
            kSuccess     = IM_COL32(138, 224, 168, 255);
            kDanger      = IM_COL32(243, 139, 168, 255);
            kWarning     = IM_COL32(249, 226, 175, 255);
            apply_custom_accent(192.0f / 255.0f, 153.0f / 255.0f, 255.0f / 255.0f);
            break;

        case ThemeAtmosphere::SoftEspresso:
            kBg          = IM_COL32(24, 19, 22, 255);
            kSurface     = IM_COL32(36, 29, 33, 255);
            kSurface2    = IM_COL32(48, 39, 44, 255);
            kSurface3    = IM_COL32(62, 51, 57, 255);
            kBorder      = IM_COL32(252, 228, 232, 17);
            kBorderHi    = IM_COL32(252, 228, 232, 36);
            kText        = IM_COL32(242, 234, 236, 255);
            kTextMuted   = IM_COL32(174, 158, 164, 255);
            kTextSubtle  = IM_COL32(124, 110, 116, 255);
            kSuccess     = IM_COL32(124, 206, 168, 255);
            kDanger      = IM_COL32(235, 111, 146, 255);
            kWarning     = IM_COL32(246, 193, 119, 255);
            apply_custom_accent(230.0f / 255.0f, 169.0f / 255.0f, 167.0f / 255.0f);
            break;

        case ThemeAtmosphere::WarmPaper:
            is_light_bg_ref() = true;
            light_blend_ref() = 1.0f;
            kBg          = IM_COL32(242, 239, 233, 255);
            kSurface     = IM_COL32(250, 248, 244, 255);
            kSurface2    = IM_COL32(231, 226, 216, 255);
            kSurface3    = IM_COL32(218, 212, 200, 255);
            kBorder      = IM_COL32(38, 34, 28, 26);
            kBorderHi    = IM_COL32(38, 34, 28, 52);
            kText        = IM_COL32(34, 31, 27, 255);
            kTextMuted   = IM_COL32(96, 90, 82, 255);
            kTextSubtle  = IM_COL32(138, 131, 120, 255);
            kSuccess     = IM_COL32(22, 148, 76, 255);
            kDanger      = IM_COL32(204, 52, 58, 255);
            kWarning     = IM_COL32(186, 124, 12, 255);
            apply_custom_accent(91.0f / 255.0f, 107.0f / 255.0f, 192.0f / 255.0f);
            break;

        case ThemeAtmosphere::IndigoNight:
        default:
            kBg          = IM_COL32(13, 15, 20, 255);
            kSurface     = IM_COL32(20, 23, 31, 255);
            kSurface2    = IM_COL32(27, 31, 42, 255);
            kSurface3    = IM_COL32(36, 41, 55, 255);
            kBorder      = IM_COL32(255, 255, 255, 16);
            kBorderHi    = IM_COL32(255, 255, 255, 34);
            kText        = IM_COL32(232, 235, 243, 255);
            kTextMuted   = IM_COL32(146, 153, 172, 255);
            kTextSubtle  = IM_COL32(98, 105, 124, 255);
            kSuccess     = IM_COL32(74, 222, 128, 255);
            kDanger      = IM_COL32(248, 113, 113, 255);
            kWarning     = IM_COL32(251, 191, 36, 255);
            apply_custom_accent(124.0f / 255.0f, 131.0f / 255.0f, 255.0f / 255.0f);
            break;
    }
}

inline ImVec4 v4(ImU32 c) { return ImGui::ColorConvertU32ToFloat4(c); }

// --- Métricas -----------------------------------------------------------------
inline constexpr float kControlH = 36.0f;  // Altura estándar de controles
inline constexpr float kChipH    = 32.0f;  // Altura de chips / toggles
inline constexpr float kRadius   = 12.0f;  // Tarjetas y paneles

using IconFn = void (*)(ImDrawList*, ImVec2, float, ImU32);

// Etiqueta de sección: pequeña, seminegrita, con espaciado amplio y color atenuado
inline void SectionLabel(const char* text) {
    FontScope fs(fonts().semibold, kFontCaption);
    ImGui::PushStyleColor(ImGuiCol_Text, v4(kTextSubtle));
    ImGui::TextUnformatted(text);
    ImGui::PopStyleColor();
}

// Seguimiento ligero de animaciones activas para permitir reposo de 0% CPU cuando la UI está estática
inline bool& animating_flag() noexcept {
    static bool active = false;
    return active;
}
inline void mark_animating() noexcept { animating_flag() = true; }
inline bool consume_animating_flag() noexcept {
    bool was = animating_flag();
    animating_flag() = false;
    return was;
}

// Interpolación suave por widget (animaciones de hover/activo)
inline float Animate(ImGuiID id, float target, float speed = 14.0f) {
    ImGuiStorage* st = ImGui::GetStateStorage();
    float v = st->GetFloat(id, target);
    if (std::abs(v - target) < 0.002f) {
        if (v != target) st->SetFloat(id, target);
        return target;
    }
    mark_animating();
    float dt = std::min(ImGui::GetIO().DeltaTime, 0.05f);
    v += (target - v) * std::min(1.0f, dt * speed);
    if (std::abs(v - target) < 0.002f) {
        v = target;
    }
    st->SetFloat(id, v);
    return v;
}

inline ImU32 Lerp(ImU32 a, ImU32 b, float t) {
    ImVec4 A = v4(a), B = v4(b);
    return ImGui::ColorConvertFloat4ToU32(ImVec4(A.x + (B.x - A.x) * t, A.y + (B.y - A.y) * t,
                                                 A.z + (B.z - A.z) * t, A.w + (B.w - A.w) * t));
}

// Aplica multiplicador de alfa uniforme a vértices recién emitidos en ImDrawList (fade de cuadrícula/tarjetas)
inline void FadeDrawListVerts(ImDrawList* dl, int vtx_start, float alpha) noexcept {
    alpha = std::clamp(alpha, 0.0f, 1.0f);
    if (alpha >= 0.999f || !dl) return;
    const int vtx_end = dl->VtxBuffer.Size;
    for (int i = vtx_start; i < vtx_end; ++i) {
        ImU32& c = dl->VtxBuffer[i].col;
        unsigned int a = (c >> IM_COL32_A_SHIFT) & 0xFFu;
        unsigned int na = static_cast<unsigned int>(std::lround(static_cast<float>(a) * alpha));
        c = (c & ~IM_COL32_A_MASK) | (na << IM_COL32_A_SHIFT);
    }
}

// Chip/píldora seleccionable con icono opcional. Si width <= 0 se ajusta al contenido.
inline bool PillToggle(const char* id, IconFn icon, const char* label, bool active,
                       float width = 0.0f, float height = kChipH, ImU32 icon_tint = 0) {
    FontScope fs(fonts().medium, kFontSmall + 0.5f);
    const float icon_sz = 14.0f;
    const float gap = (icon && label && *label) ? 7.0f : 0.0f;
    ImVec2 tsz = (label && *label) ? ImGui::CalcTextSize(label) : ImVec2(0, 0);
    float content_w = (icon ? icon_sz : 0.0f) + gap + tsz.x;
    float w = width > 0.0f ? width : content_w + 28.0f;

    ImGui::PushID(id);
    bool clicked = ImGui::InvisibleButton("##pill", ImVec2(w, height));
    bool hovered = ImGui::IsItemHovered();
    bool held = ImGui::IsItemActive();
    ImGuiID aid = ImGui::GetID("##anim");
    float t_act = Animate(aid, active ? 1.0f : 0.0f);
    float t_hov = Animate(aid + 1, hovered ? 1.0f : 0.0f, 18.0f);
    ImGui::PopID();

    ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float r = height * 0.5f;

    ImU32 bg = Lerp(Lerp(kSurface2, kSurface3, t_hov), Lerp(kAccentSoft, kAccentSoftH, t_hov), t_act);
    ImU32 border = Lerp(Lerp(kBorder, kBorderHi, t_hov), kAccentRing, t_act);
    if (held) bg = Lerp(bg, kSurface3, 0.5f);
    dl->AddRectFilled(a, b, ImGui::GetColorU32(bg), r);
    dl->AddRect(a, b, ImGui::GetColorU32(border), r, 0, 1.0f);

    ImU32 txt = Lerp(kTextMuted, kText, std::max(t_act, t_hov * 0.6f));
    float x = std::round(a.x + (w - content_w) * 0.5f);
    float cy = std::round((a.y + b.y) * 0.5f);
    if (icon) {
        ImU32 ic = icon_tint ? icon_tint : Lerp(kTextMuted, kAccentHover, t_act);
        icon(dl, ImVec2(x + icon_sz * 0.5f, cy), icon_sz, ImGui::GetColorU32(ic));
        x += icon_sz + gap;
    }
    if (tsz.x > 0.0f) {
        dl->AddText(ImVec2(x, std::round(cy - tsz.y * 0.5f)), ImGui::GetColorU32(txt), label);
    }
    return clicked;
}

// Interruptor estilo iOS/Material (adaptativo a temas oscuros y claros)
inline bool ToggleSwitch(const char* id, bool* v, const char* tooltip = nullptr) {
    const float h = 20.0f, w = 36.0f;
    ImGui::PushID(id);
    bool clicked = ImGui::InvisibleButton("##sw", ImVec2(w, h));
    if (clicked) *v = !*v;
    bool hovered = ImGui::IsItemHovered();
    float t = Animate(ImGui::GetID("##swa"), *v ? 1.0f : 0.0f, 16.0f);
    ImGui::PopID();

    ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImU32 off_col = hovered ? kSurface3 : Lerp(kSurface2, kSurface3, 0.55f);
    ImU32 track = Lerp(off_col, kAccent, t);
    dl->AddRectFilled(a, b, ImGui::GetColorU32(track), h * 0.5f);
    dl->AddRect(a, b, ImGui::GetColorU32(Lerp(kBorderHi, kAccentRing, t)), h * 0.5f, 0, 1.0f);
    float knob_r = h * 0.5f - 3.0f;
    float kx = a.x + h * 0.5f + (w - h) * t;
    ImVec2 kc(kx, (a.y + b.y) * 0.5f);
    dl->AddCircleFilled(ImVec2(kc.x, kc.y + 1.0f), knob_r, ImGui::GetColorU32(IM_COL32(0, 0, 0, 55)), 20);
    dl->AddCircleFilled(kc, knob_r, ImGui::GetColorU32(IM_COL32(252, 253, 255, 255)), 20);
    if (hovered && tooltip) ImGui::SetTooltip("%s", tooltip);
    return clicked;
}

// Botón principal/neutro tipo píldora con icono (estilo relleno con contraste automático)
enum class ButtonKind { Primary, Secondary, Ghost, Success };

inline bool Button(const char* id, IconFn icon, const char* label, ImVec2 size = ImVec2(0, 0),
                   ButtonKind kind = ButtonKind::Secondary, bool enabled = true) {
    FontScope fs(fonts().semibold, kFontSmall + 1.0f);
    const float icon_sz = 15.0f;
    bool has_label = label && *label && label[0] != '#';
    const float gap = (icon && has_label) ? 8.0f : 0.0f;
    ImVec2 tsz = has_label ? ImGui::CalcTextSize(label, nullptr, true) : ImVec2(0, 0);
    float content_w = (icon ? icon_sz : 0.0f) + gap + tsz.x;
    float w = size.x > 0.0f ? size.x : content_w + 34.0f;
    float h = size.y > 0.0f ? size.y : kControlH;

    ImGui::PushID(id);
    if (!enabled) ImGui::BeginDisabled();
    bool clicked = ImGui::InvisibleButton("##btn", ImVec2(w, h));
    if (!enabled) ImGui::EndDisabled();
    bool hovered = ImGui::IsItemHovered() && enabled;
    bool held = ImGui::IsItemActive();
    float t_hov = Animate(ImGui::GetID("##bh"), hovered ? 1.0f : 0.0f, 18.0f);
    ImGui::PopID();

    ImU32 bg_n, bg_h, bg_d, fg, border;
    switch (kind) {
        case ButtonKind::Primary:
            bg_n = kAccent; bg_h = kAccentHover; bg_d = kAccentDown; fg = kAccentText; border = 0; break;
        case ButtonKind::Success:
            bg_n = IM_COL32(34, 160, 94, 255); bg_h = IM_COL32(44, 182, 110, 255); bg_d = IM_COL32(28, 140, 82, 255);
            fg = IM_COL32(255, 255, 255, 255); border = 0; break;
        case ButtonKind::Ghost:
            bg_n = IM_COL32(0, 0, 0, 0); bg_h = kSurface3; bg_d = kSurface2; fg = kTextMuted; border = 0; break;
        case ButtonKind::Secondary:
        default:
            bg_n = kSurface2; bg_h = kSurface3; bg_d = kSurface2; fg = kText; border = kBorder; break;
    }

    ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float r = h * 0.5f;
    ImU32 bg = held ? bg_d : Lerp(bg_n, bg_h, t_hov);
    if (!enabled) { bg = Lerp(bg, kSurface, 0.55f); fg = kTextSubtle; }
    if ((bg >> IM_COL32_A_SHIFT) & 0xFF) dl->AddRectFilled(a, b, ImGui::GetColorU32(bg), r);
    if (border) dl->AddRect(a, b, ImGui::GetColorU32(hovered ? kBorderHi : border), r);
    if (kind == ButtonKind::Ghost && hovered) fg = kText;

    float x = std::round(a.x + (w - content_w) * 0.5f);
    float cy = std::round((a.y + b.y) * 0.5f) + (held ? 1.0f : 0.0f);
    if (icon) {
        icon(dl, ImVec2(x + icon_sz * 0.5f, cy), icon_sz, ImGui::GetColorU32(fg));
        x += icon_sz + gap;
    }
    if (has_label) dl->AddText(ImVec2(x, std::round(cy - tsz.y * 0.5f)), ImGui::GetColorU32(fg), label, ImGui::FindRenderedTextEnd(label));
    return clicked;
}

// Panel/tarjeta con fondo de superficie y borde sutil (dibuja sobre un rect dado)
inline void DrawPanel(ImDrawList* dl, ImVec2 a, ImVec2 b, float radius = kRadius, ImU32 fill = kSurface) {
    dl->AddRectFilled(a, b, ImGui::GetColorU32(fill), radius);
    dl->AddRect(a, b, ImGui::GetColorU32(kBorder), radius);
}

} // namespace wallpaper::theme
