cmake_minimum_required(VERSION 3.15)
project(Project_Raidline CXX)

# CMake 3.31 can mis-decode the UTF-8 Chinese MSVC /showIncludes prefix
# through the system ANSI code page. Ninja then records zero header
# dependencies, so a class-layout change may leave ABI-incompatible objects.
# Correct only that known bad detection; English and other locales keep the
# prefix CMake detected normally.
if(
    MSVC
    AND CMAKE_GENERATOR MATCHES "Ninja"
    AND CMAKE_CL_SHOWINCLUDES_PREFIX STREQUAL
        "娉ㄦ剰: 鍖呭惈鏂囦欢:  ")
    set(
        CMAKE_CL_SHOWINCLUDES_PREFIX
        "注意: 包含文件:  ")
endif()

find_package(fmt CONFIG REQUIRED)
find_package(GTest CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)
find_package(SDL3 CONFIG REQUIRED)
find_package(SDL3_image CONFIG REQUIRED)
find_package(Threads REQUIRED)
include(cmake/field-kit-rml.cmake)

set(RAIDLINE_PUBLISHED_CONTENT_FILE
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/content/v1/core.json")
set_property(
    DIRECTORY
    APPEND
    PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${RAIDLINE_PUBLISHED_CONTENT_FILE}")
file(READ
    "${RAIDLINE_PUBLISHED_CONTENT_FILE}"
    RAIDLINE_PUBLISHED_CONTENT_JSON)
# Keep the generated C++ literal below MSVC's per-literal size ceiling. JSON
# strings cannot contain raw newlines, so stripping line indentation preserves
# the exact parsed content while avoiding a second runtime file dependency.
string(
    REGEX REPLACE
    "[\r\n]+[ \t]*"
    ""
    RAIDLINE_PUBLISHED_CONTENT_JSON
    "${RAIDLINE_PUBLISHED_CONTENT_JSON}")
# MSVC limits one source string token to roughly 16 KiB. Keep each generated
# token comfortably below that ceiling while relying on standard adjacent
# string-literal concatenation to expose one immutable string_view.
string(LENGTH "${RAIDLINE_PUBLISHED_CONTENT_JSON}" RAIDLINE_CONTENT_LENGTH)
set(RAIDLINE_PUBLISHED_CONTENT_LITERALS "")
set(RAIDLINE_CONTENT_OFFSET 0)
while(RAIDLINE_CONTENT_OFFSET LESS RAIDLINE_CONTENT_LENGTH)
    math(EXPR RAIDLINE_CONTENT_REMAINING
        "${RAIDLINE_CONTENT_LENGTH} - ${RAIDLINE_CONTENT_OFFSET}")
    if(RAIDLINE_CONTENT_REMAINING GREATER 8000)
        set(RAIDLINE_CONTENT_CHUNK_LENGTH 8000)
        # CMake measures bytes. Start the next literal on a full UTF-8
        # character so MSVC can decode each source token independently.
        while(TRUE)
            math(EXPR next_byte "${RAIDLINE_CONTENT_OFFSET} + ${RAIDLINE_CONTENT_CHUNK_LENGTH}")
            string(SUBSTRING "${RAIDLINE_PUBLISHED_CONTENT_JSON}" ${next_byte} 1 next_character)
            string(HEX "${next_character}" next_hex)
            if(NOT next_hex MATCHES "^[89aAbB]")
                break()
            endif()
            math(EXPR RAIDLINE_CONTENT_CHUNK_LENGTH "${RAIDLINE_CONTENT_CHUNK_LENGTH} - 1")
        endwhile()
    else()
        set(RAIDLINE_CONTENT_CHUNK_LENGTH ${RAIDLINE_CONTENT_REMAINING})
    endif()
    string(SUBSTRING
        "${RAIDLINE_PUBLISHED_CONTENT_JSON}"
        ${RAIDLINE_CONTENT_OFFSET}
        ${RAIDLINE_CONTENT_CHUNK_LENGTH}
        RAIDLINE_CONTENT_CHUNK)
    string(APPEND RAIDLINE_PUBLISHED_CONTENT_LITERALS
        "R\"raidline_content(${RAIDLINE_CONTENT_CHUNK})raidline_content\"\n    ")
    math(EXPR RAIDLINE_CONTENT_OFFSET
        "${RAIDLINE_CONTENT_OFFSET} + ${RAIDLINE_CONTENT_CHUNK_LENGTH}")
endwhile()
configure_file(
    src/published_content_json.h.in
    generated/published_content_json.h
    @ONLY)

function(raidline_configure_library target)
    target_compile_features(${target} PUBLIC cxx_std_20)
    set_target_properties(${target} PROPERTIES CXX_EXTENSIONS OFF)
    target_include_directories(
        ${target}
        PUBLIC
        "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>")

    if(MSVC)
        target_compile_options(${target} PRIVATE /utf-8)
    endif()
endfunction()

function(raidline_configure_executable target)
    target_compile_features(${target} PRIVATE cxx_std_20)
    set_target_properties(${target} PROPERTIES CXX_EXTENSIONS OFF)

    if(MSVC)
        target_compile_options(${target} PRIVATE /utf-8)
    endif()
endfunction()

# A production implementation belongs to exactly one module. Tests link the
# production modules and never compile a second copy of business source.
function(raidline_assert_unique_compiled_sources)
    set(seen_sources)
    set(seen_owners)

    foreach(target IN LISTS ARGN)
        get_target_property(target_sources ${target} SOURCES)

        foreach(source IN LISTS target_sources)
            if(NOT source MATCHES "\\.(c|cc|cpp|cxx)$")
                continue()
            endif()

            get_filename_component(
                absolute_source
                "${source}"
                ABSOLUTE
                BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
            file(
                RELATIVE_PATH
                source_key
                "${CMAKE_CURRENT_SOURCE_DIR}"
                "${absolute_source}")
            string(REPLACE "\\" "/" source_key "${source_key}")
            list(FIND seen_sources "${source_key}" existing_index)

            if(NOT existing_index EQUAL -1)
                list(GET seen_owners ${existing_index} existing_owner)
                message(
                    FATAL_ERROR
                    "Production source ${source} belongs to both "
                    "${existing_owner} and ${target}.")
            endif()

            list(APPEND seen_sources "${source_key}")
            list(APPEND seen_owners "${target}")
        endforeach()
    endforeach()

    file(
        GLOB absolute_business_sources
        CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp")

    set(all_business_sources)
    foreach(source IN LISTS absolute_business_sources)
        file(
            RELATIVE_PATH
            source_key
            "${CMAKE_CURRENT_SOURCE_DIR}"
            "${source}")
        string(REPLACE "\\" "/" source_key "${source_key}")
        list(APPEND all_business_sources "${source_key}")
    endforeach()

    list(
        REMOVE_ITEM
        all_business_sources
        "src/main.cpp")

    set(owned_sources ${seen_sources})
    list(SORT all_business_sources)
    list(SORT owned_sources)

    if(NOT all_business_sources STREQUAL owned_sources)
        set(missing_sources ${all_business_sources})
        set(unexpected_sources ${owned_sources})

        foreach(source IN LISTS owned_sources)
            list(REMOVE_ITEM missing_sources "${source}")
        endforeach()
        foreach(source IN LISTS all_business_sources)
            list(REMOVE_ITEM unexpected_sources "${source}")
        endforeach()

        message(
            FATAL_ERROR
            "Every non-main src/*.cpp must belong to exactly one production "
            "module. Missing: ${missing_sources}; unexpected: "
            "${unexpected_sources}.")
    endif()
endfunction()

# Domain and simulation stay buildable without SDL. Listing public headers on
# their owning targets lets this guard catch direct SDL includes before build.
function(raidline_assert_no_sdl_includes target)
    get_target_property(target_sources ${target} SOURCES)

    foreach(source IN LISTS target_sources)
        if(NOT source MATCHES "\\.(c|cc|cpp|cxx|h|hpp)$")
            continue()
        endif()

        get_filename_component(
            absolute_source
            "${source}"
            ABSOLUTE
            BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
        file(READ "${absolute_source}" source_contents)
        string(
            REGEX MATCH
            "#[ \t]*include[ \t]*[<\"]SDL"
            forbidden_include
            "${source_contents}")

        if(forbidden_include)
            message(
                FATAL_ERROR
                "${target} must remain SDL-free, but ${source} includes SDL.")
        endif()
    endforeach()
endfunction()

# Stable modular-monolith production targets. Persistent Profile/Inventory/
# Economy live in domain, Base/Raid runtime in simulation, orchestration and
# persistence in services, and SDL input/rendering in the client.
add_library(raidline_domain STATIC
    src/base_corpse_domain.cpp
    src/base_corpse_domain.h
    src/player_effects_checkpoint.cpp
    src/player_effects_checkpoint.h
    src/weapon_action_types.h
    src/medical_types.h
    src/throwable_types.h
    src/grenade_explosion_plan.h
    src/grenade_domain.cpp
    src/grenade_domain.h
    src/thrown_illumination_domain.h
    src/grenade_damage.cpp
    src/grenade_damage.h
    src/noise_decoy_domain.cpp
    src/noise_decoy_domain.h
    src/melee_attack.cpp
    src/melee_attack.h
    src/base_fortification_domain.cpp
    src/base_defense_ownership.cpp
    src/base_fortification_domain.h
    src/base_fortification_types.h
    src/base_fortification_serialization.cpp
    src/base_fortification_serialization.h
    src/base_defense_state.cpp
    src/fortification_checkpoint.cpp
    src/fortification_checkpoint.h
    src/base_defense_state.h
    src/base_defense_serialization.cpp
    src/base_defense_serialization.h
    src/combat_runtime_checkpoint.cpp
    src/combat_runtime_checkpoint.h
    src/alpha_content_ids.h
    src/base_ground_domain.cpp
    src/base_ground_domain.h
    src/base_facility_layout_domain.cpp
    src/base_facility_layout_domain.h
    src/base_construction_domain.cpp
    src/base_construction_domain.h
    src/base_migration_domain.cpp
    src/base_migration_domain.h
    src/base_site_feature_domain.cpp
    src/base_site_feature_domain.h
    src/base_siege_domain.cpp
    src/base_siege_domain.h
    src/base_population_domain.cpp
    src/base_population_domain.h
    src/base_workforce_domain.cpp
    src/base_workforce_domain.h
    src/base_resident_medical_domain.cpp
    src/base_manufacturing_domain.cpp
    src/base_engineering_training_domain.cpp
    src/base_emergency_power_domain.cpp
    src/base_morale_domain.cpp
    src/base_morale_domain.h
    src/base_resident_medical_domain.h
    src/base_medical_service_domain.cpp
    src/base_medical_service_domain.h
    src/base_resource_domain.cpp
    src/base_resource_domain.h
    src/tactical_device_domain.cpp
    src/tactical_device_domain.h
    src/weapon_component_domain.cpp
    src/weapon_component_domain.h
    src/base_service_domain.cpp
    src/base_service_domain.h
    src/combat_damage_domain.cpp
    src/combat_damage_domain.h
    src/content_registry.cpp
    src/content_registry.h
    src/definition_id.h
    src/health_system.h
    src/home_perimeter_domain.cpp
    src/home_perimeter_domain.h
    src/economy_domain.cpp
    src/economy_domain.h
    src/inventory_domain.cpp
    src/inventory_domain.h
    src/item_definition.cpp
    src/item_definition.h
    src/item_instance.cpp
    src/item_instance.h
    src/grid_inventory.cpp
    src/grid_inventory.h
    src/inventory_transfer.cpp
    src/inventory_transfer.h
    src/loot_table.cpp
    src/loot_table.h
    src/lost_raid_domain.cpp
    src/lost_raid_domain.h
    src/loadout_progression.cpp
    src/loadout_progression.h
    src/weapon_supply_projection.cpp
    src/weapon_supply_projection.h
    src/base_wish_expedition.cpp
    src/home_founding_domain.cpp
    src/home_town_progress.cpp
    src/home_town_rooms.cpp
    src/home_founding_domain.h
    src/home_founding_types.h
    src/base_wish_expedition.h
    src/base_wish_types.h
    src/maintenance_domain.cpp
    src/maintenance_domain.h
    src/medical_domain.cpp
    src/medical_domain.h
    src/medical_types.h
    src/profile_state.cpp
    src/chest_rig_layout_migration.cpp
    src/profile_state.h
    src/recovery_task_domain.cpp
    src/recovery_task_domain.h
    src/profile_combat_domain.cpp
    src/profile_combat_domain.h
    src/raid_corpse_search.cpp
    src/raid_corpse_search.h
    src/raid_credential_extraction.cpp
    src/raid_credential_extraction.h
    src/raid_visibility.cpp
    src/raid_visibility.h
    src/raid_lifecycle.cpp
    src/raid_squad_domain.cpp
    src/raid_fire_support_domain.cpp
    src/raid_armed_scavenger_domain.cpp
    src/regional_operations_domain.cpp
    src/regional_operations_domain.h
    src/self_recovery_domain.cpp
    src/raid_lifecycle.h
    src/raid_map_generation.cpp
    src/raid_hospital_outdoor.cpp
    src/raid_hospital_outdoor.h
    src/raid_road_blockade.cpp
    src/raid_map_generation.h
    src/raid_intelligence_domain.cpp
    src/raid_intelligence_domain.h
    src/raid_intelligence_types.h
    src/raid_rescue_domain.cpp
    src/raid_rescue_domain.h
    src/raid_action.cpp
    src/raid_action.h
    src/raid_session.cpp
    src/raid_session.h
    src/raid_settlement.cpp
    src/raid_settlement.h
    src/shot_resolution.cpp
    src/shot_resolution.h
    src/stash.cpp
    src/stash.h
    src/stable_random.h
    src/weapon_ammo_domain.cpp
    src/weapon_ammo_domain.h
    src/world_clock.cpp
    src/world_clock.h
    src/rect.h
    src/vec2.h
)
raidline_configure_library(raidline_domain)
target_include_directories(
    raidline_domain
    PRIVATE
    "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_link_libraries(
    raidline_domain
    PRIVATE
    nlohmann_json::nlohmann_json)
add_library(raidline::domain ALIAS raidline_domain)

add_library(raidline_simulation STATIC
    src/base_world_player_effects.cpp
    src/raid_grenade_runtime.cpp
    src/raid_grenade_runtime.h
    src/thrown_illumination_runtime.cpp
    src/thrown_illumination_runtime.h
    src/gameplay_world_grenade.cpp
    src/gameplay_world_fire_zone.cpp
    src/gameplay_world_proximity_alarm.cpp
    src/gameplay_world_noise_decoy.cpp
    src/raid_noise_decoy_runtime.cpp
    src/raid_noise_decoy_runtime.h
    src/world_melee_runtime.cpp
    src/world_melee_runtime.h
    src/raid_camera.cpp
    src/raid_camera.h
    src/base_defense_positions.cpp
    src/base_defense_positions.h
    src/base_defense_runtime.cpp
    src/fortification_runtime.cpp
    src/fortification_runtime.h
    src/base_defense_runtime.h
    src/animation.cpp
    src/animation.h
    src/base_world.cpp
    src/base_world.h
    src/home_region_layout.cpp
    src/home_region_layout.h
    src/collision.cpp
    src/collision.h
    src/enemy.cpp
    src/enemy.h
    src/enemy_ai.cpp
    src/enemy_ai.h
    src/enemy_attack.cpp
    src/enemy_attack.h
    src/enemy_attack_contact.h
    src/enemy_squad.cpp
    src/enemy_squad.h
    src/extraction_point.cpp
    src/extraction_point.h
    src/gameplay_input.h
    src/gameplay_world.cpp
    src/raid_urban_wildlife_habitat.cpp
    src/raid_urban_wildlife_habitat.h
    src/raid_urban_wildlife_runtime.cpp
    src/raid_urban_wildlife_runtime.h
    src/raid_fire_support_runtime.cpp
    src/gameplay_world_scavengers.cpp
    src/gameplay_world.h
    src/ground_item.cpp
    src/ground_item.h
    src/hit_resolution.cpp
    src/hit_resolution.h
    src/logical_ballistics.cpp
    src/logical_ballistics.h
    src/particle.cpp
    src/particle.h
    src/particle_system.cpp
    src/particle_system.h
    src/raid_tactical_map.cpp
    src/raid_tactical_map.h
    src/raid_space_query.cpp
    src/raid_space_query.h
    src/raid_space_spatial_index.cpp
    src/raid_space_spatial_index.h
    src/player.cpp
    src/player.h
    src/player_motion.h
    src/authored_weapon_pose.h
    src/authored_weapon_pose.cpp
    src/shot_feedback_presentation.cpp
    src/shot_feedback_presentation.h
    src/storage_cabinet.cpp
    src/storage_cabinet.h
    src/weapon_fire.cpp
    src/weapon_fire.h
    src/weapon_aim.cpp
    src/weapon_aim.h
    src/weapon_clear_gesture.cpp
    src/weapon_clear_gesture.h
    src/world_shooting_runtime.cpp
    src/world_shooting_runtime.h
)
raidline_configure_library(raidline_simulation)
target_link_libraries(raidline_simulation PUBLIC raidline::domain)
add_library(raidline::simulation ALIAS raidline_simulation)

add_library(raidline_services STATIC
    src/game_session_inventory_checkpoint.cpp
    src/game_session_ui_persistence.cpp
    src/profile_ui_persistence.h
    src/profile_ui_command.cpp
    src/profile_ui_command.h
    src/game_session_player_transition.cpp
    src/player_transition.h
    src/game_flow_ui_command.h
    src/profile_inventory_persistence.h
    src/game_session_player_context.cpp
    src/game_session_player_actions.cpp
    src/game_session_grenade.cpp
    src/game_session_backpack.cpp
    src/game_session_noise_decoy.cpp
    src/game_session_melee.cpp
    src/base_defense_checkpoint_writer.cpp
    src/base_defense_checkpoint_writer.h
    src/game_session_base_defense.cpp
    src/game_session_daily_checkpoint.cpp
    src/game_session_base_fortification.cpp
    src/base_defense_preparation.cpp
    src/base_fortification_placement.cpp
    src/base_fortification_placement.h
    src/first_raid_guidance.cpp
    src/first_raid_guidance.h
    src/base_facility_management.cpp
    src/base_facility_management.h
    src/game_flow.cpp
    src/game_flow_town.cpp
    src/game_flow.h
    src/game_session.cpp
    src/game_session_squad.cpp
    src/developer_test_range.cpp
    src/game_session.h
    src/raid_squad_save.cpp
    src/save_repository.cpp
    src/save_repository.h
    src/player_effects_serialization.h
)
raidline_configure_library(raidline_services)
target_link_libraries(
    raidline_services
    PUBLIC
    raidline::domain
    raidline::simulation
    Threads::Threads
    PRIVATE
    nlohmann_json::nlohmann_json)
add_library(raidline::services ALIAS raidline_services)

add_library(raidline_sdl_client STATIC
    src/raid_urban_wildlife_art.h
    src/raid_urban_wildlife_art.cpp
    src/authored_weapon_layer.h
    src/authored_weapon_layer.cpp
    src/raid_blood_vfx.cpp
    src/player_muzzle_vfx.cpp
    src/player_decorative_smoke.cpp
    src/explosion_smoke_c.cpp
    src/hybrid_ground_fire.cpp
    src/smoke_screen_vfx.cpp
    src/field_pixel_effects.cpp
    src/app_throwable.cpp
    src/app_raid_smoke.cpp
    src/app_raid_barrels.cpp
    src/app_raid_fire_zones.cpp
    src/app_melee.cpp
    src/app_base_defense.cpp
    src/app_base_fortification.cpp
    src/base_fortification_build_ui.h
    src/app.cpp
    src/app_home_town.cpp
    src/frontier_road_art.cpp
    src/frontier_surface_art.cpp
    src/authored_player_sprite.h
    src/app_weapon_optics.cpp
    src/ui_weapon_optic_view.cpp
    src/ui_weapon_optic_view.h
    src/ui_raid_illumination.cpp
    src/ui_weapon_flashlight.cpp
    src/ui_visibility_field.cpp
    src/ui_visibility_field.h
    src/ui_raid_visibility_v6.cpp
    src/ui_raid_visibility_v6.h
    src/ui_raid_illumination.h
    src/app_developer_range.cpp
    src/first_raid_ui.cpp
    src/app.h
    src/base_build_catalog_presentation.h
    src/base_build_camera.cpp
    src/base_build_camera.h
    src/base_operations_presentation.h
    src/developer_runtime_panel.h
    src/frame_pacing.cpp
    src/frame_pacing.h
    src/frame_performance.cpp
    src/frame_performance.h
    src/frame_timing.h
    src/game_audio.cpp
    src/game_audio.h
    src/input_system.cpp
    src/input_system.h
    src/inventory_interaction.cpp
    src/inventory_interaction.h
    src/pause_menu.h
    src/profile_container_presentation.cpp
    src/profile_container_presentation.h
    src/profile_inventory_interaction.cpp
    src/profile_inventory_interaction.h
    src/raid_pointer_capture.h
    src/raid_tactical_map_presentation.cpp
    src/raid_tactical_map_presentation.h
    src/sound_event.cpp
    src/sound_event.h
    src/texture.cpp
    src/texture.h
    src/ui_localization.cpp
    src/ui_localization.h
    src/ui_foundation.cpp
    src/ui_foundation.h
    src/ui_discrete_press.h
    src/app_ui_final.cpp
    src/app_raid_credential.cpp
    src/ui_item_details_presentation.cpp
    src/ui_item_details_presentation.h
    src/ui_raid_hud_presentation.cpp
    src/ui_raid_hud_presentation.h
    src/ui_base_management_presentation.cpp
    src/ui_base_management_presentation.h
    src/ui_base_defense_presentation.cpp
    src/ui_base_defense_presentation.h
    src/app_ui_foundation.cpp
    src/app_ui_weapon_components.cpp
    src/app_ui_regional_operations.cpp
    src/app_ui_raid_result.cpp
    src/app_ui_raid_field_trade.cpp
    src/app_ui_raid_fire_support.cpp
    src/app_ui_hospital_escort.cpp
    src/ui_raid_result_presentation.cpp
    src/ui_raid_result_presentation.h
    src/ui_regional_operations_presentation.cpp
    src/ui_regional_operations_presentation.h
    src/app_ui_lost_recovery.cpp
    src/ui_lost_recovery_presentation.cpp
    src/ui_lost_recovery_presentation.h
    src/app_ui_base_deployment.cpp
    src/app_ui_specialist_squad.cpp
    src/ui_base_deployment_presentation.cpp
    src/ui_base_deployment_presentation.h
    src/app_ui_base_allocation.cpp
    src/ui_base_allocation_presentation.cpp
    src/ui_base_allocation_presentation.h
    src/app_ui_base_dormitory.cpp
    src/ui_base_dormitory_presentation.cpp
    src/ui_base_dormitory_presentation.h
    src/app_ui_base_workshop.cpp
    src/app_ui_base_generator.cpp
    src/ui_base_workshop_presentation.cpp
    src/ui_base_workshop_presentation.h
    src/app_ui_base_medical.cpp
    src/ui_base_medical_presentation.cpp
    src/ui_base_medical_presentation.h
    src/ui_gunsmith_art.cpp
    src/ui_weapon_components_presentation.cpp
    src/ui_weapon_components_presentation.h
    src/app_ui_base_supply.cpp
    src/ui_base_supply_presentation.cpp
    src/ui_base_supply_presentation.h
    src/ui_item_context_presentation.cpp
    src/ui_item_context_presentation.h
    src/ui_quick_wheel_backdrop.cpp
    src/ui_quick_wheel_presentation.cpp
    src/ui_quick_wheel_presentation.h
    src/ui_pixel_font.cpp
    src/ui_text_renderer.cpp
    src/ui_text_renderer.h
    src/ui_field_canvas.cpp
    src/ui_field_canvas.h
    src/app_field_kit.cpp
    src/app_weapon_details.cpp
)
find_package(Freetype REQUIRED)
raidline_configure_library(raidline_sdl_client)
target_compile_definitions(raidline_sdl_client PRIVATE $<$<CONFIG:Debug>:RAIDLINE_LIGHTING_DEBUG_CONSOLE>)
target_link_libraries(
    raidline_sdl_client
    PUBLIC
    raidline::services
    SDL3::SDL3
    PRIVATE
    raidline_rml_renderer
    Freetype::Freetype
    fmt::fmt
    nlohmann_json::nlohmann_json
    SDL3_image::SDL3_image)
if(WIN32)
    target_link_libraries(raidline_sdl_client PRIVATE gdi32)
endif()
add_library(raidline::sdl_client ALIAS raidline_sdl_client)

set(RAIDLINE_PRODUCTION_TARGETS
    raidline_domain
    raidline_simulation
    raidline_services
    raidline_sdl_client)

raidline_assert_unique_compiled_sources(${RAIDLINE_PRODUCTION_TARGETS})
raidline_assert_no_sdl_includes(raidline_domain)
raidline_assert_no_sdl_includes(raidline_simulation)

add_executable(Project_Raidline src/main.cpp)
raidline_configure_executable(Project_Raidline)
target_link_libraries(Project_Raidline PRIVATE raidline::sdl_client)

# Keep the whole runtime package in sync on incremental builds, including
# imported art whose modification time may predate the current executable.
set(sync_playtest_assets "${CMAKE_CURRENT_BINARY_DIR}/sync-playtest-assets-$<CONFIG>.cmake")
file(GENERATE OUTPUT "${sync_playtest_assets}" CONTENT
    "file(GLOB_RECURSE assets LIST_DIRECTORIES false RELATIVE \"${CMAKE_CURRENT_SOURCE_DIR}/assets\" \"${CMAKE_CURRENT_SOURCE_DIR}/assets/*\")
foreach(asset IN LISTS assets)
    configure_file(\"${CMAKE_CURRENT_SOURCE_DIR}/assets/\${asset}\" \"$<TARGET_FILE_DIR:Project_Raidline>/assets/\${asset}\" COPYONLY)
endforeach()
")
add_custom_target(raidline_player_motion_assets
    COMMAND ${CMAKE_COMMAND} -P "${sync_playtest_assets}" VERBATIM)
add_dependencies(Project_Raidline raidline_player_motion_assets)
add_executable(HospitalOutdoorInspect tools/hospital_outdoor_inspect.cpp)
raidline_configure_executable(HospitalOutdoorInspect)
target_link_libraries(HospitalOutdoorInspect PRIVATE raidline::services nlohmann_json::nlohmann_json)

add_executable(RaidlineContinuityProfileVerify EXCLUDE_FROM_ALL tools/verify_continuity_profile.cpp)
raidline_configure_executable(RaidlineContinuityProfileVerify)
target_link_libraries(RaidlineContinuityProfileVerify PRIVATE raidline::services nlohmann_json::nlohmann_json)

enable_testing()
include(GoogleTest)

function(raidline_add_test target source module)
    if(NOT ARGC EQUAL 3 OR NOT source MATCHES "^tests/.+\\.cpp$")
        message(
            FATAL_ERROR
            "raidline_add_test accepts one tests/*.cpp source and one "
            "production module; tests must not compile business source.")
    endif()

    add_executable(${target} ${source})
    raidline_configure_executable(${target})
    target_link_libraries(
        ${target}
        PRIVATE
        GTest::gtest_main
        ${module})
    if(target STREQUAL "BaseDefensePerformanceTest" OR target STREQUAL "BaseDailyCheckpointTest"
       OR target STREQUAL "FortificationRuntimeTest" OR target STREQUAL "RaidLightConeVisibilityTest" OR target STREQUAL "WeaponLightTest"
       OR target STREQUAL "NoiseDecoyTest" OR target STREQUAL "GrenadePerformanceTest"
       OR target STREQUAL "RunnerInfectedPerformanceTest"
       OR target STREQUAL "WeaponHandlingPerformanceTest"
       OR target STREQUAL "RaidFireSupportRuntimeTest"
       OR target STREQUAL "NightVisionRuntimeTest"
       OR target STREQUAL "RaidFreightRuntimeTest"
       OR target STREQUAL "PlayerInventoryLatencyTest")
        # Timing gates need an isolated CPU/allocator, not competition with
        # the concurrent 128-seed map validation and other test processes.
        gtest_discover_tests(${target} PROPERTIES RUN_SERIAL TRUE)
    else()
        gtest_discover_tests(${target})
    endif()
endfunction()

raidline_add_test(TemporaryDirectoryTest tests/test_temp_directory.cpp raidline::domain)
target_link_libraries(TemporaryDirectoryTest PRIVATE Threads::Threads)
raidline_add_test(HealthTest tests/test_health.cpp raidline::domain)
raidline_add_test(BaseWishExpeditionTest tests/test_base_wish_expedition.cpp raidline::services)
raidline_add_test(HomeFoundingTest tests/test_home_founding.cpp raidline::services)
raidline_add_test(WeaponSupplyProjectionTest tests/test_weapon_supply_projection.cpp raidline::services)
raidline_add_test(FirstRaidGuidanceTest tests/test_first_raid_guidance.cpp raidline::services)
raidline_add_test(FirstRaidLifecycleTest tests/test_first_raid_lifecycle.cpp raidline::services)
raidline_add_test(RaidFieldIntelligenceTradeTest tests/test_raid_field_intelligence_trade.cpp raidline::services)
raidline_add_test(
    CombatDamageDomainTest
    tests/test_combat_damage_domain.cpp
    raidline::domain)
raidline_add_test(
    ProfileCombatDomainTest
    tests/test_profile_combat_domain.cpp
    raidline::domain)
raidline_add_test(
    MedicalDomainTest
    tests/test_medical_domain.cpp
    raidline::domain)
raidline_add_test(
    InputSystemTest
    tests/test_input_system.cpp
    raidline::sdl_client)
raidline_add_test(
    FrameTimingTest
    tests/test_frame_timing.cpp
    raidline::sdl_client)
raidline_add_test(
    FramePerformanceTest
    tests/test_frame_performance.cpp
    raidline::sdl_client)
raidline_add_test(
    FramePacingTest
    tests/test_frame_pacing.cpp
    raidline::sdl_client)
raidline_add_test(
    DeveloperRuntimePanelTest
    tests/test_developer_runtime_panel.cpp
    raidline::sdl_client)
raidline_add_test(
    GameAudioTest
    tests/test_game_audio.cpp
    raidline::sdl_client)
raidline_add_test(
    UiLocalizationTest
    tests/test_ui_localization.cpp
    raidline::sdl_client)
raidline_add_test(
    ProfileContainerPresentationTest
    tests/test_profile_container_presentation.cpp
    raidline::sdl_client)
target_compile_definitions(
    GameAudioTest
    PRIVATE
    RAIDLINE_SOURCE_ASSET_DIR="${CMAKE_CURRENT_SOURCE_DIR}/assets")
raidline_add_test(PlayerTest tests/test_player.cpp raidline::simulation)
raidline_add_test(PlayerMotionAtlasTest tests/test_player_motion_atlas.cpp raidline::sdl_client)
target_link_libraries(PlayerMotionAtlasTest PRIVATE nlohmann_json::nlohmann_json)
raidline_add_test(AuthoredWeaponPoseTest tests/test_authored_weapon_pose.cpp raidline::services)
raidline_add_test(AuthoredWeaponLayerTest tests/test_authored_weapon_layer.cpp raidline::sdl_client)
target_sources(AuthoredWeaponLayerTest PRIVATE
    tests/test_player_decorative_smoke.cpp
    tests/test_explosion_smoke_c.cpp
    tests/test_smoke_screen_vfx.cpp)
target_link_libraries(AuthoredWeaponLayerTest PRIVATE nlohmann_json::nlohmann_json)
raidline_add_test(
    WeaponFireTest
    tests/test_weapon_fire.cpp
    raidline::simulation)
raidline_add_test(
    WeaponAimTest
    tests/test_weapon_aim.cpp
    raidline::simulation)
raidline_add_test(
    ShotResolutionTest
    tests/test_shot_resolution.cpp
    raidline::domain)
raidline_add_test(
    ShotFeedbackPresentationTest
    tests/test_shot_feedback_presentation.cpp
    raidline::simulation)
raidline_add_test(
    LogicalBallisticsTest
    tests/test_logical_ballistics.cpp
    raidline::simulation)
raidline_add_test(
    CollisionTest
    tests/test_collision.cpp
    raidline::simulation)
raidline_add_test(EnemyTest tests/test_enemy.cpp raidline::simulation)
raidline_add_test(
    EnemyAttackTest
    tests/test_enemy_attack.cpp
    raidline::simulation)
raidline_add_test(
    EnemyAiTest
    tests/test_enemy_ai.cpp
    raidline::simulation)
raidline_add_test(
    EnemySquadTest
    tests/test_enemy_squad.cpp
    raidline::simulation)
raidline_add_test(
    HitResolutionTest
    tests/test_hit_resolution.cpp
    raidline::simulation)
raidline_add_test(
    GameplayWorldTest
    tests/test_gameplay_world.cpp
    raidline::simulation)
raidline_add_test(
    RaidFireSupportRuntimeTest
    tests/test_raid_fire_support_runtime.cpp
    raidline::simulation)
raidline_add_test(
    RaidSpaceQueryTest
    tests/test_raid_space_query.cpp
    raidline::simulation)
raidline_add_test(
    RaidSpaceBlockerIndexTest
    tests/test_raid_space_spatial_index.cpp
    raidline::simulation)
raidline_add_test(
    StorageCabinetTest
    tests/test_storage_cabinet.cpp
    raidline::simulation)
raidline_add_test(
    LootTableTest
    tests/test_loot_table.cpp
    raidline::domain)
raidline_add_test(
    RaidSessionTest
    tests/test_raid_session.cpp
    raidline::domain)
raidline_add_test(
    RaidMapGenerationTest
    tests/test_raid_map_generation.cpp
    raidline::domain)
raidline_add_test(
    RaidCameraTest
    tests/test_raid_camera.cpp
    raidline::simulation)
raidline_add_test(
    BaseBuildCameraTest
    tests/test_base_build_camera.cpp
    raidline::sdl_client)
raidline_add_test(
    BaseBuildCatalogPresentationTest
    tests/test_base_build_catalog_presentation.cpp
    raidline::sdl_client)
raidline_add_test(
    BaseOperationsPresentationTest
    tests/test_base_operations_presentation.cpp
    raidline::sdl_client)
raidline_add_test(
    RaidTacticalMapPresentationTest
    tests/test_raid_tactical_map_presentation.cpp
    raidline::sdl_client)
raidline_add_test(
    RaidSettlementTest
    tests/test_raid_settlement.cpp
    raidline::domain)
raidline_add_test(
    GameSessionTest
    tests/test_game_session.cpp
    raidline::services)
raidline_add_test(
    BaseFacilityManagementTest
    tests/test_base_facility_management.cpp
    raidline::services)
raidline_add_test(
    AlphaExtractionSessionTest
    tests/test_alpha_extraction_session.cpp
    raidline::services)
raidline_add_test(
    AlphaHardeningTest
    tests/test_alpha_hardening.cpp
    raidline::services)
raidline_add_test(
    PersistentSessionTest
    tests/test_persistent_session.cpp
    raidline::services)
raidline_add_test(
    GameFlowTest
    tests/test_game_flow.cpp
    raidline::services)
raidline_add_test(
    ExtractionPointTest
    tests/test_extraction_point.cpp
    raidline::simulation)
raidline_add_test(TextureTest tests/test_texture.cpp raidline::sdl_client)
raidline_add_test(
    AnimationTest
    tests/test_animation.cpp
    raidline::simulation)
raidline_add_test(
    ParticleTest
    tests/test_particle.cpp
    raidline::simulation)
raidline_add_test(
    ParticleSystemTest
    tests/test_particle_system.cpp
    raidline::simulation)
raidline_add_test(
    ContentRegistryTest
    tests/test_content_registry.cpp
    raidline::domain)
raidline_add_test(
    ProfileStateTest
    tests/test_profile_state.cpp
    raidline::domain)
raidline_add_test(RaidSceneContainerTest tests/test_raid_scene_containers.cpp raidline::services)
raidline_add_test(RaidFreightRuntimeTest tests/test_raid_freight_runtime.cpp raidline::services)
raidline_add_test(RaidFreightDomainTest tests/test_raid_freight_domain.cpp raidline::services)
raidline_add_test(RaidFuelRuntimeTest tests/test_raid_fuel_runtime.cpp raidline::services)
raidline_add_test(RaidFuelDomainTest tests/test_raid_fuel_domain.cpp raidline::services)
raidline_add_test(RaidCorpseSearchTest tests/test_raid_corpse_search.cpp raidline::services)
raidline_add_test(RaidCredentialDataTest tests/test_raid_credential_data.cpp raidline::services)
raidline_add_test(RaidCredentialRuntimeTest tests/test_raid_credential_runtime.cpp raidline::services)
raidline_add_test(RaidCredentialExtractionTest tests/test_raid_credential_extraction.cpp raidline::services)
raidline_add_test(RaidCredentialSessionTest tests/test_raid_credential_session.cpp raidline::sdl_client)
raidline_add_test(RaidIndoorVisibilityTest tests/test_raid_indoor_visibility.cpp raidline::services)
raidline_add_test(RaidIndoorVisibilityUiTest tests/test_raid_indoor_visibility_ui.cpp raidline::sdl_client)
raidline_add_test(RaidLightConeVisibilityTest tests/test_raid_light_cone_visibility.cpp raidline::services)
raidline_add_test(RaidLightConeVisibilityUiTest tests/test_raid_light_cone_visibility_ui.cpp raidline::sdl_client)
raidline_add_test(RaidSceneContainerUiTest tests/test_raid_scene_container_ui.cpp raidline::sdl_client)
raidline_add_test(RaidFreightUiTest tests/test_raid_freight_ui.cpp raidline::sdl_client)
raidline_add_test(PointerContinuityUiTest tests/test_pointer_continuity_ui.cpp raidline::sdl_client)
raidline_add_test(
    InventoryDomainTest
    tests/test_inventory_domain.cpp
    raidline::domain)
raidline_add_test(
    EconomyDomainTest
    tests/test_economy_domain.cpp
    raidline::domain)
raidline_add_test(
    BaseResourceDomainTest
    tests/test_base_resource_domain.cpp
    raidline::domain)
raidline_add_test(
    BasePopulationDomainTest
    tests/test_base_population_domain.cpp
    raidline::domain)
raidline_add_test(
    BaseResidentMedicalDomainTest
    tests/test_base_resident_medical_domain.cpp
    raidline::domain)
raidline_add_test(
    BaseManufacturingDomainTest
    tests/test_base_manufacturing_domain.cpp
    raidline::domain)
raidline_add_test(
    BaseEmergencyPowerDomainTest
    tests/test_base_emergency_power_domain.cpp
    raidline::domain)
raidline_add_test(
    FieldMedicalSuppliesTest
    tests/test_base_field_medical_supplies.cpp
    raidline::sdl_client)
raidline_add_test(
    FieldMedicalSaveTest
    tests/test_field_medical_save.cpp
    raidline::services)
raidline_add_test(
    BaseWorkforceDomainTest
    tests/test_base_workforce_domain.cpp
    raidline::domain)
raidline_add_test(
    BaseMoraleDomainTest
    tests/test_base_morale_domain.cpp
    raidline::domain)
raidline_add_test(
    BaseConstructionDomainTest
    tests/test_base_construction_domain.cpp
    raidline::domain)
raidline_add_test(
    BaseMigrationDomainTest
    tests/test_base_migration_domain.cpp
    raidline::domain)
raidline_add_test(
    BaseGroundDomainTest
    tests/test_base_ground_domain.cpp
    raidline::domain)
raidline_add_test(
    HomePerimeterDomainTest
    tests/test_home_perimeter_domain.cpp
    raidline::domain)
raidline_add_test(
    BaseFacilityLayoutDomainTest
    tests/test_base_facility_layout_domain.cpp
    raidline::domain)
raidline_add_test(
    BaseSiteFeatureDomainTest
    tests/test_base_site_feature_domain.cpp
    raidline::domain)
raidline_add_test(
    BaseSiegeDomainTest
    tests/test_base_siege_domain.cpp
    raidline::domain)
raidline_add_test(BaseDefenseDomainTest tests/test_base_defense_domain.cpp raidline::services)
raidline_add_test(BaseFortificationTest tests/test_base_fortification.cpp raidline::services)
raidline_add_test(BaseFortificationPlacementTest tests/test_base_fortification_placement.cpp raidline::services)
raidline_add_test(BaseDailyFortificationTest tests/test_base_daily_fortification.cpp raidline::services)
raidline_add_test(BaseDefenseOwnershipTest tests/test_base_defense_ownership.cpp raidline::services)
raidline_add_test(BaseAutoFortificationTest tests/test_base_auto_fortification.cpp raidline::services)
raidline_add_test(BaseDefenseRuntimeTest tests/test_base_defense_runtime.cpp raidline::simulation)
raidline_add_test(FortificationRuntimeTest tests/test_fortification_runtime.cpp raidline::simulation)
raidline_add_test(EnemyLifecycleContractTest tests/test_enemy_lifecycle_contract.cpp raidline::services)
raidline_add_test(EnemyAttackContactTest tests/test_enemy_attack_contact.cpp raidline::simulation)
raidline_add_test(EnemyCombatContractTest tests/test_enemy_combat_contract.cpp raidline::services)
raidline_add_test(NavigationRefreshSelectionTest tests/test_navigation_refresh_selection.cpp raidline::simulation)
raidline_add_test(BaseDefenseCheckpointWriterTest tests/test_base_defense_checkpoint_writer.cpp raidline::services)
raidline_add_test(BaseDailyCheckpointTest tests/test_base_daily_checkpoint.cpp raidline::services)
raidline_add_test(BaseDefenseSessionTest tests/test_base_defense_session.cpp raidline::services)
raidline_add_test(BaseSiegeUiTest tests/test_base_siege_ui.cpp raidline::sdl_client)
raidline_add_test(FortificationBuildUiTest tests/test_fortification_build_ui.cpp raidline::sdl_client)
raidline_add_test(BaseDefensePerformanceTest tests/test_base_defense_performance.cpp raidline::services)
raidline_add_test(
    RaidRescueDomainTest
    tests/test_raid_rescue_domain.cpp
    raidline::domain)
raidline_add_test(
    BaseServiceDomainTest
    tests/test_base_service_domain.cpp
    raidline::domain)
raidline_add_test(
    BaseMedicalServiceDomainTest
    tests/test_base_medical_service_domain.cpp
    raidline::domain)
raidline_add_test(
    WorldClockTest
    tests/test_world_clock.cpp
    raidline::domain)
raidline_add_test(
    WeaponAmmoDomainTest
    tests/test_weapon_ammo_domain.cpp
    raidline::domain)
raidline_add_test(
    MaintenanceDomainTest
    tests/test_maintenance_domain.cpp
    raidline::domain)
raidline_add_test(
    RaidActionTest
    tests/test_raid_action.cpp
    raidline::domain)
raidline_add_test(
    RaidLifecycleTest
    tests/test_raid_lifecycle.cpp
    raidline::domain)
raidline_add_test(
    LostRaidDomainTest
    tests/test_lost_raid_domain.cpp
    raidline::domain)
raidline_add_test(
    LoadoutProgressionTest
    tests/test_loadout_progression.cpp
    raidline::domain)
raidline_add_test(
    RecoveryTaskDomainTest
    tests/test_recovery_task_domain.cpp
    raidline::domain)
raidline_add_test(
    SelfRecoveryDomainTest
    tests/test_self_recovery_domain.cpp
    raidline::services) # Also verifies recovery ownership across save/reload.
raidline_add_test(
    RegionalOperationsDomainTest
    tests/test_regional_operations_domain.cpp
    raidline::domain)
raidline_add_test(
    RaidIntelligenceDomainTest
    tests/test_raid_intelligence_domain.cpp
    raidline::domain)
raidline_add_test(
    RaidTacticalMapTest
    tests/test_raid_tactical_map.cpp
    raidline::simulation)
raidline_add_test(
    BaseWorldTest
    tests/test_base_world.cpp
    raidline::simulation)
raidline_add_test(
    HomeRegionLayoutTest
    tests/test_home_region_layout.cpp
    raidline::simulation)
raidline_add_test(
    WeaponClearGestureTest
    tests/test_weapon_clear_gesture.cpp
    raidline::simulation)
raidline_add_test(
    RaidSquadDomainTest
    tests/raid_squad_domain_test.cpp
    raidline::services)
raidline_add_test(
    RaidSquadSaveTest
    tests/test_raid_squad_save.cpp
    raidline::services)
raidline_add_test(
    SaveRepositoryTest
    tests/test_save_repository.cpp
    raidline::services)
if(MSVC)
    # Schema60 ownership variants expand this existing large save test beyond
    # the legacy COFF section limit. Keep all cases and Debug instrumentation.
    target_compile_options(SaveRepositoryTest PRIVATE /bigobj)
    # App owns the live game state and can exceed the normal COFF debug section limit.
    set_property(SOURCE src/app.cpp APPEND PROPERTY COMPILE_OPTIONS /bigobj)
    # Full MSVC debug information for the save schema also exceeds the COFF limit.
    set_property(SOURCE src/save_repository.cpp APPEND PROPERTY COMPILE_OPTIONS /bigobj)
endif()
raidline_add_test(
    ChestRigLayoutTest
    tests/test_chest_rig_layout.cpp
    raidline::services)
raidline_add_test(
    QuickWheelBackdropTest
    tests/test_quick_wheel_backdrop.cpp
    raidline::sdl_client)
file(TO_CMAKE_PATH
    "${CMAKE_CURRENT_SOURCE_DIR}/assets"
    RAIDLINE_SOURCE_ASSET_DIR)
target_compile_definitions(
    ContentRegistryTest
    PRIVATE
    "RAIDLINE_SOURCE_ASSET_DIR=\"${RAIDLINE_SOURCE_ASSET_DIR}\"")
raidline_add_test(
    ItemDefinitionTest
    tests/test_item_definition.cpp
    raidline::domain)
raidline_add_test(
    ItemInstanceTest
    tests/test_item_instance.cpp
    raidline::domain)
raidline_add_test(
    GroundItemTest
    tests/test_ground_item.cpp
    raidline::simulation)
raidline_add_test(
    GridInventoryTest
    tests/test_grid_inventory.cpp
    raidline::domain)
raidline_add_test(
    InventoryTransferTest
    tests/test_inventory_transfer.cpp
    raidline::domain)
raidline_add_test(
    InventoryInteractionTest
    tests/test_inventory_interaction.cpp
    raidline::sdl_client)
raidline_add_test(
    MouseInventoryInteractionTest
    tests/test_mouse_inventory_interaction.cpp
    raidline::sdl_client)
raidline_add_test(
    ProfileInventoryInteractionTest
    tests/test_profile_inventory_interaction.cpp
    raidline::sdl_client)

# Apply per-case timing isolation after GoogleTest's generated discovery files.
# TEST_INCLUDE_FILES / <target>_TESTS preserve the CMake 3.15 baseline; TEST_FILTER
# would require 3.22 or isolating the entire functional GameplayWorld test target.
set_property(DIRECTORY APPEND PROPERTY TEST_INCLUDE_FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/GameplayTimingTests.cmake")

raidline_add_test(WeaponComponentsTest tests/test_weapon_components.cpp raidline::services)
raidline_add_test(WeaponLightTest tests/test_weapon_light.cpp raidline::services)
raidline_add_test(NightVisionRuntimeTest tests/test_night_vision_runtime.cpp raidline::services)
raidline_add_test(NightVisionUiTest tests/test_night_vision_ui.cpp raidline::sdl_client)
raidline_add_test(NightVisionDomainTest tests/test_night_vision_domain.cpp raidline::services)
raidline_add_test(NoiseDecoyTest tests/test_noise_decoy.cpp raidline::services)
raidline_add_test(NoiseDecoyUiTest tests/test_noise_decoy_ui.cpp raidline::sdl_client)
raidline_add_test(MeleeAttackTest tests/test_melee_attack.cpp raidline::services)
raidline_add_test(MeleeInventoryUiTest tests/test_melee_inventory_ui.cpp raidline::sdl_client)
raidline_add_test(WeaponLightUiTest tests/test_weapon_light_ui.cpp raidline::sdl_client)

raidline_add_test(WeaponInventoryUiTest tests/test_weapon_inventory_ui.cpp raidline::sdl_client)

raidline_add_test(ArmoredInfectedTest tests/test_armored_infected.cpp raidline::services)

raidline_add_test(DeveloperRangeTest tests/test_developer_test_range.cpp raidline::services)
raidline_add_test(ContinuousPlaytestAssetsTest tests/test_continuous_playtest_assets.cpp raidline::sdl_client)
add_dependencies(ContinuousPlaytestAssetsTest Project_Raidline)
raidline_add_test(FrontierRoadArtTest tests/test_frontier_road_art.cpp raidline::sdl_client)
raidline_add_test(RaidUrbanWildlifeHabitatTest tests/test_raid_urban_wildlife_habitat.cpp raidline::simulation)
raidline_add_test(RaidUrbanWildlifeRuntimeTest tests/test_raid_urban_wildlife_runtime.cpp raidline::simulation)
raidline_add_test(RaidUrbanWildlifeIntegrationTest tests/test_raid_urban_wildlife_integration.cpp raidline::simulation)
raidline_add_test(RaidUrbanWildlifeArtTest tests/test_raid_urban_wildlife_art.cpp raidline::sdl_client)
target_compile_definitions(
    RaidUrbanWildlifeArtTest
    PRIVATE
    RAIDLINE_SOURCE_ASSET_DIR="${CMAKE_CURRENT_SOURCE_DIR}/assets")
raidline_add_test(DeveloperRangeUiTest tests/test_developer_range_ui.cpp raidline::sdl_client)
raidline_add_test(UiFoundationTest tests/test_ui_foundation.cpp raidline::sdl_client)
raidline_add_test(InventoryPresentationUiTest tests/test_inventory_presentation_ui.cpp raidline::sdl_client)
raidline_add_test(UiItemContextTest tests/test_ui_item_context.cpp raidline::sdl_client)
raidline_add_test(UiQuickWheelTest tests/test_ui_quick_wheel.cpp raidline::sdl_client)
raidline_add_test(UiBaseSupplyTest tests/test_ui_base_supply.cpp raidline::sdl_client)
raidline_add_test(UiWeaponComponentsTest tests/test_ui_weapon_components.cpp raidline::sdl_client)
# The offscreen startup regression uses the actual assets deployed beside the game.
add_dependencies(UiWeaponComponentsTest Project_Raidline)
raidline_add_test(UiBaseMedicalTest tests/test_ui_base_medical.cpp raidline::sdl_client)
raidline_add_test(StashPagesTest tests/test_stash_pages.cpp raidline::domain)

raidline_add_test(UiBaseWorkshopTest tests/test_ui_base_workshop.cpp raidline::sdl_client)
raidline_add_test(UiBaseDormitoryTest tests/test_ui_base_dormitory.cpp raidline::sdl_client)

raidline_add_test(UiBaseAllocationTest tests/test_ui_base_allocation.cpp raidline::sdl_client)
raidline_add_test(UiBaseDeploymentTest tests/test_ui_base_deployment.cpp raidline::sdl_client)
if(MSVC)
    target_compile_options(UiBaseDeploymentTest PRIVATE /bigobj)
endif()
raidline_add_test(UiLostRecoveryTest tests/test_ui_lost_recovery.cpp raidline::sdl_client)
raidline_add_test(UiRegionalOperationsTest tests/test_ui_regional_operations.cpp raidline::sdl_client)
raidline_add_test(UiRaidResultTest tests/test_ui_raid_result.cpp raidline::sdl_client)
raidline_add_test(UiItemDetailsTest tests/test_ui_item_details.cpp raidline::sdl_client)
raidline_add_test(UiFinalConsolidationTest tests/test_ui_final_consolidation.cpp raidline::sdl_client)
raidline_add_test(UiFinalContainersTest tests/test_ui_final_containers.cpp raidline::sdl_client)
raidline_add_test(UiRaidHudTest tests/test_ui_raid_hud.cpp raidline::sdl_client)
raidline_add_test(UiBaseManagementTest tests/test_ui_base_management.cpp raidline::sdl_client)

raidline_add_test(WeaponSuppressorAcousticsTest tests/test_weapon_suppressor_acoustics.cpp raidline::services)
raidline_add_test(WeaponSuppressorSaveTest tests/test_weapon_suppressor_save.cpp raidline::services)
raidline_add_test(WeaponSuppressorRuntimeTest tests/test_weapon_suppressor_runtime.cpp raidline::services)
raidline_add_test(GrenadeDomainTest tests/test_grenade_domain.cpp raidline::services)
raidline_add_test(ThrownIlluminationTest tests/test_thrown_illumination.cpp raidline::services)
raidline_add_test(RaidCarryWeightTest tests/test_raid_carry_weight.cpp raidline::services)
raidline_add_test(RaidBackpackDomainTest tests/test_raid_backpack_domain.cpp raidline::services)
raidline_add_test(GrenadeRuntimeTest tests/test_grenade_runtime.cpp raidline::services)
raidline_add_test(GrenadeSessionTest tests/test_grenade_session.cpp raidline::services)
raidline_add_test(GrenadePerformanceTest tests/test_grenade_performance.cpp raidline::services)
raidline_add_test(GrenadeUiTest tests/test_grenade_ui.cpp raidline::sdl_client)
raidline_add_test(GrenadeSaveTest tests/test_grenade_save.cpp raidline::services)
raidline_add_test(GrenadeCorpseRuntimeTest tests/test_grenade_corpse_runtime.cpp raidline::services)
raidline_add_test(GrenadeMovementTest tests/test_grenade_movement.cpp raidline::services)
raidline_add_test(RunnerInfectedDomainTest tests/test_runner_infected_domain.cpp raidline::domain)
raidline_add_test(RunnerInfectedSaveTest tests/test_runner_infected_save.cpp raidline::services)
raidline_add_test(RunnerInfectedRuntimeTest tests/test_runner_infected_runtime.cpp raidline::services)
raidline_add_test(RunnerInfectedUiTest tests/test_runner_infected_ui.cpp raidline::sdl_client)
raidline_add_test(RunnerInfectedPerformanceTest tests/test_runner_infected_performance.cpp raidline::services)
raidline_add_test(RunnerInfectedVisibilityEquivalenceTest tests/test_runner_infected_visibility_equivalence.cpp raidline::simulation)

raidline_add_test(RaidWeaponHandlingDomainTest tests/test_raid_weapon_handling_domain.cpp raidline::domain)
raidline_add_test(WeaponHandlingRuntimeTest tests/test_weapon_handling_runtime.cpp raidline::services)
raidline_add_test(WeaponHandlingSaveTest tests/test_weapon_handling_save.cpp raidline::services)
raidline_add_test(WeaponHandlingInputTest tests/test_weapon_handling_input.cpp raidline::sdl_client)
raidline_add_test(UiMagazineWheelTest tests/test_ui_magazine_wheel.cpp raidline::sdl_client)
raidline_add_test(WeaponHandlingPerformanceTest tests/test_weapon_handling_performance.cpp raidline::services)
raidline_add_test(WorldWeaponActivityDomainTest tests/test_world_weapon_activity_domain.cpp raidline::domain)
raidline_add_test(InventoryUiPersistenceTest tests/test_inventory_ui_persistence.cpp raidline::services)
raidline_add_test(UiFeedbackLayoutTest tests/test_ui_feedback_layout.cpp raidline::sdl_client)
raidline_add_test(SaveEnvelopeProofTest tests/test_save_envelope_proof.cpp raidline::services)
raidline_add_test(PlayerSystemsV3SaveTest tests/test_player_systems_v3_save.cpp raidline::services)
raidline_add_test(PlayerInventoryLatencyTest tests/test_player_inventory_latency.cpp raidline::sdl_client)
raidline_add_test(BasePlayerSystemsTest tests/test_base_player_systems.cpp raidline::simulation)
raidline_add_test(WorldWeaponActivityRuntimeTest tests/test_world_weapon_activity_runtime.cpp raidline::services)
raidline_add_test(ProfileUiCommandTest tests/test_profile_ui_command.cpp raidline::services)
raidline_add_test(ProfileUiPersistenceTest tests/test_profile_ui_persistence.cpp raidline::services)

raidline_add_test(RaidArmedScavengersRuntimeTest tests/test_raid_armed_scavengers_runtime.cpp raidline::simulation)
raidline_add_test(RaidArmedScavengersDomainTest tests/raid_armed_scavenger_domain_test.cpp raidline::services)
