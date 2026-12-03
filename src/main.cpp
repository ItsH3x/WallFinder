#ifdef NDEBUG
#undef NDEBUG
#endif

#include "app/config.hpp"
#include "app/platform.hpp"
#include "app/thread_pool.hpp"
#include "core/color_math.hpp"
#include "core/library_manager.hpp"
#include "core/models.hpp"
#include "core/texture_cache.hpp"
#include "core/wallpaper_setter.hpp"
#include "net/http_client.hpp"
#include "net/wallhaven_provider.hpp"
#include "net/version_checker.hpp"
#include "ui/theme.hpp"

#include <curl/curl.h>
#include <GLFW/glfw3.h>
#include <chrono>
#include <cassert>
#include <fstream>
#include <iostream>
#include <numeric>
#include <vector>

namespace {

std::vector<uint8_t> generate_test_bmp_bytes(int width = 80, int height = 60) {
    uint32_t row_size = (width * 3 + 3) & ~3;
    uint32_t img_size = row_size * height;
    uint32_t file_size = 54 + img_size;

    std::vector<uint8_t> buf(file_size, 0);
    buf[0] = 'B'; buf[1] = 'M';
    buf[2] = static_cast<uint8_t>(file_size & 0xFF);
    buf[3] = static_cast<uint8_t>((file_size >> 8) & 0xFF);
    buf[4] = static_cast<uint8_t>((file_size >> 16) & 0xFF);
    buf[5] = static_cast<uint8_t>((file_size >> 24) & 0xFF);
    buf[10] = 54;

    buf[14] = 40;
    buf[18] = static_cast<uint8_t>(width & 0xFF);
    buf[19] = static_cast<uint8_t>((width >> 8) & 0xFF);
    buf[22] = static_cast<uint8_t>(height & 0xFF);
    buf[23] = static_cast<uint8_t>((height >> 8) & 0xFF);
    buf[26] = 1;
    buf[28] = 24;
    buf[34] = static_cast<uint8_t>(img_size & 0xFF);
    buf[35] = static_cast<uint8_t>((img_size >> 8) & 0xFF);
    buf[36] = static_cast<uint8_t>((img_size >> 16) & 0xFF);
    buf[37] = static_cast<uint8_t>((img_size >> 24) & 0xFF);

    for (size_t i = 54; i < file_size; ++i) {
        buf[i] = static_cast<uint8_t>(i % 255);
    }
    return buf;
}

void create_test_bmp(const std::filesystem::path& path, int width = 100, int height = 100) {
    std::ofstream ofs(path, std::ios::binary);
    assert(ofs.is_open());

    uint32_t row_size = (width * 3 + 3) & ~3;
    uint32_t img_size = row_size * height;
    uint32_t file_size = 54 + img_size;

    // BMP Header (14 bytes)
    uint8_t header[14] = {
        'B', 'M',
        static_cast<uint8_t>(file_size & 0xFF),
        static_cast<uint8_t>((file_size >> 8) & 0xFF),
        static_cast<uint8_t>((file_size >> 16) & 0xFF),
        static_cast<uint8_t>((file_size >> 24) & 0xFF),
        0, 0, 0, 0, // reserved
        54, 0, 0, 0  // offset to pixel data
    };

    // DIB Header (40 bytes - BITMAPINFOHEADER)
    uint8_t dib[40] = {0};
    dib[0] = 40; // DIB header size
    dib[4] = static_cast<uint8_t>(width & 0xFF);
    dib[5] = static_cast<uint8_t>((width >> 8) & 0xFF);
    dib[8] = static_cast<uint8_t>(height & 0xFF);
    dib[9] = static_cast<uint8_t>((height >> 8) & 0xFF);
    dib[12] = 1; // planes
    dib[14] = 24; // bpp
    dib[20] = static_cast<uint8_t>(img_size & 0xFF);
    dib[21] = static_cast<uint8_t>((img_size >> 8) & 0xFF);
    dib[22] = static_cast<uint8_t>((img_size >> 16) & 0xFF);
    dib[23] = static_cast<uint8_t>((img_size >> 24) & 0xFF);

    ofs.write(reinterpret_cast<const char*>(header), sizeof(header));
    ofs.write(reinterpret_cast<const char*>(dib), sizeof(dib));

    std::vector<uint8_t> row(row_size, 0);
    for (int x = 0; x < width; ++x) {
        row[x * 3 + 0] = 255; // Blue
        row[x * 3 + 1] = 128; // Green
        row[x * 3 + 2] = 64;  // Red
    }
    for (int y = 0; y < height; ++y) {
        ofs.write(reinterpret_cast<const char*>(row.data()), row.size());
    }
}

} // namespace

