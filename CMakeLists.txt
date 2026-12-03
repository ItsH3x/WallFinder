cmake_minimum_required(VERSION 3.20)

if(POLICY CMP0072)
    cmake_policy(SET CMP0072 NEW)
endif()
set(OpenGL_GL_PREFERENCE GLVND)

project(WallpaperFinder
    VERSION 1.1.1
    DESCRIPTION "Buscador y Gestor de Fondos de Pantalla Multi-SO (Linux, BSD, macOS, Windows)"
    HOMEPAGE_URL "https://github.com/ItsH3x/WallFinder"
    LANGUAGES CXX C
)

include(GNUInstallDirs)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Export compile commands for LSP/clangd
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Compiler warnings & reproducible paths (avoid embedding local workspace paths in binaries)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang|AppleClang")
    add_compile_options(-Wall -Wextra -Wpedantic)
    include(CheckCXXCompilerFlag)
    check_cxx_compiler_flag("-ffile-prefix-map=/tmp=." WF_HAS_FILE_PREFIX_MAP)
    if(WF_HAS_FILE_PREFIX_MAP)
        add_compile_options("-ffile-prefix-map=${CMAKE_SOURCE_DIR}=.")
    endif()
elseif(MSVC)
    add_compile_options(/W4 /utf-8)
endif()

# Core system dependencies
find_package(Threads REQUIRED)
find_package(OpenGL REQUIRED)
find_package(CURL REQUIRED)

# GLFW resolution with PkgConfig fallback (Gentoo, Debian LTS, Void, Alpine, FreeBSD, Homebrew, vcpkg)
find_package(glfw3 QUIET CONFIG)
add_library(wallpaper_glfw INTERFACE)
if(TARGET glfw)
    target_link_libraries(wallpaper_glfw INTERFACE glfw)
elseif(TARGET glfw3::glfw)
    target_link_libraries(wallpaper_glfw INTERFACE glfw3::glfw)
else()
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(GLFW REQUIRED IMPORTED_TARGET glfw3)
    target_link_libraries(wallpaper_glfw INTERFACE PkgConfig::GLFW)
endif()

# nlohmann_json resolution with header-only fallback (Gentoo dev-cpp/nlohmann_json, Debian Oldstable, BSD)
find_package(nlohmann_json QUIET CONFIG)
if(NOT TARGET nlohmann_json::nlohmann_json)
    find_path(NLOHMANN_JSON_INCLUDE_DIR NAMES nlohmann/json.hpp)
    if(NLOHMANN_JSON_INCLUDE_DIR)
        add_library(nlohmann_json::nlohmann_json INTERFACE IMPORTED)
        set_target_properties(nlohmann_json::nlohmann_json PROPERTIES
            INTERFACE_INCLUDE_DIRECTORIES "${NLOHMANN_JSON_INCLUDE_DIR}"
        )
    else()
        message(FATAL_ERROR
            "No se encontró nlohmann/json.hpp.\n"
            "  - Gentoo: emerge dev-cpp/nlohmann_json\n"
            "  - Debian/Ubuntu: apt install nlohmann-json3-dev\n"
            "  - Arch: pacman -S nlohmann-json\n"
            "  - Fedora: dnf install json-devel"
        )
    endif()
endif()

# Platform-specific native libraries
set(WALLPAPER_PLATFORM_LIBS "")
if(WIN32)
    list(APPEND WALLPAPER_PLATFORM_LIBS shell32 user32 ole32 gdi32 dwmapi)
elseif(APPLE)
    list(APPEND WALLPAPER_PLATFORM_LIBS "-framework Cocoa" "-framework IOKit" "-framework CoreVideo")
else()
    if(CMAKE_DL_LIBS)
        list(APPEND WALLPAPER_PLATFORM_LIBS ${CMAKE_DL_LIBS})
    endif()
endif()

# ImGui library
add_library(imgui STATIC
    third_party/imgui/imgui.cpp
    third_party/imgui/imgui_draw.cpp
    third_party/imgui/imgui_tables.cpp
    third_party/imgui/imgui_widgets.cpp
    third_party/imgui/backends/imgui_impl_glfw.cpp
    third_party/imgui/backends/imgui_impl_opengl3.cpp
)

