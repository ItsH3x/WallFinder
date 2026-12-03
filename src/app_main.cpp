#include "ui/ui_manager.hpp"
#include "app/config.hpp"
#include "core/library_manager.hpp"
#include "core/wallpaper_setter.hpp"

#include <iostream>
#include <random>
#include <string_view>

#ifndef WF_APP_VERSION
#define WF_APP_VERSION "1.0.0"
#endif

int main(int argc, char* argv[]) {
    wallpaper::Config::instance().load();
    wallpaper::LibraryManager::instance().load_favorites();
    wallpaper::LibraryManager::instance().load_history();

    for (int i = 1; i < argc; ++i) {
        std::string_view arg = argv[i];
        if (arg == "--help" || arg == "-h") {
            std::cout << "WallFinder - v" << WF_APP_VERSION << "\n"
                      << "Uso: " << argv[0] << " [opciones]\n\n"
                      << "Opciones:\n"
                      << "  -h, --help         Muestra este mensaje de ayuda y termina.\n"
                      << "  -v, --version      Muestra la versión de la aplicación.\n"
                      << "  --apply-random     Aplica un fondo aleatorio desde Favoritos o Descargados y sale.\n"
                      << "  --check-init       Verifica la inicialización de GLFW e ImGui y sale.\n";
            return 0;
        } else if (arg == "--version" || arg == "-v") {
            std::cout << "WallFinder " << WF_APP_VERSION << " (C++20, Dear ImGui, GLFW, OpenGL3)\n";
            return 0;
        } else if (arg == "--apply-random") {
            const auto& cfg = wallpaper::Config::instance();
            auto& lib = wallpaper::LibraryManager::instance();
            std::vector<wallpaper::WallpaperItem> candidates;
            if (cfg.slideshow_source == 1) {
                candidates = lib.scan_downloaded_wallpapers(cfg.wallpaper_dir);
                if (candidates.empty()) {
                    candidates = lib.get_favorites();
                }
            } else {
                candidates = lib.get_favorites();
                if (candidates.empty()) {
                    candidates = lib.scan_downloaded_wallpapers(cfg.wallpaper_dir);
                }
            }
            if (candidates.empty()) {
                std::cerr << "No hay fondos en Favoritos ni en la carpeta de Descargados aún.\n";
                return 1;
            }

            // Evitar repetir inmediatamente el último fondo aplicado si hay más opciones
            std::string last_id;
            std::string last_path;
            if (auto prev = lib.peek_last_applied(); prev.has_value()) {
                last_id = prev->id;
                last_path = prev->path;
            }
            std::vector<size_t> pool_idx;
            pool_idx.reserve(candidates.size());
            for (size_t idx = 0; idx < candidates.size(); ++idx) {
                bool same_id = !last_id.empty() && candidates[idx].id == last_id;
                bool same_path = !last_path.empty() && !candidates[idx].local_path.empty() &&
                                 candidates[idx].local_path == last_path;
                if (!same_id && !same_path) {
                    pool_idx.push_back(idx);
                }
            }
            if (pool_idx.empty()) {
                for (size_t idx = 0; idx < candidates.size(); ++idx) pool_idx.push_back(idx);
            }

            std::random_device rd;
            std::mt19937 rng(rd());
            std::uniform_int_distribution<size_t> dist(0, pool_idx.size() - 1);
            const auto& chosen = candidates[pool_idx[dist(rng)]];

            wallpaper::WallpaperSetter setter;
            auto res = setter.download_and_set(chosen, cfg.wallpaper_dir, nullptr, cfg.target_monitor);
            if (res.success) {
                if (!res.saved_path.empty()) {
                    lib.record_applied(res.saved_path, chosen.id, cfg.target_monitor);
                }
                std::cout << "Fondo aleatorio aplicado: " << res.saved_path.string() << '\n';
                return 0;
            }
            std::cerr << "Error aplicando fondo aleatorio: " << res.message << '\n';
            return 1;
        }
    }

    std::cout << "Iniciando WallFinder...\n";
    wallpaper::UIManager app;

    if (!app.init(1280, 820, "WallFinder")) {
        std::cerr << "Aviso: No fue posible abrir la ventana gráfica. Compruebe que un servidor Wayland o X11 esté activo.\n";
        return 1;
    }

    for (int i = 1; i < argc; ++i) {
        if (std::string_view(argv[i]) == "--check-init") {
            std::cout << "Inicialización gráfica verificada con éxito.\n";
            app.shutdown();
            return 0;
        }
    }

    app.run();
    app.shutdown();

    return 0;
}
