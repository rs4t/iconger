cmake_minimum_required(VERSION 3.20)
# Versioning: MAJOR.MINOR.PATCH
#   MAJOR  0 = beta, 1 = first official release, +1 only for rare huge changes
#   MINOR  updates: new features, changes, semi-big stuff
#   PATCH  small updates and fixes
# Release tags are "v" + this, e.g. v0.2.1. The app shows a BETA badge while MAJOR is 0.
project(iconger VERSION 0.13.1 LANGUAGES CXX RC)
set(ICONGER_VERSION_LABEL "${PROJECT_VERSION}")

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# -------------------------------------------------------------------
# Dependencies (all pinned so builds are reproducible)
# -------------------------------------------------------------------
include(FetchContent)

# Dear ImGui 1.92 - dynamic font atlas (any glyph, any size, crisp at any DPI)
FetchContent_Declare(
    imgui
    GIT_REPOSITORY  https://github.com/ocornut/imgui.git
    GIT_TAG         v1.92.9b
    GIT_SHALLOW     TRUE
)
FetchContent_MakeAvailable(imgui)

# stb_image / stb_image_resize2 / stb_image_write - image import + ICO building
FetchContent_Declare(
    stb
    GIT_REPOSITORY  https://github.com/nothings/stb.git
    GIT_TAG         2c980bb59875b0d32144a71867fbdebb2f77cd20
)
FetchContent_MakeAvailable(stb)

