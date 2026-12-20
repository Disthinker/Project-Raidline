# Optional local acceleration. Keep compiler-launcher/cache builds independent
# of machine-specific precompiled data and keep the portable build available.
option(RAIDLINE_USE_PCH "Precompile stable headers in local MSVC Debug builds" ON)
function(raidline_setup_headers)
    if(MSVC AND CMAKE_GENERATOR STREQUAL "Ninja" AND CMAKE_BUILD_TYPE STREQUAL "Debug"
       AND RAIDLINE_USE_PCH AND NOT CMAKE_CXX_COMPILER_LAUNCHER
       AND NOT CMAKE_DISABLE_PRECOMPILE_HEADERS AND CMAKE_VERSION VERSION_GREATER_EQUAL 3.25)
        foreach(target IN LISTS RAIDLINE_PRODUCTION_TARGETS)
            target_precompile_headers(${target} PRIVATE
                <algorithm> <array> <cmath> <cstdint> <memory> <optional> <span>
                <string> <string_view> <unordered_map> <utility> <variant> <vector>)
        endforeach()

        # A separate object library lets a targeted test share the GTest PCH
        # without building another suite. No game headers or SDL macros in it.
        set(stub "${CMAKE_CURRENT_BINARY_DIR}/raidline-test-pch.cpp")
        file(GENERATE OUTPUT "${stub}" CONTENT "// Header compilation only.\n")
        add_library(raidline_test_headers OBJECT "${stub}")
        raidline_configure_library(raidline_test_headers)
        target_link_libraries(raidline_test_headers PRIVATE GTest::gtest_main)
        target_precompile_headers(raidline_test_headers PRIVATE <gtest/gtest.h> <filesystem>)
    endif()
endfunction()
raidline_setup_headers()

# For the single-translation-unit suites, a full link is cheap and avoids
# reopening the freshly written executable for a second MSVC manifest pass.
# Large multi-file suites keep incremental linking for the edit/test loop.
if(MSVC AND CMAKE_GENERATOR STREQUAL "Ninja" AND CMAKE_BUILD_TYPE STREQUAL "Debug"
   AND NOT CMAKE_CXX_COMPILER_LAUNCHER AND NOT DEFINED CMAKE_JOB_POOL_LINK)
    set_property(GLOBAL APPEND PROPERTY JOB_POOLS raidline_test_links=8)
    set(raidline_test_pool raidline_test_links)
endif()

function(raidline_test_compile_setup target)
    if(raidline_test_pool)
        set_property(TARGET ${target} PROPERTY JOB_POOL_LINK ${raidline_test_pool})
        get_target_property(sources ${target} SOURCES)
        list(LENGTH sources count)
        if(count EQUAL 1)
            target_link_options(${target} PRIVATE /INCREMENTAL:NO)
        endif()
    endif()
    # Targets with extra definitions or compiler options own their flags.
    if(TARGET raidline_test_headers AND NOT target MATCHES
       "^(ContentRegistryTest|GameAudioTest|RaidUrbanWildlifeArtTest|SaveRepositoryTest|UiBaseDeploymentTest|UiDeploymentBoardTest)$")
        target_precompile_headers(${target} REUSE_FROM raidline_test_headers)
    endif()
endfunction()

# Local Windows test binaries share one output directory. Deploy the pinned
# Debug DLL set once per build, without running applocal.ps1 after every link.
# For other layouts, extra dependencies, or different triplets keep vcpkg's
# normal dependency walker. The game's own packaging is always independent.
function(raidline_setup_test_runtime)
    if(MSVC AND VCPKG_APPLOCAL_DEPS AND VCPKG_TARGET_TRIPLET STREQUAL "x64-windows"
       AND CMAKE_GENERATOR STREQUAL "Ninja" AND CMAKE_BUILD_TYPE STREQUAL "Debug"
       AND NOT CMAKE_RUNTIME_OUTPUT_DIRECTORY AND NOT CMAKE_RUNTIME_OUTPUT_DIRECTORY_DEBUG)
        set(bin "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/debug/bin")
        file(GLOB runtime CONFIGURE_DEPENDS LIST_DIRECTORIES false RELATIVE "${bin}" "${bin}/*.dll")
        list(REMOVE_ITEM runtime gmock.dll gmock_main.dll)
        list(SORT runtime)
        if(runtime STREQUAL "SDL3.dll;SDL3_image.dll;fmtd.dll;gtest.dll;gtest_main.dll;libpng16d.dll;zd.dll")
            list(TRANSFORM runtime PREPEND "${bin}/")
            add_custom_target(raidline_test_runtime
                COMMAND ${CMAKE_COMMAND} -E copy_if_different ${runtime} "${CMAKE_CURRENT_BINARY_DIR}"
                VERBATIM)
        endif()
    endif()
endfunction()
raidline_setup_test_runtime()
