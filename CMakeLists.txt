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
function(raidline_assert_unique_compiled_sources folder)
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
                    "Source ${source} belongs to both "
                    "${existing_owner} and ${target}.")
            endif()

            list(APPEND seen_sources "${source_key}")
            list(APPEND seen_owners "${target}")
        endforeach()
    endforeach()

    # Globs are an independent census only. Source membership stays explicit.
    if(folder STREQUAL "tests")
        file(GLOB_RECURSE expected_sources RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}"
            CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/tests/*.cpp")
    else()
        file(GLOB expected_sources RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}"
            CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp")
        list(REMOVE_ITEM expected_sources "src/main.cpp")
    endif()

    set(owned_sources ${seen_sources})
    list(SORT expected_sources)
    list(SORT owned_sources)

    if(NOT expected_sources STREQUAL owned_sources)
        set(missing_sources ${expected_sources})
        set(unexpected_sources ${owned_sources})

        foreach(source IN LISTS owned_sources)
            list(REMOVE_ITEM missing_sources "${source}")
        endforeach()
        foreach(source IN LISTS expected_sources)
            list(REMOVE_ITEM unexpected_sources "${source}")
        endforeach()

        message(
            FATAL_ERROR
            "Each checked ${folder} source must belong to exactly one target. "
            "Missing: ${missing_sources}; unexpected: "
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
    src/base_emergency_power_contract.h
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
    src/content_registry_reader.cpp
    src/content_registry_maps.cpp
    src/content_registry_items.cpp
    src/content_registry_contracts.cpp
    src/content_registry_base.cpp
    src/content_registry.h
    src/definition_id.h
    src/health_system.h
    src/home_perimeter_domain.cpp
    src/home_perimeter_domain.h
    src/town_needs.cpp
    src/town_needs.h
    src/economy_domain.cpp
    src/economy_domain.h
    src/inventory_domain.cpp
    src/inventory_domain.h
    src/inventory_ownership.h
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
    src/player_survival.cpp
    src/home_town_supply.cpp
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
    src/profile_validation_raid.cpp
    src/profile_validation_layout.cpp
    src/profile_validation_encounters.cpp
    src/profile_validation_assets.cpp
    src/profile_validation.cpp
    src/profile_fingerprint.cpp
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
    src/gun_ammo.cpp
    src/gun_catalog.cpp
    src/gun_presets.cpp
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
    src/gameplay_world_update.cpp
    src/gameplay_world_presentation.cpp
    src/gameplay_world_observation.cpp
    src/gameplay_world_inventory.cpp
    src/gameplay_world_geometry.cpp
    src/gameplay_world_enemies.cpp
    src/gameplay_world_encounters.cpp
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
    src/game_flow_supply.cpp
    src/game_flow.h
    src/game_session.cpp
    src/equipment_access.h
    src/game_session_event.h
    src/game_session_raid_interactions.cpp
    src/raid_search.h
    src/raid_search.cpp
    src/game_session_player_equipment.cpp
    src/game_session_persistence.cpp
    src/game_session_developer_tuning.cpp
    src/game_session_base_time.cpp
    src/game_session_base_daily.cpp
    src/game_session_base_commands.cpp
    src/game_session_squad.cpp
    src/developer_test_range.cpp
    src/game_session.h
    src/raid_squad_save.cpp
    src/save_repository.cpp
    src/save_profile_writer.cpp
    src/save_profile_reader.cpp
    src/save_envelope_contract.cpp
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
    src/search_box_art.cpp
    src/app_environment.cpp
    src/vfx_wind.cpp
    src/vfx_motes.cpp
    src/vfx_ignition.cpp
    src/vfx_fire_bottle.cpp
    src/vfx_fire_light.cpp
    src/vfx_flare.cpp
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
    src/app_world_presentation.cpp
    src/app_view_support.cpp
    src/app_update.cpp
    src/app_tactical_map.cpp
    src/app_raid_visibility.cpp
    src/app_raid_scene.cpp
    src/app_raid_search.cpp
    src/app_profile_render.cpp
    src/app_navigation.cpp
    src/app_item_details.cpp
    src/app_inventory_render.cpp
    src/app_inventory_presentation.cpp
    src/app_inventory_pointer.cpp
    src/app_inventory_layout.cpp
    src/app_inventory_actions.cpp
    src/app_events.cpp
    src/app_developer_hud.cpp
    src/app_controls.cpp
    src/app_base_update.cpp
    src/app_base_scene.cpp
    src/app_base_construction.cpp
    src/app_home_town.cpp
    src/app_armament.cpp
    src/town_survival_art.cpp
    src/ui_town_survival.cpp
    src/vfx_town_survival.cpp
    src/town_survival_sound.cpp
    src/town_supply_art.cpp
    src/town_supply_weather.cpp
    src/app_home_supply.cpp
    src/town_supply_sound.cpp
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
    src/ui_deployment_board.cpp
    src/ui_deployment_board.h
    src/ui_deployment_kit.cpp
    src/ui_deployment_kit.h
    src/ui_deployment_paint.cpp
    src/ui_deployment_paint.h
    src/ui_deployment_scene.cpp
    src/ui_deployment_scene.h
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
    src/ui_native_gun.cpp
    src/app_gun_presets.cpp
    src/ui_gun_presets.cpp
    src/ui_gunsmith_art.cpp
    src/ui_weapon_components_presentation.cpp
    src/ui_weapon_components_presentation.h
    src/app_ui_base_supply.cpp
    src/app_town_needs.cpp
    src/ui_town_needs.cpp
    src/ui_town_needs.h
    src/ui_merchant.cpp
    src/ui_merchant.h
    src/ui_merchant_layout.cpp
    src/ui_merchant_layout.h
    src/ui_merchant_paint.cpp
    src/ui_merchant_paint.h
    src/ui_merchant_projection.cpp
    src/ui_merchant_projection.h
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
    src/ui_raid_search.cpp
    src/ui_raid_search_marks.cpp
    src/ui_raid_search.h
    src/ui_field_canvas.cpp
    src/ui_field_canvas.h
    src/ui_field_ledger.h
    src/app_field_kit.cpp
    src/ui_field_item_info.cpp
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

raidline_assert_unique_compiled_sources(src ${RAIDLINE_PRODUCTION_TARGETS})
raidline_assert_no_sdl_includes(raidline_domain)
raidline_assert_no_sdl_includes(raidline_simulation)

add_executable(Project_Raidline src/main.cpp)
raidline_configure_executable(Project_Raidline)
target_link_libraries(Project_Raidline PRIVATE raidline::sdl_client)

# Keep the whole runtime package in sync on incremental builds, including
# imported art whose modification time may predate the current executable.
set(sync_playtest_assets "${CMAKE_CURRENT_BINARY_DIR}/sync-playtest-assets-$<CONFIG>.cmake")
file(GENERATE OUTPUT "${sync_playtest_assets}" CONTENT
    "if(CMAKE_VERSION VERSION_GREATER_EQUAL 3.26)
    execute_process(COMMAND \"${CMAKE_COMMAND}\" -E copy_directory_if_different
        \"${CMAKE_CURRENT_SOURCE_DIR}/assets\" \"$<TARGET_FILE_DIR:Project_Raidline>/assets\"
        COMMAND_ERROR_IS_FATAL ANY)
    return()
endif()
file(GLOB_RECURSE assets LIST_DIRECTORIES false RELATIVE \"${CMAKE_CURRENT_SOURCE_DIR}/assets\" \"${CMAKE_CURRENT_SOURCE_DIR}/assets/*\")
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

if(MSVC)
    set_property(SOURCE src/save_profile_reader.cpp src/save_profile_writer.cpp APPEND PROPERTY COMPILE_OPTIONS /bigobj)
endif()
include(cmake/RaidlineBuildSpeed.cmake)
include(cmake/RaidlineTests.cmake)
target_sources(ClientUiTests PRIVATE tests/test_app_home_supply.cpp)
target_sources(ClientUiTests PRIVATE tests/test_town_armament_search.cpp)
target_sources(ClientUiTests PRIVATE tests/test_app_armament.cpp)
target_sources(BaseUiTests PRIVATE tests/test_town_armament_art.cpp)
target_sources(BaseUiTests PRIVATE tests/test_town_supply_art.cpp tests/test_town_supply_weather.cpp)
target_sources(GameAudioTest PRIVATE tests/test_town_supply_sound.cpp)
target_sources(BaseServiceTests PRIVATE tests/test_home_town_first_supply.cpp tests/test_player_survival.cpp)
target_sources(BaseSimulationTests PRIVATE tests/test_home_town_supply_space.cpp)
target_sources(SessionServiceTests PRIVATE tests/test_home_town_supply_flow.cpp)

# Include late additions as well as each group's initial discovery sources.
get_property(raidline_test_targets DIRECTORY PROPERTY RAIDLINE_TEST_TARGETS)
raidline_assert_unique_compiled_sources(tests ${raidline_test_targets})