# lunasvg - renders SVG icons from the online libraries (MIT; its plutovg is MIT too).
# Handles what the icon themes use (inherited gradients, clip paths, masks, embedded
# images). No system fonts, and no files other than data: URIs are ever loaded.
set(LUNASVG_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(PLUTOVG_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(LUNASVG_DISABLE_LOAD_SYSTEM_FONTS ON CACHE BOOL "" FORCE)
set(LUNASVG_DISABLE_EXTERNAL_RESOURCES ON CACHE BOOL "" FORCE)
set(PLUTOVG_DISABLE_FONT_FACE_CACHE_LOAD ON CACHE BOOL "" FORCE)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
    lunasvg
    GIT_REPOSITORY  https://github.com/sammycage/lunasvg.git
    GIT_TAG         v3.5.0
    GIT_SHALLOW     TRUE
)
FetchContent_MakeAvailable(lunasvg)


# nlohmann/json - parses the icon library indexes (MIT)
FetchContent_Declare(
    json
    URL             https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz
    URL_HASH        SHA256=d6c65aca6b1ed68e7a182f4757257b107ae403032760ed6ef121c9d55e81757d
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_MakeAvailable(json)

# Lucide icon font (ISC license), embedded into the exe as a resource
set(LUCIDE_VERSION 1.48.0)
set(LUCIDE_TTF ${CMAKE_BINARY_DIR}/lucide-${LUCIDE_VERSION}.ttf)
if(NOT EXISTS ${LUCIDE_TTF})
    file(DOWNLOAD
        https://cdn.jsdelivr.net/npm/lucide-static@${LUCIDE_VERSION}/font/lucide.ttf
        ${LUCIDE_TTF}
        EXPECTED_HASH SHA256=eaf30a2a0d2ec0cfbf7ab69ed6dc6e39b7e5e2f0255c17856dcb0b73a15584bb
        SHOW_PROGRESS)
endif()
# Geist (SIL OFL 1.1, see site/fonts/OFL.txt), the UI font, embedded as resources
set(GEIST_VERSION 1.9.2)
set(GEIST_HASH_Regular  2c460a7a71063e53491f343d44b382267bc0cf496e31db64865f962af3152e68)
set(GEIST_HASH_SemiBold 01923aa148e5202ae70a2e11b2ab4dc41b80bcc374aedccc913d47bb2f591c06)
set(GEIST_HASH_Bold     1c24df313b8ddc9550e060cfe5321c6374997f2892880af303b5ded45fed2582)
foreach(w Regular SemiBold Bold)
    set(GEIST_${w}_TTF ${CMAKE_BINARY_DIR}/geist-${GEIST_VERSION}-${w}.ttf)
    if(NOT EXISTS ${GEIST_${w}_TTF})
        file(DOWNLOAD
            https://cdn.jsdelivr.net/npm/geist@${GEIST_VERSION}/dist/fonts/geist-sans/Geist-${w}.ttf
            ${GEIST_${w}_TTF}
            EXPECTED_HASH SHA256=${GEIST_HASH_${w}}
            SHOW_PROGRESS)
    endif()
endforeach()
# This version's release notes go into the exe for the "What's new" screen
# (an empty file when there are none, and then the screen is skipped).
set(ICONGER_NOTES_FILE ${CMAKE_SOURCE_DIR}/.github/release-notes/v${PROJECT_VERSION}.md)
if(NOT EXISTS ${ICONGER_NOTES_FILE})
    set(ICONGER_NOTES_FILE ${CMAKE_BINARY_DIR}/no-release-notes.md)
    file(WRITE ${ICONGER_NOTES_FILE} "\n") # (some resource compilers reject an empty file)
endif()

# EXPERIMENTAL: the Start button helper, loaded into Explorer (src/start_button_tap.cpp).
# It's built first and embedded into the exe, so it lands at one path for every config.
set(ICONGER_START_DLL ${CMAKE_BINARY_DIR}/tap/iconger_start.dll)
add_library(iconger_start SHARED src/start_button_tap.cpp src/start_button_tap.def)
target_compile_definitions(iconger_start PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(iconger_start PRIVATE windowsapp comctl32 shlwapi shcore ole32)
foreach(cfg "" _DEBUG _RELEASE _RELWITHDEBINFO _MINSIZEREL)
    set_target_properties(iconger_start PROPERTIES RUNTIME_OUTPUT_DIRECTORY${cfg} ${CMAKE_BINARY_DIR}/tap)
endforeach()

configure_file(src/iconger.rc.in ${CMAKE_BINARY_DIR}/iconger.rc @ONLY)
set_source_files_properties(${CMAKE_BINARY_DIR}/iconger.rc PROPERTIES OBJECT_DEPENDS ${ICONGER_START_DLL})
# rebuild the resources when the notes change
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${ICONGER_NOTES_FILE})

# -------------------------------------------------------------------
# Core library: everything that is not UI, so tests can link it too
# -------------------------------------------------------------------
add_library(iconger_core STATIC
    src/app_paths.cpp
    src/shell_link.cpp
    src/icon_backup.cpp
    src/icon_utils.cpp
    src/icon_adjust.cpp
    src/online_icons.cpp
    src/explorer_refresh.cpp
    src/settings.cpp
    src/updater.cpp
    src/window_icons.cpp
    src/setup_file.cpp
    src/start_button.cpp
    src/stb_impl.cpp
)
target_include_directories(iconger_core PUBLIC src ${stb_SOURCE_DIR})
target_compile_definitions(iconger_core PUBLIC UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_definitions(iconger_core PRIVATE "ICONGER_CORE_VERSION=L\"${ICONGER_VERSION_LABEL}\"")
target_link_libraries(iconger_core PUBLIC ole32 oleaut32 shell32 shlwapi user32 gdi32 rstrtmgr winhttp propsys bcrypt dwmapi version
    nlohmann_json::nlohmann_json lunasvg::lunasvg)

# -------------------------------------------------------------------
# Executable
# -------------------------------------------------------------------
add_executable(iconger WIN32
    src/main.cpp
    src/app.cpp
    src/app_editor.cpp
    src/app_pinned.cpp
    src/app_restore.cpp
    src/app_settings.cpp
    src/app_setup.cpp
    src/app_shell.cpp
    src/app_tour.cpp
    src/app_update.cpp
    src/library_search.cpp
    src/gfx.cpp
    src/ui/anim.cpp
    src/ui/theme.cpp
    src/ui/widgets.cpp
    src/iconger.manifest
    ${CMAKE_BINARY_DIR}/iconger.rc
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_win32.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_dx11.cpp
)
target_include_directories(iconger PRIVATE ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends)
target_compile_definitions(iconger PRIVATE IMGUI_DISABLE_OBSOLETE_FUNCTIONS
    ICONGER_VERSION="${ICONGER_VERSION_LABEL}")
target_link_libraries(iconger PRIVATE iconger_core d3d11 dxgi dwmapi comdlg32 imm32)
add_dependencies(iconger iconger_start)

# -------------------------------------------------------------------
# Tests (plain asserts, no framework): ctest -C Release
# -------------------------------------------------------------------
enable_testing()
add_executable(iconger_tests tests/test_main.cpp)
target_link_libraries(iconger_tests PRIVATE iconger_core)
add_test(NAME iconger_tests COMMAND iconger_tests)

if(MSVC)
    foreach(t iconger_core iconger iconger_tests iconger_start)
        target_compile_options(${t} PRIVATE /W4 /utf-8 /permissive-)
    endforeach()
    # third-party sources are not ours to lint
    set_source_files_properties(src/stb_impl.cpp PROPERTIES COMPILE_OPTIONS "/W0")
    # C5205 comes from the SDK's own C++/WinRT headers (fixed in newer C++/WinRT)
    target_compile_options(iconger_start PRIVATE /wd5205)
endif()