target_include_directories(imgui
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui
        ${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui/backends
)

target_link_libraries(imgui
    PUBLIC
        wallpaper_glfw
        OpenGL::GL
)

# Core library
add_library(wallpaper_core STATIC
    src/app/platform.cpp
    src/app/config.cpp
    src/net/http_client.cpp
    src/net/wallhaven_provider.cpp
    src/core/texture_cache.cpp
    src/core/wallpaper_setter.cpp
    src/core/library_manager.cpp
)

# Versión efectiva de la app (prioridad: CPACK_PACKAGE_VERSION > tag git vX.Y.Z > PROJECT_VERSION)
set(WF_APP_VERSION "${PROJECT_VERSION}")
if(DEFINED CPACK_PACKAGE_VERSION AND NOT "${CPACK_PACKAGE_VERSION}" STREQUAL "")
    set(WF_APP_VERSION "${CPACK_PACKAGE_VERSION}")
else()
    find_package(Git QUIET)
    if(GIT_FOUND AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/.git")
        execute_process(
            COMMAND "${GIT_EXECUTABLE}" describe --tags --abbrev=0
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            OUTPUT_VARIABLE _wf_git_tag
            OUTPUT_STRIP_TRAILING_WHITESPACE
            ERROR_QUIET
            RESULT_VARIABLE _wf_git_rc
        )
        if(_wf_git_rc EQUAL 0 AND _wf_git_tag MATCHES "^v?([0-9]+\\.[0-9]+\\.[0-9]+.*)$")
            set(WF_APP_VERSION "${CMAKE_MATCH_1}")
        endif()
    endif()
endif()

target_compile_definitions(wallpaper_core
    PUBLIC
        WF_APP_VERSION="${WF_APP_VERSION}"
)

# No incrustar rutas de directorios personales (/home/..., /Users/..., $HOME) en el binario:
# en instalaciones locales (~/.local), platform::find_assets_directory() ya resuelve
# dinámicamente exe/../share/wallpaper-finder/assets y $XDG_DATA_HOME/$HOME/.local/share.
set(_wf_is_user_home_datadir FALSE)
if(CMAKE_INSTALL_FULL_DATADIR MATCHES "^(/home/|/Users/|[A-Za-z]:[/\\\\]Users[/\\\\])")
    set(_wf_is_user_home_datadir TRUE)
elseif(DEFINED ENV{HOME} AND NOT "$ENV{HOME}" STREQUAL "" AND NOT "$ENV{HOME}" STREQUAL "/")
    string(FIND "${CMAKE_INSTALL_FULL_DATADIR}" "$ENV{HOME}" _wf_home_pos)
    if(_wf_home_pos EQUAL 0)
        set(_wf_is_user_home_datadir TRUE)
    endif()
endif()
if(NOT _wf_is_user_home_datadir)
    target_compile_definitions(wallpaper_core
        PUBLIC
            WF_INSTALL_DATADIR="${CMAKE_INSTALL_FULL_DATADIR}/wallpaper-finder"
    )
endif()

target_include_directories(wallpaper_core
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
        ${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui
        ${CMAKE_CURRENT_SOURCE_DIR}/third_party/stb
)

target_link_libraries(wallpaper_core
    PUBLIC
        Threads::Threads
        CURL::libcurl
        OpenGL::GL
        wallpaper_glfw
        nlohmann_json::nlohmann_json
        ${WALLPAPER_PLATFORM_LIBS}
)

# Main Application executable
add_executable(wallpaper_finder
    src/app_main.cpp
    src/ui/ui_manager.cpp
    src/ui/preview_modal.cpp
    src/ui/grid_view.cpp
)

if(WIN32 AND CMAKE_BUILD_TYPE STREQUAL "Release")
    set_target_properties(wallpaper_finder PROPERTIES WIN32_EXECUTABLE TRUE)
endif()

target_include_directories(wallpaper_finder
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/include
        ${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui
        ${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui/backends
        ${CMAKE_CURRENT_SOURCE_DIR}/third_party/stb
)

target_link_libraries(wallpaper_finder
    PRIVATE
        wallpaper_core
        imgui
        wallpaper_glfw
        OpenGL::GL
        Threads::Threads
        CURL::libcurl
        nlohmann_json::nlohmann_json
        ${WALLPAPER_PLATFORM_LIBS}
)

# Test & verification executable
add_executable(wallpaper_finder_test
    src/main.cpp
)

target_include_directories(wallpaper_finder_test
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(wallpaper_finder_test
    PRIVATE
        wallpaper_core
        CURL::libcurl
        wallpaper_glfw
        OpenGL::GL
        Threads::Threads
        nlohmann_json::nlohmann_json
        ${WALLPAPER_PLATFORM_LIBS}
)

enable_testing()
add_test(NAME WallpaperFinderCoreTests COMMAND wallpaper_finder_test)

# ==============================================================================
# Reglas de instalación FHS estándar (Gentoo ebuild, Debian dh_auto_install,
# Arch PKGBUILD, Fedora RPM, Void xbps-src, NixOS, FreeBSD ports)
# ==============================================================================
install(TARGETS wallpaper_finder
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

install(DIRECTORY assets/fonts
    DESTINATION ${CMAKE_INSTALL_DATADIR}/wallpaper-finder/assets
)

install(FILES
    assets/wallfinder.png
    assets/wallfinder_brand.png
    assets/wallfinder_brand_light.png
    assets/wallfinder.svg
    DESTINATION ${CMAKE_INSTALL_DATADIR}/wallpaper-finder/assets
)

# Prefijo de empaquetado estándar FHS para CPack (.deb, .rpm, .tar.gz)
set(CPACK_PACKAGING_INSTALL_PREFIX "/usr")

if(UNIX AND NOT APPLE)
    foreach(ICON_SZ IN ITEMS 16 24 32 48 64 128 256 512)
        if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/assets/wallfinder-${ICON_SZ}.png")
            install(FILES "assets/wallfinder-${ICON_SZ}.png"
                DESTINATION "${CMAKE_INSTALL_DATADIR}/icons/hicolor/${ICON_SZ}x${ICON_SZ}/apps"
                RENAME "wallfinder.png"
            )
        endif()
    endforeach()

    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/assets/wallfinder.svg")
        install(FILES "assets/wallfinder.svg"
            DESTINATION "${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps"
        )
    endif()

    install(CODE "
        set(_wf_exec_prefix \"\${CMAKE_INSTALL_PREFIX}\")
        if(_wf_exec_prefix MATCHES \"_CPack_Packages\")
            set(_wf_exec_prefix \"${CPACK_PACKAGING_INSTALL_PREFIX}\")
        endif()
        set(_wf_exec \"\${_wf_exec_prefix}/${CMAKE_INSTALL_BINDIR}/wallpaper_finder\")
        if(_wf_exec MATCHES \" \")
            set(_wf_exec_entry \"\\\"\${_wf_exec}\\\" %U\")
        else()
            set(_wf_exec_entry \"\${_wf_exec} %U\")
        endif()
        set(_wf_app_dir \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/${CMAKE_INSTALL_DATADIR}/applications\")
        file(MAKE_DIRECTORY \"\${_wf_app_dir}\")
        file(WRITE \"\${_wf_app_dir}/wallfinder.desktop\"
\"[Desktop Entry]
Version=1.0
Type=Application
Name=WallFinder
GenericName=Wallpaper Finder
GenericName[es]=Buscador de Fondos de Pantalla
Comment=Browse, download and apply high-resolution wallpapers
Comment[es]=Explora, descarga y aplica fondos de pantalla en alta resolución
Exec=\${_wf_exec_entry}
Icon=wallfinder
Terminal=false
Categories=Graphics;Utility;
Keywords=wallpaper;fondos;pantalla;wallhaven;desktop;background;kde;gnome;xfce;hyprland;sway;
StartupNotify=true
StartupWMClass=wallpaper_finder
\")
        message(STATUS \"Installing: \${_wf_app_dir}/wallfinder.desktop (Exec=\${_wf_exec})\")
    ")
endif()

# Empaquetado nativo con CPack (cpack -G DEB / RPM / TGZ)
set(CPACK_PACKAGE_NAME "wallfinder")
set(CPACK_PACKAGE_VENDOR "WallFinder")
set(CPACK_PACKAGE_CONTACT "https://github.com/ItsH3x/WallFinder")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "${PROJECT_DESCRIPTION}")
set(CPACK_STRIP_FILES ON)
set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
set(CPACK_DEBIAN_PACKAGE_SECTION "graphics")
set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
set(CPACK_RPM_FILE_NAME RPM-DEFAULT)
set(CPACK_RPM_PACKAGE_LICENSE "MIT")
set(CPACK_RPM_PACKAGE_GROUP "Applications/Multimedia")
set(CPACK_RPM_SPEC_MORE_DEFINE "%define _build_id_links none")
set(CPACK_RPM_EXCLUDE_FROM_AUTO_FILELIST_ADDITION
    /usr/share/applications
    /usr/share/icons
    /usr/share/icons/hicolor
    /usr/share/icons/hicolor/16x16
    /usr/share/icons/hicolor/16x16/apps
    /usr/share/icons/hicolor/24x24
    /usr/share/icons/hicolor/24x24/apps
    /usr/share/icons/hicolor/32x32
    /usr/share/icons/hicolor/32x32/apps
    /usr/share/icons/hicolor/48x48
    /usr/share/icons/hicolor/48x48/apps
    /usr/share/icons/hicolor/64x64
    /usr/share/icons/hicolor/64x64/apps
    /usr/share/icons/hicolor/128x128
    /usr/share/icons/hicolor/128x128/apps
    /usr/share/icons/hicolor/256x256
    /usr/share/icons/hicolor/256x256/apps
    /usr/share/icons/hicolor/512x512
    /usr/share/icons/hicolor/512x512/apps
    /usr/share/icons/hicolor/scalable
    /usr/share/icons/hicolor/scalable/apps
)
include(CPack)
