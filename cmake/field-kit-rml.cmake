# Compile the pinned RmlUi renderer and core with the game's configuration and CRT.
# FetchContent's standard FETCHCONTENT_SOURCE_DIR_RMLUI override supports offline builds.
include(FetchContent)
if(POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW)
endif()
FetchContent_Declare(rmlui
    URL https://codeload.github.com/mikke89/RmlUi/tar.gz/ba95ffe8bfb6370efb2cdcca927eaad4710c5413
    URL_HASH SHA256=1541ef5577115e9368f8ed389b29f0925ef6572f326a33d378ea16c3cfa2cde8)

# Keep dependency-local options out of the game targets.
function(raidline_add_rml_renderer)
    set(BUILD_SHARED_LIBS OFF)
    set(RMLUI_SAMPLES OFF)
    set(RMLUI_TESTS OFF)
    FetchContent_MakeAvailable(rmlui)
    add_library(raidline_rml_renderer STATIC "${rmlui_SOURCE_DIR}/Backends/RmlUi_Renderer_SDL.cpp")
    target_include_directories(raidline_rml_renderer PUBLIC "${rmlui_SOURCE_DIR}/Backends")
    target_compile_definitions(raidline_rml_renderer PUBLIC RMLUI_SDL_VERSION_MAJOR=3)
    target_link_libraries(raidline_rml_renderer PUBLIC RmlUi::Core SDL3::SDL3 PRIVATE SDL3_image::SDL3_image)
endfunction()
raidline_add_rml_renderer()