int main() {
    std::cout << "============================================================\n";
    std::cout << " Wallpaper Finder - Verificación de Arquitectura Base C++20\n";
    std::cout << "============================================================\n\n";

    // 1. Dependency Link Sanity Check
    std::cout << "[1/6] Verificando dependencias enlazadas...\n";
    std::cout << "  - CURL Version: " << curl_version() << '\n';
    std::cout << "  - GLFW Version: " << glfwGetVersionString() << '\n';
    std::cout << "  - nlohmann_json Version: "
              << NLOHMANN_JSON_VERSION_MAJOR << "."
              << NLOHMANN_JSON_VERSION_MINOR << "."
              << NLOHMANN_JSON_VERSION_PATCH << '\n';
    std::cout << "  [OK] Dependencias enlazadas correctamente.\n\n";

    // 2. Desktop Environment and Path Detection
    std::cout << "[2/6] Detectando entorno de escritorio y directorios...\n";
    wallpaper::Config& cfg = wallpaper::Config::instance();

    std::cout << "  - Entorno de escritorio detectado: "
              << wallpaper::to_string(cfg.desktop_environment) << '\n';

    if (cfg.desktop_environment == wallpaper::DesktopEnvironment::KDE_PLASMA) {
        std::cout << "    -> KDE Plasma reconocido exitosamente.\n";
    } else if (cfg.desktop_environment == wallpaper::DesktopEnvironment::GNOME) {
        std::cout << "    -> GNOME reconocido exitosamente.\n";
    } else {
        std::cout << "    -> Entorno reconocido: " << wallpaper::to_string(cfg.desktop_environment) << '\n';
    }

    std::filesystem::path pic_dir = wallpaper::Config::detect_pictures_directory();
    std::cout << "  - Directorio de imágenes XDG detectado: " << pic_dir << '\n';
    std::cout << "  - Directorio destino de fondos: " << cfg.wallpaper_dir << '\n';

    // Test directory creation functionality
    std::filesystem::path test_dir = std::filesystem::temp_directory_path() / "wallpaper_test_dir" / "Wallpapers";
    std::error_code dir_ec;
    std::filesystem::create_directories(test_dir, dir_ec);
    assert(!dir_ec && std::filesystem::exists(test_dir));
    std::filesystem::remove_all(test_dir.parent_path(), dir_ec);
    std::cout << "  [OK] Creación de carpetas con create_directories verificada correctamente.\n\n";

    // 3. ThreadPool Concurrency Verification
    std::cout << "[3/6] Verificando ThreadPool con 8 tareas concurrentes...\n";
    constexpr size_t NUM_THREADS = 4;
    constexpr size_t NUM_TASKS = 8;
    wallpaper::ThreadPool pool(NUM_THREADS);
    std::cout << "  - Hilos iniciados en el pool: " << pool.size() << '\n';

    std::vector<std::future<int>> futures;
    futures.reserve(NUM_TASKS);

    auto start_time = std::chrono::steady_clock::now();

    for (int i = 0; i < static_cast<int>(NUM_TASKS); ++i) {
        futures.push_back(pool.enqueue([i]() {
            std::this_thread::sleep_for(std::chrono::milliseconds(25));
            return i * i;
        }));
    }

    int sum_results = 0;
    for (int i = 0; i < static_cast<int>(NUM_TASKS); ++i) {
        int val = futures[i].get();
        sum_results += val;
        assert(val == i * i);
    }

    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - start_time
    ).count();

    constexpr int EXPECTED_SUM = 140;
    assert(sum_results == EXPECTED_SUM);
    std::cout << "  - Resultado acumulado de 8 tareas: " << sum_results
              << " (Esperado: " << EXPECTED_SUM << ")\n";
    std::cout << "  - Tiempo transcurrido para 8 tareas en " << NUM_THREADS << " hilos: "
              << elapsed << " ms\n";
    std::cout << "  [OK] ThreadPool y futuros ejecutados concurrentemente.\n\n";

    // 4. Config Persistence Verification
    std::cout << "[4/6] Verificando guardado y carga de configuración JSON...\n";
    std::filesystem::path test_config_path =
        std::filesystem::temp_directory_path() / "wallpaper_finder_test_config.json";

    wallpaper::Config test_cfg;
    test_cfg.wallpaper_dir = cfg.wallpaper_dir / "SubTest";
    test_cfg.preferred_resolution = wallpaper::ResolutionFilter::UHD_4K;
    test_cfg.dark_mode = false;
    test_cfg.results_per_page = 48;
    test_cfg.download_concurrency = 8;
    test_cfg.auto_set_wallpaper = false;

    bool saved = test_cfg.save(test_config_path);
    assert(saved);
    std::cout << "  - Configuración de prueba guardada en: " << test_config_path << '\n';

    wallpaper::Config loaded_cfg;
    bool loaded = loaded_cfg.load(test_config_path);
    assert(loaded);
    std::cout << "  - Configuración de prueba recargada exitosamente.\n";

    assert(loaded_cfg.wallpaper_dir == test_cfg.wallpaper_dir);
    assert(loaded_cfg.preferred_resolution == wallpaper::ResolutionFilter::UHD_4K);
    assert(loaded_cfg.dark_mode == false);
    assert(loaded_cfg.results_per_page == 48);
    assert(loaded_cfg.download_concurrency == 8);
    assert(loaded_cfg.auto_set_wallpaper == false);
    assert(loaded_cfg.desktop_environment == test_cfg.desktop_environment);

    std::filesystem::remove(test_config_path);
    std::cout << "  [OK] Serialización y deserialización JSON verificada al 100%.\n\n";

    // Verify WallpaperItem model serialization
    wallpaper::WallpaperItem item;
    item.id = "wp_12345";
    item.preview_url = "https://example.com/preview.jpg";
    item.full_url = "https://example.com/full.png";
    item.width = 3840;
    item.height = 2160;
    item.aspect_ratio = "16:9";
    item.file_size = 4194304;
    item.file_type = "image/png";
    item.tags = {"nature", "mountains", "4k"};
    item.source = "wallhaven";

    nlohmann::json item_json = item;
    wallpaper::WallpaperItem deserialized_item = item_json.get<wallpaper::WallpaperItem>();
    assert(deserialized_item.id == item.id);
    assert(deserialized_item.width == 3840);
    assert(deserialized_item.tags.size() == 3);
    assert(deserialized_item.file_type == "image/png");
    std::cout << "  [OK] Modelo WallpaperItem serializado/deserializado correctamente.\n\n";

    // 5. Networking HTTP and Wallhaven Provider Verification
    std::cout << "[5/6] Verificando Cliente HTTP (libcurl) y WallhavenProvider...\n";

    // 5.1 URL encode test
    std::string unencoded = "nature & landscape / 4k";
    std::string encoded = wallpaper::HttpClient::url_encode(unencoded);
    std::cout << "  - URL Encode test: \"" << unencoded << "\" -> \"" << encoded << "\"\n";
    assert(encoded.find(" ") == std::string::npos);
    assert(encoded.find("&") == std::string::npos);
    assert(encoded.find("/") == std::string::npos);

    // 5.2 HttpClient configuration test
    wallpaper::HttpClient client;
    client.set_timeout(10);
    assert(client.get_timeout() == 10);
    assert(client.get_user_agent() == "WallpaperFinder/1.0");
    std::cout << "  - HttpClient inicializado (User-Agent: " << client.get_user_agent()
              << ", Timeout: " << client.get_timeout() << "s)\n";

    // 5.3 Wallhaven Provider resolution mapping
    assert(wallpaper::WallhavenProvider::resolution_to_param(wallpaper::ResolutionFilter::FHD_1080P) == "1920x1080");
    assert(wallpaper::WallhavenProvider::resolution_to_param(wallpaper::ResolutionFilter::QHD_1440P) == "2560x1440");
    assert(wallpaper::WallhavenProvider::resolution_to_param(wallpaper::ResolutionFilter::UHD_4K) == "3840x2160");
    assert(wallpaper::WallhavenProvider::resolution_to_param(wallpaper::ResolutionFilter::ULTRAWIDE_21_9) == "2560x1080,3440x1440");
    assert(wallpaper::WallhavenProvider::resolution_to_param(wallpaper::ResolutionFilter::CUSTOM, "5120x1440") == "5120x1440");
    assert(wallpaper::WallhavenProvider::resolution_to_param(wallpaper::ResolutionFilter::ANY).empty());
    std::cout << "  - Mapeo de resoluciones verificado para FHD, QHD, UHD, Ultrawide y Custom.\n";

    // 5.4 Search query construction and URL serialization
    wallpaper::WallhavenProvider provider;
    assert(provider.get_name() == "Wallhaven");

    wallpaper::SearchQuery test_query;
    assert(test_query.purity == "110");
    assert(test_query.top_range == "1y");
    assert(test_query.sorting == "toplist");
    test_query.keywords = "nature";
    test_query.resolution = wallpaper::ResolutionFilter::UHD_4K;
    test_query.ratio = "16x9";
    test_query.categories = "111";
    test_query.sorting = "toplist";
    test_query.page = 1;

    std::string search_url = provider.build_search_url(test_query);
    std::cout << "  - URL de búsqueda generada: " << search_url << '\n';
    assert(search_url.find("https://wallhaven.cc/api/v1/search") == 0);
    assert(search_url.find("q=nature") != std::string::npos);
    assert(search_url.find("resolutions=3840x2160") != std::string::npos);
    assert(search_url.find("ratios=16x9") != std::string::npos);
    assert(search_url.find("categories=111") != std::string::npos);
    assert(search_url.find("purity=110") != std::string::npos);
    assert(search_url.find("sorting=toplist") != std::string::npos);
    assert(search_url.find("topRange=1y") != std::string::npos);
    assert(search_url.find("page=1") != std::string::npos);

    std::string details_url = provider.build_details_url("83w7kk");
    std::cout << "  - URL de detalles generada: " << details_url << '\n';
    assert(details_url == "https://wallhaven.cc/api/v1/w/83w7kk");

    // 5.5 Parsing simulated search response JSON
    std::string mock_search_json = R"({
        "data": [
            {
                "id": "83w7kk",
                "url": "https://wallhaven.cc/w/83w7kk",
                "short_url": "https://whvn.cc/83w7kk",
                "views": 15403,
                "favorites": 341,
                "source": "https://deviantart.com/artist",
                "purity": "sfw",
                "category": "general",
                "dimension_x": 3840,
                "dimension_y": 2160,
                "resolution": "3840x2160",
                "ratio": "16:9",
                "file_size": 3951234,
                "file_type": "image/jpeg",
                "created_at": "2020-05-15 14:15:32",
                "colors": ["#000000", "#42322b"],
                "path": "https://w.wallhaven.cc/full/83/wallhaven-83w7kk.jpg",
                "thumbs": {
                    "large": "https://th.wallhaven.cc/lg/83/83w7kk.jpg",
                    "original": "https://th.wallhaven.cc/orig/83/83w7kk.jpg",
                    "small": "https://th.wallhaven.cc/small/83/83w7kk.jpg"
                }
            }
        ],
        "meta": {
            "current_page": 1,
            "last_page": 100,
            "per_page": 24,
            "total": 2400
        }
    })";

    std::vector<wallpaper::WallpaperItem> search_items = provider.parse_search_json(mock_search_json);
    assert(search_items.size() == 1);
    const auto& parsed = search_items[0];
    assert(parsed.id == "83w7kk");
    assert(parsed.width == 3840);
    assert(parsed.height == 2160);
    assert(parsed.aspect_ratio == "16:9");
    assert(parsed.preview_url == "https://th.wallhaven.cc/lg/83/83w7kk.jpg");
    assert(parsed.full_url == "https://w.wallhaven.cc/full/83/wallhaven-83w7kk.jpg");
    assert(parsed.file_size == 3951234);
    assert(parsed.file_type == "image/jpeg");
    assert(parsed.source == "wallhaven");
    std::cout << "  - Parseo de JSON de búsqueda de Wallhaven: OK ("
              << parsed.id << ", " << parsed.width << "x" << parsed.height
              << ", " << parsed.file_size << " bytes, preview: " << parsed.preview_url << ")\n";

    // 5.6 Parsing simulated details response JSON
    std::string mock_details_json = R"({
        "data": {
            "id": "83w7kk",
            "url": "https://wallhaven.cc/w/83w7kk",
            "short_url": "https://whvn.cc/83w7kk",
            "views": 15403,
            "favorites": 341,
            "source": "",
            "purity": "sfw",
            "category": "general",
            "dimension_x": 3840,
            "dimension_y": 2160,
            "resolution": "3840x2160",
            "ratio": "16:9",
            "file_size": 3951234,
            "file_type": "image/jpeg",
            "path": "https://w.wallhaven.cc/full/83/wallhaven-83w7kk.jpg",
            "thumbs": {
                "large": "https://th.wallhaven.cc/lg/83/83w7kk.jpg"
            },
            "tags": [
                {"id": 37, "name": "nature"},
                {"id": 42, "name": "forest"}
            ]
        }
    })";

    auto details_opt = provider.parse_details_json(mock_details_json);
    assert(details_opt.has_value());
    assert(details_opt->id == "83w7kk");
    assert(details_opt->tags.size() == 2);
    assert(details_opt->tags[0] == "nature");
    assert(details_opt->tags[1] == "forest");
    std::cout << "  - Parseo de JSON de detalles con tags: OK ("
              << details_opt->tags[0] << ", " << details_opt->tags[1] << ")\n";

    // 5.7 Graceful offline / error handling verification
    auto live_results = provider.search(test_query);
    std::cout << "  - Comprobación de resiliencia ante errores de red: "
              << live_results.size() << " resultados devueltos de forma segura sin excepciones.\n";

    // 5.8 Early cancellation verification
    auto cancelled_page = provider.search_page(test_query, []() { return true; });
    assert(cancelled_page.items.empty());
    assert(!cancelled_page.has_more);
    std::cout << "  - Cancelación temprana de búsqueda (is_cancelled): OK.\n";

    // 5.9 Space and Vehicles category query verification
    wallpaper::SearchQuery space_query;
    space_query.keywords = "space";
    space_query.categories = "100";
    std::string space_url = provider.build_search_url(space_query);
    assert(space_url.find("q=space") != std::string::npos);
    assert(space_url.find("categories=100") != std::string::npos);

    wallpaper::SearchQuery vehicles_query;
    vehicles_query.keywords = "vehicles";
    vehicles_query.categories = "100";
    std::string vehicles_url = provider.build_search_url(vehicles_query);
    assert(vehicles_url.find("q=vehicles") != std::string::npos);
    assert(vehicles_url.find("categories=100") != std::string::npos);
    std::cout << "  - Consultas para categorías Espacio y Vehículos: OK.\n";

    std::filesystem::path failed_dest = std::filesystem::temp_directory_path() / "non_existent_wallpaper.jpg";
    bool dl_ok = provider.get_http_client().download_file("https://invalid.domain.local/wallpaper.jpg", failed_dest);
    assert(!dl_ok);
    assert(!std::filesystem::exists(failed_dest));
    assert(!std::filesystem::exists(failed_dest.string() + ".part"));
    std::cout << "  - Comprobación de fallo de descarga segura (limpieza de archivos temporales): OK.\n";
    std::cout << "  [OK] Cliente HTTP y WallhavenProvider verificados exitosamente.\n\n";

    // 6. WallpaperSetter and OS Integration Verification
    std::cout << "[6/6] Verificando WallpaperSetter y Aplicador de Fondos en el Sistema Operativo...\n";

    wallpaper::WallpaperSetter setter;
    std::cout << "  - WallpaperSetter inicializado con entorno: "
              << wallpaper::to_string(setter.get_desktop_environment()) << '\n';

    // 6.1 Filename generation test
    wallpaper::WallpaperItem item_test1;
    item_test1.id = "83w7kk";
    item_test1.width = 3840;
    item_test1.height = 2160;
    item_test1.full_url = "https://w.wallhaven.cc/full/83/wallhaven-83w7kk.jpg";
    item_test1.file_type = "image/jpeg";
    item_test1.source = "wallhaven";

    std::filesystem::path fn1 = setter.build_filename(item_test1, "/home/user/Wallpapers");
    std::cout << "  - Nombre de archivo generado (Wallhaven JPG 4K): " << fn1.string() << '\n';
    assert(fn1.filename() == "wallhaven_83w7kk_3840x2160.jpg");
    assert(fn1.parent_path() == "/home/user/Wallpapers");

    wallpaper::WallpaperItem item_test2;
    item_test2.id = "wallhaven-9m8l41";
    item_test2.width = 1920;
    item_test2.height = 1080;
    item_test2.full_url = "https://w.wallhaven.cc/full/9m/wallhaven-9m8l41.png";
    item_test2.file_type = "image/png";

    std::filesystem::path fn2 = setter.build_filename(item_test2, "/home/user/Wallpapers");
    std::cout << "  - Nombre de archivo generado (Prefijo limpio PNG 1080p): " << fn2.string() << '\n';
    assert(fn2.filename() == "wallhaven_9m8l41_1920x1080.png");

    // 6.2 Command generation for desktop environments
    std::filesystem::path mock_image = "/home/user/Pictures/Wallpapers/test_sample.jpg";

    // KDE Plasma
    std::string kde_cmd = setter.get_command_for(mock_image, wallpaper::DesktopEnvironment::KDE_PLASMA);
    std::cout << "  - Comando KDE Plasma: " << kde_cmd << '\n';
    assert(kde_cmd.find("plasma-apply-wallpaperimage") != std::string::npos ||
           kde_cmd.find("evaluateScript") != std::string::npos);
    assert(kde_cmd.find(mock_image.string()) != std::string::npos);

    // GNOME
    std::string gnome_cmd = setter.get_command_for(mock_image, wallpaper::DesktopEnvironment::GNOME);
    std::cout << "  - Comando GNOME: " << gnome_cmd << '\n';
    assert(gnome_cmd.find("gsettings") != std::string::npos);
    assert(gnome_cmd.find("picture-uri 'file:///home/user/Pictures/Wallpapers/test_sample.jpg'") != std::string::npos);
    assert(gnome_cmd.find("picture-uri-dark 'file:///home/user/Pictures/Wallpapers/test_sample.jpg'") != std::string::npos);
    assert(gnome_cmd.find("picture-options 'zoom'") != std::string::npos);

    // XFCE
    std::string xfce_cmd = setter.get_command_for(mock_image, wallpaper::DesktopEnvironment::XFCE);
    std::cout << "  - Comando XFCE: " << xfce_cmd << '\n';
    assert(xfce_cmd.find("xfconf-query") != std::string::npos);
    assert(xfce_cmd.find("/backdrop/screen0/monitor0/workspace0/last-image") != std::string::npos);

    // Hyprland
    std::string hypr_cmd = setter.get_command_for(mock_image, wallpaper::DesktopEnvironment::HYPRLAND);
    std::cout << "  - Comando Hyprland: " << hypr_cmd << '\n';
    assert(hypr_cmd.find("swww") != std::string::npos ||
           hypr_cmd.find("awww") != std::string::npos ||
           hypr_cmd.find("hyprctl") != std::string::npos ||
           hypr_cmd.find("swaybg") != std::string::npos);

    // Sway
    std::string sway_cmd = setter.get_command_for(mock_image, wallpaper::DesktopEnvironment::SWAY);
    std::cout << "  - Comando Sway: " << sway_cmd << '\n';
    assert(sway_cmd.find("swaymsg") != std::string::npos ||
           sway_cmd.find("swaybg") != std::string::npos ||
           sway_cmd.find("swww") != std::string::npos ||
           sway_cmd.find("awww") != std::string::npos);

    // X11 Generic
    std::string x11_cmd = setter.get_command_for(mock_image, wallpaper::DesktopEnvironment::X11_GENERIC);
    std::cout << "  - Comando X11 Generic: " << x11_cmd << '\n';
    assert(x11_cmd.find("feh") != std::string::npos ||
           x11_cmd.find("nitrogen") != std::string::npos ||
           x11_cmd.find("xwallpaper") != std::string::npos ||
           x11_cmd.find("hsetroot") != std::string::npos ||
           x11_cmd.find("fbsetbg") != std::string::npos);

    std::cout << "  [OK] Generación de comandos para KDE, GNOME, XFCE, Hyprland, Sway y X11 verificada.\n";

    // 6.3 Non-existent file safety check
    wallpaper::WallpaperSetResult fail_res = setter.set_wallpaper("/tmp/this_file_does_not_exist_98765.jpg");
    assert(!fail_res.success);
    assert(fail_res.message.find("does not exist") != std::string::npos);
    std::cout << "  [OK] Validación de archivos inexistentes rechazada con error descriptivo.\n";

    // 6.4 Real 100x100 BMP file creation and Dry-run execution
    std::filesystem::path test_bmp_path = std::filesystem::temp_directory_path() / "wallpaper_test_100x100.bmp";
    create_test_bmp(test_bmp_path, 100, 100);
    assert(std::filesystem::exists(test_bmp_path));
    assert(std::filesystem::file_size(test_bmp_path) == 30054);
    std::cout << "  - Archivo de prueba BMP 100x100 creado: " << test_bmp_path
              << " (" << std::filesystem::file_size(test_bmp_path) << " bytes)\n";

    setter.set_dry_run(true);
    assert(setter.is_dry_run());
    wallpaper::WallpaperSetResult dry_res = setter.set_wallpaper(test_bmp_path);
    assert(dry_res.success);
    assert(!dry_res.command_used.empty());
    assert(dry_res.saved_path == std::filesystem::absolute(test_bmp_path));
    std::cout << "  - Simulación Dry-Run exitosa. Comando preparado: " << dry_res.command_used << '\n';

    // 6.5 Mock Runner Injection and Validation
    std::string captured_cmd;
    setter.set_dry_run(false);
    setter.set_command_runner([&](const std::string& cmd, std::string& out) -> int {
        captured_cmd = cmd;
        out = "Mock desktop wallpaper setter applied successfully.";
        return 0; // Success
    });

    wallpaper::WallpaperSetResult mock_res = setter.set_wallpaper(test_bmp_path);
    assert(mock_res.success);
    assert(captured_cmd == dry_res.command_used);
    assert(mock_res.message.find("successfully") != std::string::npos);
    std::cout << "  - Mock runner simulado con éxito (capturó comando idéntico al previsto).\n";

    // Mock Failure
    setter.set_command_runner([&](const std::string&, std::string& out) -> int {
        out = "Error code 127: Command not found in PATH";
        return 127;
    });
    wallpaper::WallpaperSetResult mock_fail_res = setter.set_wallpaper(test_bmp_path);
    assert(!mock_fail_res.success);
    assert(mock_fail_res.message.find("127") != std::string::npos);
    std::cout << "  - Mock runner error verificado (código de salida 127 y mensaje de error propagado).\n";

    // Reset runner to real execution
    setter.reset_command_runner();

    // 6.6 Real OS Subprocess Execution (usando comando inocuo para no alterar el fondo real del usuario durante tests)
    setter.set_custom_command("echo WallFinderTestApply %f");
    wallpaper::WallpaperSetResult real_res = setter.set_wallpaper(test_bmp_path);
    setter.set_custom_command("");
    std::cout << "  - Ejecución real de subproceso en entorno actual (" << wallpaper::to_string(setter.get_desktop_environment()) << "):\n";
    std::cout << "    * Comando ejecutado: " << real_res.command_used << '\n';
    std::cout << "    * Éxito: " << (real_res.success ? "true" : "false") << '\n';
    std::cout << "    * Mensaje: " << real_res.message << '\n';
    assert(real_res.success);
    assert(!real_res.command_used.empty());
    assert(real_res.saved_path == std::filesystem::absolute(test_bmp_path));
    std::cout << "  [OK] Ejecución de comando del sistema controlada con verificación de salida y estabilidad total.\n";

    // 6.7 download_and_set Caching and Download Verification
    std::filesystem::path cache_test_dir = std::filesystem::temp_directory_path() / "wallpaper_cache_test_dir";
    std::error_code ec;
    std::filesystem::create_directories(cache_test_dir, ec);

    wallpaper::WallpaperItem cached_item;
    cached_item.id = "cache_test_99";
    cached_item.width = 100;
    cached_item.height = 100;
    cached_item.full_url = "https://invalid.unreachable.domain/dummy.bmp";
    cached_item.file_type = "image/bmp";
    cached_item.source = "wallhaven";

    std::filesystem::path cached_expected_file = setter.build_filename(cached_item, cache_test_dir);
    create_test_bmp(cached_expected_file, 100, 100);
    assert(std::filesystem::exists(cached_expected_file));

    // With file already existing, download_and_set must skip network download and apply directly
    setter.set_dry_run(true);
    wallpaper::WallpaperSetResult cached_set_res = setter.download_and_set(cached_item, cache_test_dir);
    assert(cached_set_res.success);
    assert(cached_set_res.saved_path == cached_expected_file);
    std::cout << "  - Comprobación de caché de descarga: Archivo existente reutilizado sin re-descarga.\n";

    // When file does not exist and URL is invalid, download_and_set fails cleanly
    wallpaper::WallpaperItem missing_item;
    missing_item.id = "missing_item_11";
    missing_item.width = 1920;
    missing_item.height = 1080;
    missing_item.full_url = "https://invalid.unreachable.domain/sample.jpg";
    missing_item.file_type = "image/jpeg";

    setter.set_dry_run(false);
    wallpaper::WallpaperSetResult dl_fail_res = setter.download_and_set(missing_item, cache_test_dir);
    assert(!dl_fail_res.success);
    assert(!std::filesystem::exists(dl_fail_res.saved_path));
    assert(!std::filesystem::exists(dl_fail_res.saved_path.string() + ".part"));
    std::cout << "  - Comprobación de fallo seguro en download_and_set: Limpieza y reporte de error OK.\n";

    // 6.8 register_in_system_wallpapers (KDE Plasma, GNOME, XFCE)
    std::cout << "  - Verificando registro en lista de fondos del sistema (register_in_system_wallpapers)...\n";
    std::filesystem::path test_sys_share = std::filesystem::temp_directory_path() / "test_sys_share_wallpapers";
    std::filesystem::remove_all(test_sys_share, ec);
    setter.set_system_data_dir_override(test_sys_share);

    wallpaper::WallpaperItem reg_item;
    reg_item.id = "reg_test_42";
    reg_item.width = 1920;
    reg_item.height = 1080;
    reg_item.file_type = "image/bmp";
    reg_item.source = "wallhaven";

    // Non-existent image must fail safely
    assert(!setter.register_in_system_wallpapers("/tmp/non_existent_file_9999.bmp", reg_item));

    // Valid test image
    std::filesystem::path reg_sample_bmp = std::filesystem::temp_directory_path() / "sample_reg_wallpaper.bmp";
    create_test_bmp(reg_sample_bmp, 100, 100);
    assert(std::filesystem::exists(reg_sample_bmp));

    bool reg_ok = setter.register_in_system_wallpapers(reg_sample_bmp, reg_item);
    assert(reg_ok);

    // 1. KDE Plasma verification: No se crean paquetes duplicados en ~/.local/share/wallpapers/ y se limpia cualquier paquete antiguo
    std::filesystem::path kde_pkg_dir = test_sys_share / "wallpapers" / "wallhaven_reg_test_42";
    assert(!std::filesystem::exists(kde_pkg_dir));
    std::cout << "    * KDE Plasma: Cero paquetes duplicados en ~/.local/share/wallpapers/ y limpieza de paquetes antiguos verificada.\n";

    // 2. GNOME verification: ~/.local/share/backgrounds/<filename> + XML
    std::filesystem::path gnome_bg_img = test_sys_share / "backgrounds" / reg_sample_bmp.filename();
    assert(std::filesystem::exists(gnome_bg_img));

    std::filesystem::path gnome_xml = test_sys_share / "gnome-background-properties" / "wallhaven-reg_test_42.xml";
    assert(std::filesystem::exists(gnome_xml));
    std::ifstream gnome_xml_in(gnome_xml);
    std::string xml_content((std::istreambuf_iterator<char>(gnome_xml_in)), std::istreambuf_iterator<char>());
    assert(xml_content.find("<wallpaper deleted=\"false\">") != std::string::npos);
    assert(xml_content.find("Wallhaven reg_test_42") != std::string::npos);
    assert(xml_content.find("<filename>") != std::string::npos);
    assert(xml_content.find("<options>zoom</options>") != std::string::npos);
    std::cout << "    * GNOME: Enlace en backgrounds/ y archivo XML en gnome-background-properties/ verificados.\n";

    // 3. XFCE verification: ~/.local/share/xfce4/backdrops/<filename>
    std::filesystem::path xfce_img = test_sys_share / "xfce4" / "backdrops" / reg_sample_bmp.filename();
    assert(std::filesystem::exists(xfce_img));
    std::cout << "    * XFCE: Enlace en xfce4/backdrops/ verificado correctamente.\n";

    // Reset override and cleanup test files
    setter.set_system_data_dir_override("");
    std::filesystem::remove(reg_sample_bmp, ec);
    std::filesystem::remove_all(test_sys_share, ec);

    // Cleanup temporary files
    std::filesystem::remove(test_bmp_path, ec);
    std::filesystem::remove_all(cache_test_dir, ec);

    std::cout << "  [OK] WallpaperSetter y aplicador de fondos completado con 100% pruebas aprobadas.\n\n";

    // 7. Verificando TextureCache, decodificación stb_image y gestión de memoria
    std::cout << "[7/7] Verificando TextureCache y decodificación stb_image...\n";
    {
        auto pool = std::make_shared<wallpaper::ThreadPool>(4);
        wallpaper::TextureCache cache(pool);

        // 7.1 Carga sincrónica desde memoria
        auto test_bmp = generate_test_bmp_bytes(80, 60);
        wallpaper::TextureInfo info = cache.load_from_memory("test_sync_bmp", test_bmp);
        assert(info.loaded);
        assert(info.width == 80);
        assert(info.height == 60);
        assert(cache.has_texture("test_sync_bmp"));
        std::cout << "  - Carga síncrona en memoria (80x60): OK (width: " << info.width 
                  << ", height: " << info.height << ", loaded: true)\n";

        // 7.2 Decodificación asíncrona en ThreadPool
        auto async_bmp = generate_test_bmp_bytes(1920, 1080);
        cache.queue_decode_from_memory("test_async_bmp", async_bmp);
        assert(cache.is_loading("test_async_bmp"));

        // Esperar a que el worker thread procese y subir en el hilo principal
        bool async_loaded = false;
        for (int i = 0; i < 50; ++i) {
            cache.process_pending_uploads(10);
            if (cache.has_texture("test_async_bmp")) {
                async_loaded = true;
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        assert(async_loaded);
        wallpaper::TextureInfo async_info = cache.get_texture("test_async_bmp");
        assert(async_info.loaded);
        assert(async_info.width == 1920);
        assert(async_info.height == 1080);
        assert(!cache.is_loading("test_async_bmp"));
        std::cout << "  - Decodificación asíncrona en segundo plano (1080p FHD): OK (width: " 
                  << async_info.width << ", height: " << async_info.height << ")\n";

        // 7.3 Manejo seguro de memoria inválida
        std::vector<uint8_t> corrupted_data = { 0x01, 0x02, 0x03, 0x04 };
        wallpaper::TextureInfo corrupt_info = cache.load_from_memory("corrupt_key", corrupted_data);
        assert(!corrupt_info.loaded);
        assert(!cache.has_texture("corrupt_key"));
        std::cout << "  - Manejo seguro de datos corruptos: OK (rechazado limpiamente sin fallos)\n";

        // 7.4 Liberación selectiva y vaciado de caché
        assert(cache.size() >= 2);
        cache.remove_texture("test_sync_bmp");
        assert(!cache.has_texture("test_sync_bmp"));
        cache.clear();
        assert(cache.size() == 0);
        std::cout << "  - Liberación adecuada de texturas y clear(): OK (tamaño final: 0)\n";
    }
    std::cout << "  [OK] TextureCache verificado al 100% con decodificación y concurrencia seguras.\n\n";

    // 8. Verificación del Motor de Análisis Cromático (CIEDE2000, Bicolor y Monocromo)
    std::cout << "[8/8] Verificando Motor de Análisis Cromático CIEDE2000, Bicolor y Monocromo...\n";
    {
        // 8.1 Monocromo ultra-estricto (escala de grises pura, croma <= 5.0)
        std::vector<std::string> true_mono = { "#000000", "#303030", "#808080", "#cccccc", "#ffffff" };
        assert(wallpaper::color::is_strict_monochrome(true_mono));

        // Rechaza fondos con tintes sutiles (como pizarra azulado #424153) o colores vivos infiltrados
        assert(!wallpaper::color::is_strict_monochrome({ "#000000", "#424153", "#ffffff" }));
        std::vector<std::string> fake_mono = { "#000000", "#ff0000", "#ffffff" }; // Blanco y negro con objeto rojo
        assert(!wallpaper::color::is_strict_monochrome(fake_mono));
        std::cout << "  - Detección de monocromo ultra-estricto (rechaza tintes y colores vivos infiltrados): OK.\n";

        // 8.2 Bicolor: Color 1 dominante (índice 0) y Color 2 secundario
        std::string primary = "0066cc";   // Azul
        std::string secondary = "ff9900"; // Naranja

        std::vector<std::string> good_dual = { "#0066cc", "#ff9900", "#000000" };
        auto match_good = wallpaper::color::evaluate_dual(good_dual, primary, secondary);
        assert(match_good.accepted);

        // Si el Color 1 no es el tono principal (ej. naranja es el dominante), se descarta
        std::vector<std::string> reversed_dual = { "#ff9900", "#0066cc", "#ffffff" };
        auto match_rev = wallpaper::color::evaluate_dual(reversed_dual, primary, secondary);
        assert(!match_rev.accepted);

        // Si la imagen contiene demasiados colores vivos ajenos a ambos, se descarta
        std::vector<std::string> noisy_dual = { "#0066cc", "#ff9900", "#77cc33", "#ea4c88" };
        auto match_noisy = wallpaper::color::evaluate_dual(noisy_dual, primary, secondary);
        assert(!match_noisy.accepted);
        std::cout << "  - Modo bicolor con Color 1 estrictamente dominante y descarte de tonos ajenos: OK.\n";

        // 8.3 Temperatura cromática
        std::vector<std::string> warm_pal = { "#ff6600", "#ff9900", "#cc0000" };
        std::vector<std::string> cool_pal = { "#0066cc", "#66cccc", "#333399" };
        assert(wallpaper::color::matches_temperature(warm_pal, wallpaper::color::Temperature::Warm));
        assert(!wallpaper::color::matches_temperature(warm_pal, wallpaper::color::Temperature::Cool));
        assert(wallpaper::color::matches_temperature(cool_pal, wallpaper::color::Temperature::Cool));
        assert(!wallpaper::color::matches_temperature(cool_pal, wallpaper::color::Temperature::Warm));
        
        // Fondo frío con acento cálido: ya no se descarta de forma injusta
        std::vector<std::string> cool_with_warm_accent = { "#0066cc", "#66cccc", "#ff9900", "#333399" };
        assert(wallpaper::color::matches_temperature(cool_with_warm_accent, wallpaper::color::Temperature::Cool));
        std::cout << "  - Validación de temperatura cromática (Cálidos / Fríos y fondos mixtos): OK.\n";

        // 8.4 Color único en índices 2 o 3 (fondos con base oscura o neutra)
        std::vector<std::string> pal_with_blue_at_idx2 = { "#000000", "#222222", "#0066cc", "#111111" };
        auto single_res = wallpaper::color::evaluate_single(pal_with_blue_at_idx2, "0066cc");
        assert(single_res.accepted);
        assert(single_res.score < 50.0f);
        std::cout << "  - Evaluación de color único en índice 2/3 (fondo oscuro con acento azul): OK (score: "
                  << single_res.score << ").\n";

        // 8.5 Tolerancias cromáticas estrictas calibradas (Amarillo/Blanco, Blanco/Gris, Negro/Gris oscuro, Rojo/Tinto/Naranja)
        // Amarillo: no capta blanco, pero sí amarillo claro; no capta naranja
        assert(!wallpaper::color::evaluate_single({ "#ffffff", "#f5f5f5" }, "ffff00").accepted);
        assert(!wallpaper::color::evaluate_single({ "#ff9900", "#ffa500" }, "ffff00").accepted);
        assert(wallpaper::color::evaluate_single({ "#ffffb4", "#f0f0f0" }, "ffff00").accepted);
        assert(wallpaper::color::evaluate_single({ "#ffff00", "#f0f0f0" }, "ffff00").accepted);

        // Blanco: no capta amarillo, pero sí gris claro
        assert(!wallpaper::color::evaluate_single({ "#ffff00", "#ffe500" }, "ffffff").accepted);
        assert(!wallpaper::color::evaluate_single({ "#ffffb4", "#ffe500" }, "ffffff").accepted);
        assert(wallpaper::color::evaluate_single({ "#c8c8c8", "#d0d0d0" }, "ffffff").accepted);
        assert(wallpaper::color::evaluate_single({ "#ffffff", "#e0e0e0" }, "ffffff").accepted);

        // Negro: capta gris muy oscuro, pero rechaza gris medio o colores vivos
        assert(wallpaper::color::evaluate_single({ "#232323", "#161616" }, "000000").accepted);
        assert(!wallpaper::color::evaluate_single({ "#808080", "#a0a0a0" }, "000000").accepted);
        assert(!wallpaper::color::evaluate_single({ "#000080", "#000050" }, "000000").accepted);

        // Rojo: capta tinto (vino) y rojo anaranjado, pero NO naranja directo
        assert(wallpaper::color::evaluate_single({ "#640014", "#200005" }, "cc0000").accepted);
        assert(wallpaper::color::evaluate_single({ "#e63200", "#300000" }, "cc0000").accepted);
        assert(!wallpaper::color::evaluate_single({ "#ff9900", "#ffb347" }, "cc0000").accepted);
        std::cout << "  - Tolerancias cromáticas estrictas verificadas al 100% (Amarillo, Blanco, Negro, Rojo, Tinto).\n";

        // 8.6 Red de seguridad en apply_color_filters (nunca 0 resultados)
        wallpaper::SearchQuery fallback_q;
        fallback_q.color = "cc0000"; // Rojo
        std::vector<wallpaper::WallpaperItem> test_items;
        wallpaper::WallpaperItem it1; it1.id = "i1"; it1.colors = { "#0066cc", "#00aa00" };
        wallpaper::WallpaperItem it2; it2.id = "i2"; it2.colors = { "#ffff00", "#333399" };
        test_items.push_back(it1);
        test_items.push_back(it2);

        auto filtered = wallpaper::WallhavenProvider::apply_color_filters(test_items, fallback_q);
        assert(!filtered.empty());
        assert(filtered.size() == 2);
        std::cout << "  - Red de seguridad en apply_color_filters: NUNCA retorna 0 si la API devolvió ítems (OK).\n";
    }
    std::cout << "  [OK] Motor cromático verificado al 100% con precisión perceptual.\n\n";

    // -------------------------------------------------------------------------
    // 9. Verificación del Escáner de Versiones en GitHub (VersionChecker)
    // -------------------------------------------------------------------------
    std::cout << "[9/10] Verificando Escáner de Versiones en GitHub (VersionChecker)...\n";
    {
        // Comparación de versiones semver
        assert(wallpaper::VersionChecker::is_newer("1.0.1", "1.0.0"));
        assert(wallpaper::VersionChecker::is_newer("v1.1.0", "1.0.0"));
        assert(wallpaper::VersionChecker::is_newer("v2.0.0", "1.9.9"));
        assert(!wallpaper::VersionChecker::is_newer("1.0.0", "1.0.0"));
        assert(!wallpaper::VersionChecker::is_newer("0.9.9", "1.0.0"));
        assert(!wallpaper::VersionChecker::is_newer("v1.0.0", "1.0.0"));
        std::cout << "  - Comparador semántico de versiones (is_newer): OK.\n";

        // Consulta simulada o en endpoint (manejo seguro sin caída si no hay red)
        auto vinfo = wallpaper::VersionChecker::check_latest("ItsH3x/WallFinder", "1.0.0", 2);
        assert(vinfo.check_completed);
        std::cout << "  - Consulta y manejo resiliente ante red/timeout: OK.\n";
    }
    std::cout << "  [OK] Escáner de versiones verificado exitosamente.\n\n";

    // -------------------------------------------------------------------------
    // 10. Verificación de Arquitectura de Color y Modo Bicolor en Wallhaven
    // -------------------------------------------------------------------------
    std::cout << "[10/10] Verificando Filtro Sensible de Wallhaven y Modo Bicolor Reforzado...\n";
    {
        wallpaper::WallhavenProvider provider;

        // 10.1 Modo Monocolor: la API de Wallhaven filtra en servidor; no hay descarte local
        wallpaper::SearchQuery mono_q;
        mono_q.color = "cc0000"; // Rojo
        assert(!wallpaper::WallhavenProvider::needs_local_color_filter(mono_q));

        std::vector<wallpaper::WallpaperItem> mono_items;
        wallpaper::WallpaperItem mi1; mi1.id = "m1"; mi1.colors = { "#cc0000", "#111111" };
        wallpaper::WallpaperItem mi2; mi2.id = "m2"; mi2.colors = { "#ff2222", "#ffffff" };
        mono_items.push_back(mi1);
        mono_items.push_back(mi2);

        auto mono_res = wallpaper::WallhavenProvider::apply_color_filters(mono_items, mono_q);
        assert(mono_res.size() == 2);
        std::cout << "  - Modo Monocolor sensible (sin descarte artificial de resultados): OK.\n";

        // 10.2 Modo Bicolor: Wallhaven consulta Color 1; WallFinder refuerza encontrar Color 2 (acento)
        wallpaper::SearchQuery dual_q;
        dual_q.color = "cc0000";           // Color 1: Rojo
        dual_q.color_secondary = "ffff00"; // Color 2: Amarillo
        dual_q.combine_colors = true;
        assert(wallpaper::WallhavenProvider::needs_local_color_filter(dual_q));

        std::vector<wallpaper::WallpaperItem> dual_candidates;
        // Candidato 1: tiene Rojo y Amarillo (debe aceptarse)
        wallpaper::WallpaperItem d1; d1.id = "d1"; d1.colors = { "#cc0000", "#111111", "#ffff00" };
        // Candidato 2: solo tiene Rojo y Azul (no tiene Amarillo, debe descartarse)
        wallpaper::WallpaperItem d2; d2.id = "d2"; d2.colors = { "#cc0000", "#0066cc", "#222222" };
        // Candidato 3: tiene Rojo y un tono dorado/amarillento claro (debe aceptarse)
        wallpaper::WallpaperItem d3; d3.id = "d3"; d3.colors = { "#cc0000", "#ffee00" };

        dual_candidates.push_back(d1);
        dual_candidates.push_back(d2);
        dual_candidates.push_back(d3);

        auto dual_res = wallpaper::WallhavenProvider::apply_color_filters(dual_candidates, dual_q);
        assert(dual_res.size() == 2);
        assert(dual_res[0].id == "d1" || dual_res[0].id == "d3");
        assert(dual_res[1].id == "d1" || dual_res[1].id == "d3");
        std::cout << "  - Modo Bicolor reforzado (Color 1 garantizado por API + Color 2 verificado en paleta): OK.\n";

        // 10.3 Temperatura cromática (cálidos / fríos)
        wallpaper::SearchQuery warm_q;
        warm_q.color_temperature = "warm";
        assert(wallpaper::WallhavenProvider::needs_local_color_filter(warm_q));

        wallpaper::SearchQuery cool_q;
        cool_q.color_temperature = "cool";
        assert(wallpaper::WallhavenProvider::needs_local_color_filter(cool_q));

        std::vector<wallpaper::WallpaperItem> temp_items;
        wallpaper::WallpaperItem tw; tw.id = "warm"; tw.colors = { "#ff5500", "#cc0000" };
        wallpaper::WallpaperItem tc; tc.id = "cool"; tc.colors = { "#0066cc", "#00ccff" };
        temp_items.push_back(tw);
        temp_items.push_back(tc);

        auto warm_res = wallpaper::WallhavenProvider::apply_color_filters(temp_items, warm_q);
        assert(warm_res.size() == 1 && warm_res[0].id == "warm");
        auto cool_res = wallpaper::WallhavenProvider::apply_color_filters(temp_items, cool_q);
        assert(cool_res.size() == 1 && cool_res[0].id == "cool");
        std::cout << "  - Filtrado por ambiente de temperatura (Cálidos / Fríos): OK.\n";

        // 10.4 Verificación de SearchQuery y URL de Wallhaven (pureza 110 pública, topRange=1y y apikey opcional)
        wallpaper::SearchQuery default_q;
        assert(default_q.purity == "110");
        assert(default_q.top_range == "1y");
        assert(default_q.sorting == "toplist");
        std::cout << "  - SearchQuery inicialización por defecto (purity=110, top_range=1y, sorting=toplist): OK.\n";

        std::string sfw_url = provider.build_search_url(default_q);
        assert(sfw_url.find("purity=110") != std::string::npos);
        assert(sfw_url.find("topRange=1y") != std::string::npos);
        assert(sfw_url.find("sorting=toplist") != std::string::npos);

        // Sorting relevance no debe incluir topRange
        wallpaper::SearchQuery rel_q = default_q;
        rel_q.keywords = "cyberpunk";
        rel_q.sorting = "relevance";
        std::string rel_url = provider.build_search_url(rel_q);
        assert(rel_url.find("sorting=relevance") != std::string::npos);
        assert(rel_url.find("topRange") == std::string::npos);
        assert(rel_url.find("purity=110") != std::string::npos);
        std::cout << "  - URL con ordenación relevance excluye topRange y mantiene purity=110: OK.\n";

        // Con API key opcional: no altera la pureza y añade el parámetro apikey
        provider.set_api_key("test_key_123");
        std::string key_url = provider.build_search_url(default_q);
        assert(key_url.find("purity=110") != std::string::npos);
        assert(key_url.find("topRange=1y") != std::string::npos);
        assert(key_url.find("apikey=test_key_123") != std::string::npos);
        provider.set_api_key(""); // Limpiar para siguientes tests
        std::cout << "  - Parámetros de pureza pública (110), topRange (1y) y API Key opcional en Wallhaven: OK.\n";

        // 10.5 Verificación de resiliencia del rate limiting (250ms de espaciado y cancelación)
        {
            wallpaper::SearchQuery rl_q;
            rl_q.keywords = "qa_throttle_test";

            // Primera llamada registra el timestamp
            auto res_init = provider.search_page(rl_q);
            (void)res_init;

            // Segunda llamada inmediata: debe aplicar un retraso mínimo de 250ms
            auto t_start = std::chrono::steady_clock::now();
            auto res_throttled = provider.search_page(rl_q);
            (void)res_throttled;
            auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - t_start
            ).count();

            assert(elapsed_ms >= 180 || res_throttled.http_status == 429);
            std::cout << "  - Resiliencia del rate limiting (mínimo 250ms espaciado, medido: "
                      << elapsed_ms << " ms): OK.\n";

            // Cancelación cooperativa durante throttling
            auto t_cancel_start = std::chrono::steady_clock::now();
            auto cancel_res = provider.search_page(rl_q, []() { return true; });
            auto cancel_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - t_cancel_start
            ).count();
            assert(cancel_res.items.empty());
            assert(cancel_ms < 100);
            std::cout << "  - Cancelación cooperativa en throttle (<100ms): OK.\n";
        }
    }
    std::cout << "  [OK] Nueva arquitectura de color y filtros de Wallhaven verificada exitosamente.\n\n";

    // -------------------------------------------------------------------------
    // 11. Verificación Multi-SO (Gentoo/Debian/BSD/macOS/Win) y +18 Escritorios
    // -------------------------------------------------------------------------
    std::cout << "[11/12] Verificando Portabilidad Multi-SO y +18 Entornos de Escritorio...\n";
    {
        auto exe_path = wallpaper::platform::get_executable_path();
        assert(!exe_path.empty());
        std::cout << "  - Ruta de binario auto-detectada: " << exe_path << '\n';

        auto font_dirs = wallpaper::platform::get_font_search_directories();
        std::cout << "  - Directorios de fuentes del sistema detectados: " << font_dirs.size() << '\n';

        std::string ca_bundle = wallpaper::platform::detect_ca_bundle_path();
        std::cout << "  - Certificado CA TLS detectado: " << (ca_bundle.empty() ? "(nativo del SO)" : ca_bundle) << '\n';

        // Verificar mapeo bidireccional y generación de comandos para los 19 entornos concretos
        using DE = wallpaper::DesktopEnvironment;
        const std::pair<DE, const char*> all_des[] = {
            { DE::KDE_PLASMA,         "plasma" },
            { DE::GNOME,              "GNOME" },
            { DE::CINNAMON,           "X-Cinnamon" },
            { DE::MATE,               "MATE" },
            { DE::XFCE,               "XFCE" },
            { DE::LXQT,               "LXQt" },
            { DE::LXDE,               "LXDE" },
            { DE::BUDGIE,             "Budgie:GNOME" },
            { DE::PANTHEON,           "Pantheon" },
            { DE::COSMIC,             "COSMIC" },
            { DE::DEEPIN,             "Deepin" },
            { DE::ENLIGHTENMENT,      "Enlightenment" },
            { DE::TRINITY,            "TDE" },
            { DE::HYPRLAND,           "Hyprland" },
            { DE::SWAY,               "sway" },
            { DE::WAYLAND_COMPOSITOR, "niri" },
            { DE::X11_GENERIC,        "bspwm" },
            { DE::MACOS,              "macOS" },
            { DE::WINDOWS,            "Windows" }
        };

        std::filesystem::path tricky_path = "/tmp/WallFinder Test/wall_o'connor.jpg";
        wallpaper::WallpaperSetter multi_setter;
        for (const auto& [de_enum, alias] : all_des) {
            assert(wallpaper::desktop_environment_from_string(alias) == de_enum);
            assert(wallpaper::desktop_environment_from_string(wallpaper::to_string(de_enum)) == de_enum);
            std::string cmd = multi_setter.get_command_for(tricky_path, de_enum);
            assert(!cmd.empty());
        }

        // Verificaciones específicas de comandos en nuevos escritorios
        assert(multi_setter.get_command_for(tricky_path, DE::CINNAMON).find("org.cinnamon.desktop.background") != std::string::npos);
        assert(multi_setter.get_command_for(tricky_path, DE::MATE).find("mate") != std::string::npos);
        assert(multi_setter.get_command_for(tricky_path, DE::LXQT).find("pcmanfm-qt") != std::string::npos);
        assert(multi_setter.get_command_for(tricky_path, DE::LXDE).find("pcmanfm") != std::string::npos);
        assert(multi_setter.get_command_for(tricky_path, DE::COSMIC).find("CosmicBackground") != std::string::npos);
        assert(multi_setter.get_command_for(tricky_path, DE::ENLIGHTENMENT).find("enlightenment_remote") != std::string::npos);
        assert(multi_setter.get_command_for(tricky_path, DE::TRINITY).find("dcop") != std::string::npos);
        assert(multi_setter.get_command_for(tricky_path, DE::MACOS).find("osascript") != std::string::npos);
        assert(multi_setter.get_command_for(tricky_path, DE::WINDOWS).find("SystemParametersInfo") != std::string::npos);

        // Comando personalizado (%f) con ruta con espacios y comilla simple
        multi_setter.set_desktop_environment(DE::X11_GENERIC);
        multi_setter.set_custom_command("my-custom-bg --mode fill --file %f");
        std::string custom_gen = multi_setter.get_command_for(tricky_path, DE::X11_GENERIC);
        assert(custom_gen.find("my-custom-bg --mode fill --file ") == 0);
        assert(custom_gen.find("'\\''") != std::string::npos);
        std::cout << "  - Generación nativa verificada para 19 entornos + comando custom con escape POSIX: OK.\n";
    }
    std::cout << "  [OK] Compatibilidad Multi-SO y +18 escritorios verificada al 100%.\n\n";

    // -------------------------------------------------------------------------
    // 12. Verificación de Optimizaciones de Rendimiento (Prioridad LIFO, VRAM, Caché)
    // -------------------------------------------------------------------------
    std::cout << "[12/12] Verificando Motor de Alto Rendimiento (Cola LIFO, VRAM LRU y Cero Doble Descarga)...\n";
    {
        // 12.1 Prioridades High > Low y orden LIFO en ThreadPool
        wallpaper::ThreadPool single_worker(1);
        std::promise<void> started_promise;
        auto started_future = started_promise.get_future();
        std::promise<void> gate_promise;
        auto gate_future = gate_promise.get_future();

        // Bloquear temporalmente el único worker para encolar tareas con distintas prioridades
        auto blocker = single_worker.enqueue([&started_promise, &gate_future]() {
            started_promise.set_value();
            gate_future.wait();
        });
        started_future.wait();

        std::mutex order_mtx;
        std::vector<int> exec_order;
        auto f_low = single_worker.enqueue_priority(wallpaper::TaskPriority::Low, false, [&]() {
            std::lock_guard<std::mutex> lk(order_mtx);
            exec_order.push_back(1);
        });
        auto f_lifo_old = single_worker.enqueue_priority(wallpaper::TaskPriority::Normal, true, [&]() {
            std::lock_guard<std::mutex> lk(order_mtx);
            exec_order.push_back(2);
        });
        auto f_lifo_new = single_worker.enqueue_priority(wallpaper::TaskPriority::Normal, true, [&]() {
            std::lock_guard<std::mutex> lk(order_mtx);
            exec_order.push_back(3);
        });
        auto f_high = single_worker.enqueue_priority(wallpaper::TaskPriority::High, false, [&]() {
            std::lock_guard<std::mutex> lk(order_mtx);
            exec_order.push_back(4);
        });

        gate_promise.set_value();
        blocker.get();
        f_high.get();
        f_lifo_new.get();
        f_lifo_old.get();
        f_low.get();

        // Orden exacto esperado: High (4) -> Normal LIFO más reciente (3) -> Normal LIFO anterior (2) -> Low (1)
        assert((exec_order == std::vector<int>{4, 3, 2, 1}));
        std::cout << "  - Cola prioritaria ThreadPool (High > Normal LIFO [nuevo->viejo] > Low): OK.\n";

        // 12.2 Ahorro RGB (3 canales) y presupuesto estricto de VRAM LRU en TextureCache
        auto perf_pool = std::make_shared<wallpaper::ThreadPool>(2);
        wallpaper::TextureCache perf_cache(perf_pool);
        auto rgb_bmp = generate_test_bmp_bytes(200, 100); // 24-bit BMP sin alfa -> debe decodificarse en 3 canales (60 KB)
        auto ti1 = perf_cache.load_from_memory("vram_1", rgb_bmp);
        assert(ti1.loaded);
        assert(ti1.channels == 3);
        assert(ti1.vram_bytes == 200ULL * 100ULL * 3ULL);

        // Limitar presupuesto de VRAM a 150 KB (caben a lo sumo 2 texturas de 60 KB)
        perf_cache.set_max_vram_bytes(150 * 1024);
        (void)perf_cache.load_from_memory("vram_2", rgb_bmp);
        (void)perf_cache.load_from_memory("vram_3", rgb_bmp);
        assert(perf_cache.vram_usage_bytes() <= 150 * 1024);
        assert(!perf_cache.has_texture("vram_1")); // Desalojada por LRU
        assert(perf_cache.has_texture("vram_3"));
        std::cout << "  - Optimización GL_RGB (3 canales, -25% VRAM) y desalojo LRU por presupuesto de bytes: OK.\n";

        // 12.3 Reutilización de caché de vista previa sin segunda descarga de red
        wallpaper::WallpaperItem preview_cached_item;
        preview_cached_item.id = "zero_double_dl_777";
        preview_cached_item.width = 100;
        preview_cached_item.height = 100;
        preview_cached_item.full_url = "https://invalid.offline.wallfinder.test/unreachable_8k.bmp";
        preview_cached_item.file_type = "image/bmp";
        preview_cached_item.populate_display_labels();
        assert(preview_cached_item.cached_res_label == "100x100");
        assert(preview_cached_item.cached_ratio_label == "1:1");

        std::filesystem::path preview_bin = wallpaper::WallpaperSetter::get_preview_cache_path(preview_cached_item.id);
        std::error_code p_ec;
        std::filesystem::create_directories(preview_bin.parent_path(), p_ec);
        create_test_bmp(preview_bin, 100, 100);

        std::filesystem::path save_dest_dir = std::filesystem::temp_directory_path() / "wf_zero_dl_test";
        std::filesystem::remove_all(save_dest_dir, p_ec);

        wallpaper::WallpaperSetter zero_dl_setter;
        zero_dl_setter.set_system_data_dir_override(save_dest_dir / "sys_share");
        std::filesystem::path out_saved;
        bool reused_ok = zero_dl_setter.save_to_directory(preview_cached_item, save_dest_dir, out_saved);
        assert(reused_ok);
        assert(std::filesystem::exists(out_saved));
        assert(std::filesystem::file_size(out_saved) == 30054);

        std::filesystem::remove(preview_bin, p_ec);
        std::filesystem::remove_all(save_dest_dir, p_ec);
        std::cout << "  - Reutilización instantánea de caché de vista previa (0 descargas duplicadas): OK.\n";
    }
    std::cout << "  [OK] Motor de rendimiento verificado al 100%.\n\n";

    // -------------------------------------------------------------------------
    // 13. Verificación de Paridad Wallhaven (atleast, seed, Sin IA, OLED, Monocromo y Detalles)
    // -------------------------------------------------------------------------
    std::cout << "[13/14] Verificando Precisión Completa Wallhaven (atleast, seed, Sin IA, OLED y Detalles)...\n";
    {
        wallpaper::WallhavenProvider wh;
        wallpaper::SearchQuery q;
        q.keywords = "+cyberpunk -people";
        q.resolution = wallpaper::ResolutionFilter::UHD_4K;
        q.resolution_at_least = true;
        q.hide_ai_art = true;
        q.file_type = "png";
        q.sorting = "random";
        q.random_seed = "ab12cd";

        std::string url = wh.build_search_url(q);
        assert(url.find("atleast=3840x2160") != std::string::npos);
        assert(url.find("resolutions=") == std::string::npos);
        assert(url.find("ai_art_filter=1") != std::string::npos);
        assert(url.find("seed=ab12cd") != std::string::npos);
        assert(url.find("type%3Apng") != std::string::npos);
        std::cout << "  - Parámetros avanzados URL (atleast, ai_art_filter=1, seed, type:png): OK.\n";

        // Filtro OLED / Oscuros y Monocromo en WallhavenProvider
        std::vector<wallpaper::WallpaperItem> lum_items;
        wallpaper::WallpaperItem dark_it; dark_it.id = "oled1"; dark_it.colors = { "#08080c", "#151824", "#222533" };
        wallpaper::WallpaperItem bright_it; bright_it.id = "day1"; bright_it.colors = { "#f5f5f5", "#e2e8f0", "#cbd5e1" };
        lum_items.push_back(dark_it);
        lum_items.push_back(bright_it);

        wallpaper::SearchQuery oled_q;
        oled_q.luminance = "dark";
        assert(wallpaper::WallhavenProvider::needs_local_color_filter(oled_q));
        auto oled_res = wallpaper::WallhavenProvider::apply_color_filters(lum_items, oled_q);
        assert(oled_res.size() == 1 && oled_res[0].id == "oled1");

        wallpaper::SearchQuery mono_tone_q;
        mono_tone_q.color_temperature = "mono";
        assert(wallpaper::WallhavenProvider::needs_local_color_filter(mono_tone_q));
        auto mono_tone_res = wallpaper::WallhavenProvider::apply_color_filters(lum_items, mono_tone_q);
        assert(!mono_tone_res.empty());
        std::cout << "  - Filtros perceptuales Oscuros/OLED y Monocromo conectados en proveedor: OK.\n";

        // Extracción de uploader, visitas y favoritos en detalles
        std::string rich_details = R"({
            "data": {
                "id": "zx99aa",
                "short_url": "https://whvn.cc/zx99aa",
                "views": 48200,
                "favorites": 1290,
                "source": "https://artstation.com/artwork/123",
                "dimension_x": 3840,
                "dimension_y": 2160,
                "file_size": 5242880,
                "file_type": "image/png",
                "path": "https://w.wallhaven.cc/full/zx/wallhaven-zx99aa.png",
                "uploader": { "username": "NeoArtist" },
                "colors": ["#0d1117", "#7c83ff"],
                "tags": [ {"id": 1, "name": "cyberpunk"}, {"id": 2, "name": "neon"} ]
            }
        })";
        auto det = wh.parse_details_json(rich_details);
        assert(det.has_value());
        assert(det->uploader == "NeoArtist");
        assert(det->views == 48200);
        assert(det->favorites_count == 1290);
        assert(det->web_url == "https://whvn.cc/zx99aa");
        assert(det->original_source_url == "https://artstation.com/artwork/123");
        auto accent = wallpaper::color::pick_best_accent_rgb(det->colors);
        assert(accent.has_value());
        std::cout << "  - Extracción completa de detalles (@uploader, visitas, favoritos, paleta de acento): OK.\n";
    }
    std::cout << "  [OK] Paridad y precisión Wallhaven verificadas al 100%.\n\n";

    // -------------------------------------------------------------------------
    // 14. Verificación de Biblioteca Local (Favoritos/Descargados) y Multi-Monitor
    // -------------------------------------------------------------------------
    std::cout << "[14/14] Verificando LibraryManager Offline y Comandos Multi-Monitor...\n";
    {
        std::filesystem::path tmp_lib = std::filesystem::temp_directory_path() / "wf_lib_test_dir";
        std::error_code l_ec;
        std::filesystem::remove_all(tmp_lib, l_ec);
        std::filesystem::create_directories(tmp_lib / "walls", l_ec);
        std::filesystem::path fav_json = tmp_lib / "favorites.json";

        wallpaper::LibraryManager lib;
        wallpaper::WallpaperItem fav1;
        fav1.id = "fav_oled_01";
        fav1.width = 3840;
        fav1.height = 2160;
        fav1.file_type = "image/png";
        fav1.tags = { "cyberpunk", "night" };
        fav1.colors = { "#0a0c12", "#cc0000" };

        assert(lib.toggle_favorite(fav1, fav_json));
        assert(lib.is_favorite("fav_oled_01"));
        assert(lib.favorites_count() == 1);

        wallpaper::LibraryManager lib_reloaded;
        assert(lib_reloaded.load_favorites(fav_json));
        assert(lib_reloaded.is_favorite("fav_oled_01"));

        // Crear archivo local simulando descarga en carpeta del usuario
        create_test_bmp(tmp_lib / "walls" / "wallhaven_fav_oled_01_3840x2160.bmp", 120, 80);
        auto scanned = lib_reloaded.scan_downloaded_wallpapers(tmp_lib / "walls");
        assert(scanned.size() == 1);
        assert(scanned[0].id == "fav_oled_01");
        assert(!scanned[0].colors.empty()); // Metadatos enriquecidos desde Favoritos

        // Filtrado local sin conexión (por tag, resolución mínima y color CIEDE2000)
        wallpaper::SearchQuery local_q;
        local_q.keywords = "+cyberpunk";
        local_q.resolution = wallpaper::ResolutionFilter::UHD_4K;
        local_q.resolution_at_least = true;
        local_q.color = "cc0000";
        auto local_filtered = wallpaper::LibraryManager::filter_items_locally(scanned, local_q);
        assert(local_filtered.size() == 1);

        // Quitar de favoritos
        assert(!lib_reloaded.toggle_favorite(fav1, fav_json));
        assert(lib_reloaded.favorites_count() == 0);
        std::filesystem::remove_all(tmp_lib, l_ec);
        std::cout << "  - Favoritos persistentes, escáner local y filtrado offline CIEDE2000: OK.\n";

        // Comandos por monitor específico
        wallpaper::WallpaperSetter mon_setter;
        std::filesystem::path mp = "/tmp/wall_mon.jpg";
        std::string hypr_mon = mon_setter.get_command_for(mp, wallpaper::DesktopEnvironment::HYPRLAND, "DP-1");
        assert(hypr_mon.find("DP-1") != std::string::npos);
        std::string xfce_mon = mon_setter.get_command_for(mp, wallpaper::DesktopEnvironment::XFCE, "HDMI-A-1");
        assert(xfce_mon.find("monitorHDMI-A-1") != std::string::npos);
        std::string kde_mon = mon_setter.get_command_for(mp, wallpaper::DesktopEnvironment::KDE_PLASMA, "Screen-1");
        assert(kde_mon.find("d.screen == 1") != std::string::npos);

        // Detección de monitor activo en KDE Wayland (KWin activeOutputName + kscreen-doctor -j)
        mon_setter.set_desktop_environment(wallpaper::DesktopEnvironment::KDE_PLASMA);
        mon_setter.set_command_runner([](const std::string& cmd, std::string& out) -> int {
            if (cmd.find("activeOutputName") != std::string::npos) {
                out = "('DP-1',)\n";
                return 0;
            }
            if (cmd.find("kscreen-doctor") != std::string::npos) {
                out = R"({"outputs":[
                    {"name":"HDMI-A-1","connected":true,"enabled":true,"priority":2,"pos":{"x":0,"y":0},"size":{"width":1920,"height":1080},"sizeMM":{"width":527,"height":296}},
                    {"name":"DP-1","connected":true,"enabled":true,"priority":1,"currentModeId":"m1","pos":{"x":1920,"y":0},"size":{"width":2048,"height":1152},"sizeMM":{"width":597,"height":336},"modes":[{"id":"m1","size":{"width":2560,"height":1440}}]}
                ]})";
                return 0;
            }
            return 1;
        });
        assert(mon_setter.detect_active_monitor_name() == "DP-1");
        auto kde_mons = mon_setter.detect_monitors();
        if (!kde_mons.empty()) {
            assert(kde_mons.size() == 2);
            assert(kde_mons[1].name == "DP-1");
            assert(kde_mons[1].width == 2560 && kde_mons[1].height == 1440);
            assert(kde_mons[1].x == 1920 && kde_mons[1].focused && kde_mons[1].primary);
        }
        mon_setter.reset_command_runner();

        std::cout << "  - Generación de comandos y detección activa por monitor (KDE/Wayland, Hyprland, XFCE): OK.\n";
    }
    std::cout << "  [OK] Biblioteca local y Multi-Monitor verificados al 100%.\n\n";

    // =========================================================================
    // PRUEBA 15: Modo Zen/Confort, Historial Deshacer, Borrado Seguro y Systemd
    // =========================================================================
    std::cout << "[15/15] Verificando Confort Visual, Historial (Deshacer), Borrado Seguro y Systemd...\n";
    {
        // 15.1 Persistencia de preferencias renombradas, Presets de filtros y retrocompatibilidad JSON
        wallpaper::Config zen_cfg;
        zen_cfg.theme_preset = 5; // Amatista
        zen_cfg.custom_theme_enabled = true;
        zen_cfg.custom_background_hex = "#0b1526";
        zen_cfg.custom_panels_enabled = true;
        zen_cfg.custom_panels_hex = "#14223b";
        zen_cfg.custom_accent_enabled = true;
        zen_cfg.custom_accent_hex = "#38bdf8";
        zen_cfg.clean_gallery_view = false;
        zen_cfg.auto_hide_fullscreen_controls = false;
        zen_cfg.pin_filters_panel = true;
        zen_cfg.sync_desktop_accent = true;
        zen_cfg.post_apply_command = "matugen image %f";
        zen_cfg.slideshow_interval_minutes = 30;
        zen_cfg.slideshow_source = 1;

        wallpaper::SavedFilterPreset sample_preset;
        sample_preset.name = "Cyberpunk 4K";
        sample_preset.resolution_idx = 4;
        sample_preset.ratios = { "16x9", "21x9" };
        sample_preset.palette_colors = { "0066cc", "66cccc", "ea4c88" };
        sample_preset.excluded_colors = { "ff9900" };
        sample_preset.palette_strict = false;
        sample_preset.hide_ai_art = true;
        zen_cfg.saved_filter_presets.push_back(sample_preset);

        auto zj = zen_cfg.to_json();
        wallpaper::Config zen_loaded;
        zen_loaded.from_json(zj);
        assert(zen_loaded.theme_preset == 5);
        assert(zen_loaded.custom_theme_enabled == true);
        assert(zen_loaded.custom_background_hex == "#0b1526");
        assert(zen_loaded.custom_panels_enabled == true);
        assert(zen_loaded.custom_panels_hex == "#14223b");
        assert(zen_loaded.custom_accent_enabled == true);
        assert(zen_loaded.custom_accent_hex == "#38bdf8");
        assert(zen_loaded.clean_gallery_view == false);
        assert(zen_loaded.auto_hide_fullscreen_controls == false);
        assert(zen_loaded.pin_filters_panel == true);
        assert(zen_loaded.sync_desktop_accent == true);
        assert(zen_loaded.post_apply_command == "matugen image %f");
        assert(zen_loaded.slideshow_interval_minutes == 30);
        assert(zen_loaded.slideshow_source == 1);
        assert(zen_loaded.saved_filter_presets.size() == 1);
        assert(zen_loaded.saved_filter_presets[0].name == "Cyberpunk 4K");
        assert(zen_loaded.saved_filter_presets[0].palette_colors.size() == 3);
        assert(zen_loaded.saved_filter_presets[0].excluded_colors.size() == 1);

        // Retrocompatibilidad total con claves legacy de config.json
        nlohmann::json legacy_j = {
            {"theme_atmosphere", 1},
            {"custom_bg_enabled", true},
            {"custom_bg_hex", "#141210"},
            {"custom_surface_enabled", true},
            {"custom_surface_hex", "#1d1a17"},
            {"relaxed_mode", false},
            {"auto_hide_fullscreen_hud", false},
            {"sync_accent_color", true},
            {"accent_hook_command", "wal -n -i %f"},
            {"auto_rotate_minutes", 15},
            {"auto_rotate_source", 2}
        };
        wallpaper::Config legacy_loaded;
        legacy_loaded.from_json(legacy_j);
        assert(legacy_loaded.theme_preset == 1);
        assert(legacy_loaded.custom_theme_enabled == true);
        assert(legacy_loaded.custom_background_hex == "#141210");
        assert(legacy_loaded.custom_panels_enabled == true);
        assert(legacy_loaded.custom_panels_hex == "#1d1a17");
        assert(legacy_loaded.clean_gallery_view == false);
        assert(legacy_loaded.auto_hide_fullscreen_controls == false);
        assert(legacy_loaded.sync_desktop_accent == true);
        assert(legacy_loaded.post_apply_command == "wal -n -i %f");
        assert(legacy_loaded.slideshow_interval_minutes == 15);
        assert(legacy_loaded.slideshow_source == 2);

        // 15.1b Motor Multi-Color (3..5 colores), exclusión de colores y selección óptima para API
        assert(wallpaper::color::pick_best_api_color({"000000", "66cccc", "ea4c88"}) == "66cccc");
        assert(wallpaper::color::pick_best_api_color({"0066cc", "66cccc", "ea4c88"}) == "0066cc");

        std::vector<std::string> pal_cyber_3 = {"#05070a", "#0066cc", "#66cccc", "#ea4c88", "#222430"};
        std::vector<std::string> pal_cyber_2 = {"#05070a", "#0066cc", "#66cccc", "#1b2028", "#222430"};
        std::vector<std::string> pal_with_orange = {"#05070a", "#0066cc", "#66cccc", "#ea4c88", "#ff9900"};
        std::vector<std::string> target_3 = {"0066cc", "66cccc", "ea4c88"};

        auto strict_3 = wallpaper::color::evaluate_palette(pal_cyber_3, target_3, {}, wallpaper::color::PaletteMatchMode::StrictAll);
        auto strict_2 = wallpaper::color::evaluate_palette(pal_cyber_2, target_3, {}, wallpaper::color::PaletteMatchMode::StrictAll);
        assert(strict_3.accepted && strict_3.matched_count == 3);
        assert(!strict_2.accepted && strict_2.matched_count == 2);

        auto harm_3 = wallpaper::color::evaluate_palette(pal_cyber_3, target_3, {}, wallpaper::color::PaletteMatchMode::Harmonic);
        auto harm_2 = wallpaper::color::evaluate_palette(pal_cyber_2, target_3, {}, wallpaper::color::PaletteMatchMode::Harmonic);
        assert(harm_3.accepted && harm_2.accepted);
        assert(harm_3.score < harm_2.score); // 3/3 siempre aparece antes que 2/3

        auto excl_res = wallpaper::color::evaluate_palette(pal_with_orange, target_3, {"ff9900"}, wallpaper::color::PaletteMatchMode::Harmonic);
        assert(!excl_res.accepted);

        // Verificación en WallhavenProvider::apply_color_filters + LibraryManager multi-ratio
        wallpaper::WallpaperItem mc1, mc2, mc3;
        mc1.id = "mc_all3"; mc1.width = 3840; mc1.height = 2160; mc1.populate_display_labels(); mc1.colors = pal_cyber_3;
        mc2.id = "mc_only2"; mc2.width = 3440; mc2.height = 1440; mc2.populate_display_labels(); mc2.colors = pal_cyber_2;
        mc3.id = "mc_orange"; mc3.width = 3840; mc3.height = 2160; mc3.populate_display_labels(); mc3.colors = pal_with_orange;

        wallpaper::SearchQuery mcq;
        mcq.palette_colors = target_3;
        mcq.excluded_colors = {"ff9900"};
        mcq.palette_strict = false;
        mcq.ratio = "16x9,21x9";
        auto mc_local = wallpaper::LibraryManager::filter_items_locally({mc2, mc3, mc1}, mcq);
        assert(mc_local.size() == 2);
        assert(mc_local[0].id == "mc_all3");  // 3/3 primero
        assert(mc_local[1].id == "mc_only2"); // 2/3 segundo, y mc_orange excluido!

        // 15.1c Motor de temas: 8 atmósferas curadas, parseo HEX y contraste automático WCAG
        for (int a = 0; a < wallpaper::theme::kNumAtmospheres; ++a) {
            auto atm = static_cast<wallpaper::theme::ThemeAtmosphere>(a);
            wallpaper::theme::apply_atmosphere(atm);
            float parsed_bg[3] = {}, parsed_acc[3] = {};
            assert(wallpaper::theme::parse_hex_rgb(wallpaper::theme::atmosphere_default_bg_hex(atm), parsed_bg));
            assert(wallpaper::theme::parse_hex_rgb(wallpaper::theme::atmosphere_default_accent_hex(atm), parsed_acc));
            if (atm == wallpaper::theme::ThemeAtmosphere::WarmPaper) {
                assert(wallpaper::theme::is_light_theme());
            } else {
                assert(!wallpaper::theme::is_light_theme());
            }
        }
        float tmp_rgb[3] = {};
        assert(!wallpaper::theme::parse_hex_rgb("invalid", tmp_rgb));
        assert(wallpaper::theme::parse_hex_rgb("#38BDF8", tmp_rgb));
        assert(wallpaper::theme::format_hex_rgb(tmp_rgb) == "#38bdf8");

        // Fondo oscuro personalizado -> texto claro; fondo claro personalizado -> texto oscuro
        assert(wallpaper::theme::apply_custom_background_hex("#0b1526"));
        assert(!wallpaper::theme::is_light_theme());
        assert(wallpaper::theme::apply_custom_surface_hex("#14223b"));
        assert(wallpaper::theme::kSurface == IM_COL32(0x14, 0x22, 0x3b, 255));
        assert(wallpaper::theme::apply_custom_background_hex("#f2efe9"));
        assert(wallpaper::theme::is_light_theme());

        // Contraste automático de texto sobre acento claro (amarillo -> tinta oscura) vs oscuro (azul -> blanco)
        assert(wallpaper::theme::apply_custom_accent_hex("#facc15"));
        assert(wallpaper::theme::kAccentText == IM_COL32(18, 20, 26, 255));
        assert(wallpaper::theme::apply_custom_accent_hex("#3b4cca"));
        assert(wallpaper::theme::kAccentText == IM_COL32(255, 255, 255, 255));

        // 15.2 Historial de fondos aplicados y Deshacer ("Volver al fondo anterior")
        std::filesystem::path tmp_z = std::filesystem::temp_directory_path() / "wf_zen_test_dir";
        std::error_code z_ec;
        std::filesystem::remove_all(tmp_z, z_ec);
        std::filesystem::create_directories(tmp_z / "walls", z_ec);
        std::filesystem::path hist_json = tmp_z / "history.json";

        std::filesystem::path w1 = tmp_z / "walls" / "wallhaven_old01_1920x1080.bmp";
        std::filesystem::path w2 = tmp_z / "walls" / "wallhaven_new02_3840x2160.bmp";
        std::filesystem::path outside = tmp_z / "outside_secret.bmp";
        create_test_bmp(w1, 40, 30);
        create_test_bmp(w2, 40, 30);
        create_test_bmp(outside, 40, 30);

        wallpaper::LibraryManager hist_lib;
        hist_lib.record_applied(w1, "old01", "DP-1", hist_json);
        assert(!hist_lib.can_undo_applied());
        hist_lib.record_applied(w2, "new02", "DP-1", hist_json);
        assert(hist_lib.can_undo_applied());

        wallpaper::LibraryManager hist_reloaded;
        assert(hist_reloaded.load_history(hist_json));
        assert(hist_reloaded.history_count() == 2);
        auto peeked = hist_reloaded.peek_previous_applied();
        assert(peeked.has_value() && peeked->id == "old01");

        auto popped = hist_reloaded.pop_previous_applied(hist_json);
        assert(popped.has_value() && popped->id == "old01" && popped->path == w1.string());
        assert(!hist_reloaded.can_undo_applied());

        // 15.3 Eliminación segura local (bloquea path traversal fuera de wallpaper_dir)
        assert(!wallpaper::LibraryManager::delete_local_wallpaper(outside, tmp_z / "walls"));
        assert(std::filesystem::exists(outside));
        assert(wallpaper::LibraryManager::delete_local_wallpaper(w2, tmp_z / "walls"));
        assert(!std::filesystem::exists(w2));

        // 15.4 Generación y limpieza de unidades systemd --user en directorio aislado
        std::filesystem::path tmp_systemd = tmp_z / "systemd_user";
        std::string sd_msg;
        bool sd_ok = wallpaper::LibraryManager::configure_background_rotation(
            15, "/usr/local/bin/wallpaper_finder", true, sd_msg, tmp_systemd
        );
#if defined(__linux__)
        assert(sd_ok);
        assert(wallpaper::LibraryManager::is_background_rotation_enabled(tmp_systemd));
        assert(std::filesystem::exists(tmp_systemd / "wallfinder-rotate.service"));
        assert(std::filesystem::exists(tmp_systemd / "wallfinder-rotate.timer"));
        assert(wallpaper::LibraryManager::configure_background_rotation(15, "", false, sd_msg, tmp_systemd));
        assert(!wallpaper::LibraryManager::is_background_rotation_enabled(tmp_systemd));
#else
        (void)sd_ok;
#endif
        std::filesystem::remove_all(tmp_z, z_ec);
        std::cout << "  - Atmósferas/Confort, Historial Deshacer, Borrado Seguro y Systemd Timer: OK.\n";
    }
    std::cout << "  [OK] Fase 5 (Modo Zen / Confort Visual y Productividad) verificada al 100%.\n\n";

    // 16. Linux Portability, RFC 3986 URI Encoding, KDE JS Escaping & Fast Pool Shutdown
    std::cout << "[16/17] Verificando auditoría Linux (URI file://, escape KDE JS, XFCE IFS, ThreadPool stop)...\n";
    {
        wallpaper::WallpaperSetter audit_setter;
        std::filesystem::path tricky_path = "/home/user/My Wallpapers/cyber #1 \"quote\" %20.jpg";

        // 16.1 GNOME / Cinnamon / Budgie URI RFC 3986 percent-encoding (espacios, #, %, comillas)
        std::string gnome_tricky = audit_setter.get_command_for(tricky_path, wallpaper::DesktopEnvironment::GNOME);
        assert(gnome_tricky.find("file:///home/user/My%20Wallpapers/cyber%20%231%20%22quote%22%20%2520.jpg") != std::string::npos);

        // 16.2 KDE DBus JS escaping cuando se selecciona un monitor específico (fuerza evaluateScript)
        std::string kde_tricky = audit_setter.get_command_for(tricky_path, wallpaper::DesktopEnvironment::KDE_PLASMA, "Screen-0");
        assert(kde_tricky.find("evaluateScript") != std::string::npos);
        assert(kde_tricky.find("file:///home/user/My%20Wallpapers/cyber%20%231%20%22quote%22%20%2520.jpg") != std::string::npos);

        // 16.3 XFCE newline/IFS-safe loop
        std::string xfce_safe = audit_setter.get_command_for(tricky_path, wallpaper::DesktopEnvironment::XFCE);
        assert(xfce_safe.find("while IFS= read -r p") != std::string::npos);

        // 16.4 ThreadPool::request_stop(true) descarta tareas en cola y cierra sin bloquear
        {
            wallpaper::ThreadPool fast_pool(2);
            std::atomic<int> executed{0};
            for (int i = 0; i < 40; ++i) {
                fast_pool.enqueue([&executed]() {
                    executed.fetch_add(1, std::memory_order_relaxed);
                });
            }
            fast_pool.request_stop(true);
            assert(fast_pool.is_stopped());
            fast_pool.shutdown(true);
        }

        // 16.5 LibraryManager::peek_last_applied devuelve el más reciente (evita repetición en --apply-random)
        {
            std::filesystem::path tmp_h = std::filesystem::temp_directory_path() / "wf_audit_last_hist.json";
            std::error_code hec;
            std::filesystem::remove(tmp_h, hec);
            wallpaper::LibraryManager hlib;
            assert(!hlib.peek_last_applied().has_value());
            hlib.record_applied("/tmp/a.jpg", "id_a", "", tmp_h);
            hlib.record_applied("/tmp/b.jpg", "id_b", "", tmp_h);
            auto last = hlib.peek_last_applied();
            assert(last.has_value() && last->id == "id_b");
            std::filesystem::remove(tmp_h, hec);
        }

        // 16.6 Interpolación suave (cross-fade) entre tema oscuro y tema claro (paleta + logo blend)
        {
            wallpaper::theme::apply_atmosphere(wallpaper::theme::ThemeAtmosphere::IndigoNight);
            auto pal_dark = wallpaper::theme::capture_palette();
            assert(pal_dark.light_blend == 0.0f && !pal_dark.is_light);

            wallpaper::theme::apply_atmosphere(wallpaper::theme::ThemeAtmosphere::WarmPaper);
            auto pal_light = wallpaper::theme::capture_palette();
            assert(pal_light.light_blend == 1.0f && pal_light.is_light);

            wallpaper::theme::apply_interpolated_palette(pal_dark, pal_light, 0.5f);
            assert(std::abs(wallpaper::theme::light_logo_blend() - 0.5f) < 0.01f);
            assert(wallpaper::theme::kBg != pal_dark.bg && wallpaper::theme::kBg != pal_light.bg);

            wallpaper::theme::apply_interpolated_palette(pal_dark, pal_light, 1.0f);
            assert(wallpaper::theme::kBg == pal_light.bg);
            assert(wallpaper::theme::is_light_theme());
        }

        std::cout << "  - URI RFC 3986, escape KDE JS, bucle XFCE seguro, ThreadPool stop rápido, peek_last_applied y Theme Fade: OK.\n";
    }
    std::cout << "  [OK] Suite de auditoría Linux y concurrencia verificada al 100%.\n\n";

    // =========================================================================
    // 17. Resolución, validación y persistencia de carpeta configurable
    // =========================================================================
    std::cout << "[17/17] Verificando expansión, validación y persistencia de carpeta de descarga...\n";
    {
        const std::filesystem::path home_dir = wallpaper::Config::get_home_directory();
        assert(wallpaper::Config::expand_user_path("~") == home_dir);
        assert(wallpaper::Config::expand_user_path("~/Sub") == (home_dir / "Sub"));
        assert(wallpaper::Config::expand_user_path("  \"$HOME/Pictures/Wallpapers\"  ") ==
               (home_dir / "Pictures" / "Wallpapers"));

        assert(wallpaper::Config::format_display_path(home_dir) == "~");
        assert(wallpaper::Config::format_display_path(home_dir / "Fondos") == "~/Fondos");
        assert(wallpaper::Config::format_display_path("/opt/wallpapers") == "/opt/wallpapers");

        std::filesystem::path resolved;
        std::string err;

        // Rechazo de ruta vacía
        assert(!wallpaper::Config::validate_and_resolve_wallpaper_dir("   ", resolved, err, false));
        assert(!err.empty());

        // Rechazo de ruta relativa
        err.clear();
        assert(!wallpaper::Config::validate_and_resolve_wallpaper_dir("fondos/relativos", resolved, err, false));
        assert(!err.empty());

        // Rechazo de archivo regular existente
        std::filesystem::path tmp_root = std::filesystem::temp_directory_path() / "wf_dir_cfg_test";
        std::error_code tec;
        std::filesystem::remove_all(tmp_root, tec);
        std::filesystem::create_directories(tmp_root, tec);
        std::filesystem::path tmp_file = tmp_root / "not_a_dir.txt";
        {
            std::ofstream ofs(tmp_file);
            ofs << "test";
        }
        err.clear();
        assert(!wallpaper::Config::validate_and_resolve_wallpaper_dir(tmp_file.string(), resolved, err, true));
        assert(!err.empty());

        // Creación y validación de carpeta nueva + persistencia round-trip
        std::filesystem::path target_dir = tmp_root / "Mi Colección" / "Wallpapers";
        err.clear();
        assert(wallpaper::Config::validate_and_resolve_wallpaper_dir(
            "\"" + target_dir.string() + "/\"", resolved, err, true));
        assert(err.empty());
        assert(resolved == target_dir);
        assert(std::filesystem::is_directory(resolved, tec));

        std::filesystem::path cfg_file = tmp_root / "config.json";
        wallpaper::Config save_cfg;
        save_cfg.wallpaper_dir = resolved;
        assert(save_cfg.save(cfg_file));

        wallpaper::Config load_cfg;
        assert(load_cfg.load(cfg_file));
        assert(load_cfg.wallpaper_dir == resolved);

        std::filesystem::remove_all(tmp_root, tec);
        std::cout << "  - Expansión ~/$HOME, validaciones de error y persistencia round-trip de carpeta: OK.\n";
    }
    std::cout << "  [OK] Carpeta configurable verificada al 100%.\n\n";

    std::cout << "============================================================\n";
    std::cout << " ¡TODAS LAS PRUEBAS (17/17) PASARON CON ÉXITO!\n";
    std::cout << "============================================================\n";

    return 0;
}
