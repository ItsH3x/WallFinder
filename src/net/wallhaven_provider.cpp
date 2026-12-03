#include "net/wallhaven_provider.hpp"

#include <algorithm>
#include <iostream>
#include <thread>
#include <unordered_set>

#include "core/color_math.hpp"

namespace wallpaper {

WallhavenProvider::WallhavenProvider(std::shared_ptr<HttpClient> http_client)
    : http_client_(std::move(http_client)) {
    if (!http_client_) {
        http_client_ = std::make_shared<HttpClient>();
    }
}

std::string WallhavenProvider::resolution_to_param(ResolutionFilter filter, const std::string& custom_resolution) {
    switch (filter) {
        case ResolutionFilter::FHD_1080P:
            return "1920x1080";
        case ResolutionFilter::QHD_1440P:
            return "2560x1440";
        case ResolutionFilter::UHD_4K:
            return "3840x2160";
        case ResolutionFilter::ULTRAWIDE_21_9:
            return "2560x1080,3440x1440";
        case ResolutionFilter::CUSTOM:
            return custom_resolution;
        case ResolutionFilter::ANY:
        default:
            return "";
    }
}

std::string WallhavenProvider::build_search_url(const SearchQuery& query) const {
    std::string url = std::string(API_BASE_URL) + "/search";
    std::vector<std::string> params;

    std::string q_str = query.keywords;
    if (!query.file_type.empty() && q_str.find("type:") == std::string::npos) {
        std::string type_tok = "type:" + query.file_type;
        q_str = q_str.empty() ? type_tok : (q_str + " " + type_tok);
    }

    std::string api_color = query.color;
    if (api_color.empty() && !query.palette_colors.empty()) {
        api_color = color::pick_best_api_color(query.palette_colors);
    }
    if (!api_color.empty()) {
        params.push_back("colors=" + HttpClient::url_encode(api_color));
    }

    if (!q_str.empty()) {
        params.push_back("q=" + HttpClient::url_encode(q_str));
    }
    if (!query.categories.empty()) {
        params.push_back("categories=" + HttpClient::url_encode(query.categories));
    }
    if (!query.purity.empty()) {
        params.push_back("purity=" + HttpClient::url_encode(query.purity));
    }
    if (query.hide_ai_art) {
        params.push_back("ai_art_filter=1");
    }
    if (!api_key_.empty()) {
        params.push_back("apikey=" + HttpClient::url_encode(api_key_));
    }

    if (!query.sorting.empty()) {
        params.push_back("sorting=" + HttpClient::url_encode(query.sorting));
    }
    if (query.order == "asc") {
        params.push_back("order=asc");
    }
    if (query.sorting == "toplist") {
        std::string tr = query.top_range.empty() ? "1y" : query.top_range;
        params.push_back("topRange=" + HttpClient::url_encode(tr));
    }
    if (query.sorting == "random" && !query.random_seed.empty()) {
        params.push_back("seed=" + HttpClient::url_encode(query.random_seed));
    }

    std::string effective_ratio = query.ratio;
    if (query.resolution != ResolutionFilter::ANY) {
        if (query.resolution_at_least) {
            std::string min_res;
            if (query.resolution == ResolutionFilter::ULTRAWIDE_21_9) {
                min_res = "2560x1080";
                if (effective_ratio.empty()) effective_ratio = "21x9";
            } else {
                min_res = resolution_to_param(query.resolution, query.custom_resolution);
                auto comma = min_res.find(',');
                if (comma != std::string::npos) {
                    min_res = min_res.substr(0, comma);
                }
            }
            if (!min_res.empty()) {
                params.push_back("atleast=" + HttpClient::url_encode(min_res));
            }
        } else {
            std::string res_str = resolution_to_param(query.resolution, query.custom_resolution);
            if (!res_str.empty()) {
                params.push_back("resolutions=" + HttpClient::url_encode(res_str));
            }
        }
    }

    if (!effective_ratio.empty()) {
        params.push_back("ratios=" + HttpClient::url_encode(effective_ratio));
    }

    if (query.page > 0) {
        params.push_back("page=" + std::to_string(query.page));
    }

    for (size_t i = 0; i < params.size(); ++i) {
        url += (i == 0 ? "?" : "&") + params[i];
    }

    return url;
}

std::string WallhavenProvider::build_details_url(const std::string& id) const {
    std::string url = std::string(API_BASE_URL) + "/w/" + HttpClient::url_encode(id);
    if (!api_key_.empty()) {
        url += "?apikey=" + HttpClient::url_encode(api_key_);
    }
    return url;
}

WallpaperItem WallhavenProvider::parse_single_item(const nlohmann::json& item_json) const {
    WallpaperItem item;
    item.id = item_json.value("id", "");
    item.full_url = item_json.value("path", "");
    item.aspect_ratio = item_json.value("ratio", "");
    item.file_size = item_json.value("file_size", static_cast<uint64_t>(0));
    item.file_type = item_json.value("file_type", "");
    item.original_source_url = item_json.value("source", "");
    item.web_url = item_json.value("short_url", item_json.value("url", ""));
    if (item.web_url.empty() && !item.id.empty()) {
        item.web_url = "https://wallhaven.cc/w/" + item.id;
    }
    item.views = item_json.value("views", 0);
    item.favorites_count = item_json.value("favorites", 0);
    item.source = "wallhaven";

    if (item_json.contains("uploader") && item_json["uploader"].is_object()) {
        const auto& up = item_json["uploader"];
        if (up.contains("username") && up["username"].is_string()) {
            item.uploader = up["username"].get<std::string>();
        }
    }

    if (item_json.contains("thumbs") && item_json["thumbs"].is_object()) {
        const auto& thumbs = item_json["thumbs"];
        if (thumbs.contains("large") && thumbs["large"].is_string() && !thumbs["large"].get<std::string>().empty()) {
            item.preview_url = thumbs["large"].get<std::string>();
        } else if (thumbs.contains("small") && thumbs["small"].is_string() && !thumbs["small"].get<std::string>().empty()) {
            item.preview_url = thumbs["small"].get<std::string>();
        } else if (thumbs.contains("original") && thumbs["original"].is_string()) {
            item.preview_url = thumbs["original"].get<std::string>();
        }
    }

    item.width = item_json.value("dimension_x", 0);
    item.height = item_json.value("dimension_y", 0);
    if (item.width == 0 || item.height == 0) {
        std::string res_str = item_json.value("resolution", "");
        auto x_pos = res_str.find('x');
        if (x_pos != std::string::npos) {
            try {
                item.width = std::stoi(res_str.substr(0, x_pos));
                item.height = std::stoi(res_str.substr(x_pos + 1));
            } catch (...) {
            }
        }
    }

    if (item_json.contains("tags") && item_json["tags"].is_array()) {
        for (const auto& tag_val : item_json["tags"]) {
            if (tag_val.is_object() && tag_val.contains("name") && tag_val["name"].is_string()) {
                item.tags.push_back(tag_val["name"].get<std::string>());
            } else if (tag_val.is_string()) {
                item.tags.push_back(tag_val.get<std::string>());
            }
        }
    }

    if (item_json.contains("colors") && item_json["colors"].is_array()) {
        for (const auto& c_val : item_json["colors"]) {
            if (c_val.is_string()) {
                item.colors.push_back(c_val.get<std::string>());
            }
        }
    }

    item.populate_display_labels();
    return item;
}

std::vector<WallpaperItem> WallhavenProvider::parse_search_json(const std::string& json_str) const {
    std::vector<WallpaperItem> results;
    try {
        auto j = nlohmann::json::parse(json_str);
        if (j.contains("data") && j["data"].is_array()) {
            results.reserve(j["data"].size());
            for (const auto& item_json : j["data"]) {
                if (item_json.is_object()) {
                    results.push_back(parse_single_item(item_json));
                }
            }
        }
    } catch (const nlohmann::json::exception&) {
    }
    return results;
}

std::optional<WallpaperItem> WallhavenProvider::parse_details_json(const std::string& json_str) const {
    try {
        auto j = nlohmann::json::parse(json_str);
        if (j.contains("data") && j["data"].is_object()) {
            return parse_single_item(j["data"]);
        }
    } catch (const nlohmann::json::exception&) {
    }
    return std::nullopt;
}

bool WallhavenProvider::needs_local_color_filter(const SearchQuery& query) {
    bool is_dual = query.combine_colors && !query.color.empty() && !query.color_secondary.empty();
    bool is_multi_pal = (query.palette_colors.size() >= 2);
    bool has_excl = !query.excluded_colors.empty();
    bool is_temp = (query.color_temperature == "warm" ||
                    query.color_temperature == "cool" ||
                    query.color_temperature == "mono" ||
                    query.color_temperature == "neutral");
    bool is_lum = (query.luminance == "dark" || query.luminance == "bright");
    return is_dual || is_multi_pal || has_excl || is_temp || is_lum;
}

std::vector<WallpaperItem> WallhavenProvider::apply_color_filters(std::vector<WallpaperItem> items, const SearchQuery& query) {
    if (items.empty()) return items;

    const bool has_multi_pal = (query.palette_colors.size() >= 2);
    const bool dual = !has_multi_pal && query.combine_colors && !query.color.empty() && !query.color_secondary.empty();
    const bool has_excl = !query.excluded_colors.empty();
    const bool has_lum = (query.luminance == "dark" || query.luminance == "bright");
    const bool has_mono = (query.color_temperature == "mono" || query.color_temperature == "neutral");
    const bool has_temp = (query.color_temperature == "warm" || query.color_temperature == "cool");

    // 0. Excluir colores marcados como "Evitar" en cualquier combinación de filtros
    if (has_excl) {
        std::vector<WallpaperItem> clean;
        clean.reserve(items.size());
        for (auto& it : items) {
            if (!color::contains_excluded_color(it.colors, query.excluded_colors)) {
                clean.push_back(std::move(it));
            }
        }
        items = std::move(clean);
        if (items.empty()) return items;
    }

    // 1. Filtrar por luminosidad perceptual (Oscuros/OLED o Claros) si está activo
    if (has_lum) {
        color::Luminance want_lum = (query.luminance == "dark") ? color::Luminance::DarkOled : color::Luminance::Bright;
        std::vector<WallpaperItem> lum_kept;
        lum_kept.reserve(items.size());
        for (auto& it : items) {
            if (color::matches_luminance(it.colors, want_lum)) {
                lum_kept.push_back(std::move(it));
            }
        }
        items = std::move(lum_kept);
        if (items.empty()) return items;
    }

    // 2A. Modo Paleta Multi-Color (2 a 5 colores) con precisión CIEDE2000 (Precisa o Armónica)
    if (has_multi_pal) {
        struct Scored {
            WallpaperItem item;
            float score;
        };
        std::vector<Scored> kept;
        kept.reserve(items.size());

        const auto mode = query.palette_strict
            ? color::PaletteMatchMode::StrictAll
            : color::PaletteMatchMode::Harmonic;

        for (auto& it : items) {
            auto res = color::evaluate_palette(it.colors, query.palette_colors, query.excluded_colors, mode);
            if (res.accepted) {
                kept.push_back(Scored{std::move(it), res.score});
            }
        }

        std::stable_sort(kept.begin(), kept.end(), [](const Scored& a, const Scored& b) {
            return a.score < b.score;
        });

        std::vector<WallpaperItem> out;
        out.reserve(kept.size());
        for (auto& k : kept) out.push_back(std::move(k.item));
        return out;
    }

    // 2B. Modo Bicolor clásico (compatibilidad directa con query.color + color_secondary)
    if (dual) {
        struct Scored {
            WallpaperItem item;
            float score;
        };
        std::vector<Scored> kept;
        kept.reserve(items.size());

        auto s_rgb = color::parse_hex(query.color_secondary);
        for (auto& it : items) {
            auto strict_res = color::evaluate_dual(it.colors, query.color, query.color_secondary);
            if (strict_res.accepted) {
                kept.push_back(Scored{std::move(it), strict_res.score});
                continue;
            }
            // Si la API ya garantizó el Color 1 pero como matiz vecino, verificar acento secundario limpio
            if (s_rgb) {
                color::Lab target_sec = color::to_lab(*s_rgb);
                auto pal = color::palette_to_lab(it.colors);
                bool found_accent = false;
                float best_de = 1e9f;
                for (size_t idx = 1; idx < pal.size(); ++idx) {
                    if (color::is_color_match(target_sec, pal[idx])) {
                        found_accent = true;
                        best_de = std::min(best_de, color::delta_e(target_sec, pal[idx]));
                    }
                }
                if (found_accent) {
                    auto p_rgb = color::parse_hex(query.color);
                    int foreign = p_rgb ? color::count_foreign(pal, 1, {color::to_lab(*p_rgb), target_sec}) : 0;
                    if (foreign < 2) {
                        kept.push_back(Scored{std::move(it), 35.0f + best_de + static_cast<float>(foreign) * 10.0f});
                    }
                }
            }
        }

        std::stable_sort(kept.begin(), kept.end(), [](const Scored& a, const Scored& b) {
            return a.score < b.score;
        });

        std::vector<WallpaperItem> out;
        out.reserve(kept.size());
        for (auto& k : kept) out.push_back(std::move(k.item));
        return out;
    }

    // 3. Monocromo estricto (escala de grises real sin tintes infiltrados)
    if (has_mono) {
        std::vector<WallpaperItem> out;
        out.reserve(items.size());
        for (auto& it : items) {
            if (color::is_strict_monochrome(it.colors)) {
                out.push_back(std::move(it));
            }
        }
        return out;
    }

    // 4. Temperatura cromática (Cálidos / Fríos)
    if (has_temp) {
        color::Temperature want = (query.color_temperature == "warm")
            ? color::Temperature::Warm
            : color::Temperature::Cool;
        std::vector<WallpaperItem> out;
        out.reserve(items.size());
        for (auto& it : items) {
            if (color::matches_temperature(it.colors, want)) {
                out.push_back(std::move(it));
            }
        }
        return out;
    }

    // 5. Monocolor: no descartar ítems devueltos por Wallhaven (red de seguridad), pero reordenar
    // por fidelidad perceptual CIEDE2000 cuando la consulta no exige orden cronológico/popularidad estricto
    std::string single_hex = !query.palette_colors.empty() ? query.palette_colors.front() : query.color;
    if (!single_hex.empty() && (query.sorting.empty() || query.sorting == "relevance" || query.sorting == "toplist")) {
        struct Ranked {
            WallpaperItem item;
            float score;
        };
        std::vector<Ranked> ranked;
        ranked.reserve(items.size());
        for (auto& it : items) {
            auto res = color::evaluate_single(it.colors, single_hex);
            ranked.push_back(Ranked{std::move(it), res.accepted ? res.score : 1e6f});
        }
        std::stable_sort(ranked.begin(), ranked.end(), [](const Ranked& a, const Ranked& b) {
            return a.score < b.score;
        });
        std::vector<WallpaperItem> out;
        out.reserve(ranked.size());
        for (auto& r : ranked) out.push_back(std::move(r.item));
        return out;
    }

    return items;
}

HttpResponse WallhavenProvider::get_throttled(const std::string& url, CancelPredicate is_cancelled) {
    if (is_cancelled && is_cancelled()) {
        HttpResponse cancelled_resp;
        cancelled_resp.error = "Búsqueda cancelada";
        return cancelled_resp;
    }

    auto now = std::chrono::steady_clock::now();
    {
        std::lock_guard<std::mutex> lock(rate_limit_mutex_);
        if (now < rate_limited_until_) {
            HttpResponse resp;
            resp.status_code = 429;
            resp.error = "Límite de peticiones de Wallhaven activo. Espera unos segundos.";
            resp.success = false;
            return resp;
        }
    }

    long sleep_ms = 0;
    {
        std::lock_guard<std::mutex> lock(rate_limit_mutex_);
        auto cur = std::chrono::steady_clock::now();
        auto min_next = last_request_time_ + std::chrono::milliseconds(250);
        if (cur < min_next) {
            sleep_ms = std::chrono::duration_cast<std::chrono::milliseconds>(min_next - cur).count();
            last_request_time_ = min_next;
        } else {
            last_request_time_ = cur;
        }
    }
    if (sleep_ms > 0) {
        for (long s = 0; s < sleep_ms; s += 25) {
            if (is_cancelled && is_cancelled()) {
                HttpResponse cancelled_resp;
                cancelled_resp.error = "Búsqueda cancelada";
                return cancelled_resp;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(std::min(25L, sleep_ms - s)));
        }
    }

    if (is_cancelled && is_cancelled()) {
        HttpResponse cancelled_resp;
        cancelled_resp.error = "Búsqueda cancelada";
        return cancelled_resp;
    }

    HttpResponse resp = http_client_->get(url, {}, is_cancelled);

    {
        std::lock_guard<std::mutex> lock(rate_limit_mutex_);
        last_request_time_ = std::chrono::steady_clock::now();
        if (resp.status_code == 429) {
            rate_limited_until_ = last_request_time_ + std::chrono::seconds(15);
        }
    }

    return resp;
}

SearchPage WallhavenProvider::search_page(const SearchQuery& query, CancelPredicate is_cancelled) {
    SearchPage result;
    result.random_seed = query.random_seed;

    if (is_cancelled && is_cancelled()) {
        result.has_more = false;
        return result;
    }

    SearchQuery api_query = query;
    if (!query.palette_colors.empty()) {
        api_query.color = color::pick_best_api_color(query.palette_colors);
    }
    api_query.combine_colors = false;
    api_query.color_secondary.clear();
    api_query.palette_colors.clear();
    api_query.excluded_colors.clear();

    const bool strict = needs_local_color_filter(query);
    const bool deep_multi = (query.palette_colors.size() >= 3);
    const int max_api_pages = deep_multi ? 5 : (strict ? 3 : 1);
    const size_t min_results = deep_multi ? 10 : (strict ? 12 : 1);
    constexpr size_t kApiPageSize = 24;

    int page = std::max(1, query.page);
    int fetched = 0;
    int last_page = 0;
    size_t raw_count = 0;
    result.has_more = true;

    while (fetched < max_api_pages) {
        if (is_cancelled && is_cancelled()) {
            result.has_more = false;
            break;
        }

        api_query.page = page;
        api_query.random_seed = result.random_seed;
        HttpResponse resp = get_throttled(build_search_url(api_query), is_cancelled);

        if (is_cancelled && is_cancelled()) {
            result.has_more = false;
            break;
        }

        if (resp.status_code == 429) {
            result.http_status = 429;
            result.error_message = "Límite de peticiones de Wallhaven (429). Espera unos segundos.";
            result.has_more = false;
            break;
        }

        if (!resp.success || resp.body.empty()) {
            result.http_status = resp.status_code;
            result.error_message = resp.error;
            result.has_more = !result.items.empty();
            break;
        }

        std::vector<WallpaperItem> raw;
        try {
            auto j = nlohmann::json::parse(resp.body);
            if (j.contains("data") && j["data"].is_array()) {
                raw.reserve(j["data"].size());
                for (const auto& item_json : j["data"]) {
                    if (item_json.is_object()) {
                        raw.push_back(parse_single_item(item_json));
                    }
                }
            }
            if (j.contains("meta") && j["meta"].is_object()) {
                const auto& meta = j["meta"];
                last_page = meta.value("last_page", 0);
                if (meta.contains("seed") && meta["seed"].is_string()) {
                    std::string s = meta["seed"].get<std::string>();
                    if (!s.empty()) {
                        result.random_seed = s;
                    }
                }
            }
        } catch (...) {
        }

        ++page;
        ++fetched;
        raw_count = raw.size();

        auto filtered = apply_color_filters(std::move(raw), query);
        for (auto& it : filtered) result.items.push_back(std::move(it));

        if (raw_count < kApiPageSize || (last_page > 0 && page > last_page)) {
            result.has_more = false;
            break;
        }
        if (result.items.size() >= min_results) {
            result.has_more = (last_page == 0 || page <= last_page);
            break;
        }
    }

    if (last_page > 0) {
        result.has_more = (page <= last_page) && (raw_count >= kApiPageSize);
    } else if (raw_count < kApiPageSize && fetched > 0) {
        result.has_more = false;
    }

    result.next_page = page;
    return result;
}

std::vector<WallpaperItem> WallhavenProvider::search(const SearchQuery& query) {
    return search_page(query).items;
}

std::optional<WallpaperItem> WallhavenProvider::get_details(const std::string& id) {
    return get_details(id, nullptr);
}

std::optional<WallpaperItem> WallhavenProvider::get_details(const std::string& id, CancelPredicate is_cancelled) {
    if (id.empty()) {
        return std::nullopt;
    }
    if (is_cancelled && is_cancelled()) {
        return std::nullopt;
    }
    std::string url = build_details_url(id);
    HttpResponse resp = get_throttled(url, std::move(is_cancelled));
    if (!resp.success || resp.body.empty()) {
        return std::nullopt;
    }
    return parse_details_json(resp.body);
}

} // namespace wallpaper
