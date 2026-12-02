#include "ui/ui_manager.hpp"
#include "app/config.hpp"
#include "core/library_manager.hpp"
#include "core/wallpaper_setter.hpp"

#include <iostream>
#include <random>
#include <string_view>

int main(int argc, char* argv[]) {
    wallpaper::Config::instance().load();
    wallpaper::LibraryManager::instance().load_favorites();
    wallpaper::LibraryManager::instance().load_history();

    for (int i = 1; i < argc; ++i) {
        std::string_view arg = argv[i];
        if (arg == "--help" || arg == "-h") {
            std::cout << "WallFinder - v1.0.0\n"
                      << "Uso: " << argv[0] << " [opciones]\n\n"
                      << "Opciones:\n"
                      << "  -h, --help         Muestra este mensaje de ayuda y termina.\n"
                      << "  -v, --version      Muestra la versión de la aplicación.\n"
                      << "  --apply-random     Aplica un fondo aleatorio desde Favoritos o Descargados y sale.\n"
                      << "  --check-init       Verifica la inicialización de GLFW e ImGui y sale.\n";
            return 0;
        } else if (arg == "--version" || arg == "-v") {
            std::cout << "WallFinder 1.0.0 (C++20, Dear ImGui, GLFW, OpenGL3)\n";
            return 0;
        } else if (arg == "--apply-random") {
            auto candidates = wallpaper::LibraryManager::instance().get_favorites();
            if (candidates.empty()) {
                candidates = wallpaper::LibraryManager::instance().scan_downloaded_wallpapers(
                    wallpaper::Config::instance().wallpaper_dir
                );
            }
            if (candidates.empty()) {
                std::cerr << "No hay fondos en Favoritos ni en la carpeta de Descargados aún.\n";
                return 1;
            }
            std::random_device rd;
            std::mt19937 rng(rd());
            std::uniform_int_distribution<size_t> dist(0, candidates.size() - 1);
            const auto& chosen = candidates[dist(rng)];

            wallpaper::WallpaperSetter setter;
            auto res = setter.download_and_set(chosen, wallpaper::Config::instance().wallpaper_dir);
            if (res.success) {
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
