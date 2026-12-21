# Group tests by subsystem so they can share one production-library link.
# Compile each test source separately and keep CTest's per-case process isolation.
function(raidline_add_tests target module)
    cmake_parse_arguments(PARSE_ARGV 2 TEST "TIMED" "" "SOURCES")
    if(NOT TEST_SOURCES OR TEST_UNPARSED_ARGUMENTS OR NOT TARGET ${module})
        message(FATAL_ERROR "Invalid Raidline test registration for ${target}")
    endif()
    foreach(source IN LISTS TEST_SOURCES)
        if(NOT source MATCHES "^tests/.+\\.cpp$")
            message(FATAL_ERROR "Test executables must link production modules, not compile their source")
        endif()
    endforeach()

    if(TARGET raidline_test_runtime)
        set(VCPKG_APPLOCAL_DEPS OFF)
    endif()
    add_executable(${target} ${TEST_SOURCES})
    if(TARGET raidline_test_runtime)
        add_dependencies(${target} raidline_test_runtime)
    endif()
    raidline_configure_executable(${target})
    raidline_test_compile_setup(${target})
    # Individual fixtures read JSON directly, including independent domain
    # binaries. Do not rely on unrelated vcpkg packages sharing an include path.
    target_link_libraries(${target} PRIVATE GTest::gtest_main ${module} nlohmann_json::nlohmann_json)
    # Windows runners can spend >5s starting a freshly linked binary for listing.
    # This timeout applies only to --gtest_list_tests, never to a test or its budget.
    # A stale filter can produce a successful process with no test executed.
    # Use CTest's property in POST_BUILD and PRE_TEST, leaving argv intact.
    gtest_discover_tests(${target} DISCOVERY_TIMEOUT 30
        PROPERTIES FAIL_REGULAR_EXPRESSION "Running 0 tests from 0 test suites")
    set_property(DIRECTORY APPEND PROPERTY RAIDLINE_TEST_TARGETS "${target}")
    set_property(DIRECTORY APPEND PROPERTY RAIDLINE_ALL_LISTS "${target}_TESTS")
    if(TEST_TIMED)
        set_property(DIRECTORY APPEND PROPERTY RAIDLINE_TIMED_LISTS "${target}_TESTS")
    endif()
endfunction()

raidline_add_tests(AuthoredWeaponLayerTest raidline::sdl_client SOURCES
    tests/test_authored_weapon_layer.cpp
    tests/test_player_decorative_smoke.cpp
    tests/test_explosion_smoke_c.cpp
    tests/test_vfx_ignition.cpp
    tests/test_vfx_fire_bottle.cpp
    tests/test_vfx_fire_light.cpp
    tests/test_vfx_flare.cpp
    tests/test_vfx_wind.cpp
    tests/test_vfx_motes.cpp
    tests/test_smoke_screen_vfx.cpp)

raidline_add_tests(BaseDailyCheckpointTest raidline::services TIMED SOURCES tests/test_base_daily_checkpoint.cpp)

raidline_add_tests(BaseDefensePerformanceTest raidline::services TIMED SOURCES tests/test_base_defense_performance.cpp)

raidline_add_tests(BaseDomainTests raidline::domain SOURCES
    tests/test_economy_domain.cpp
    tests/test_town_needs.cpp
    tests/test_base_resource_domain.cpp
    tests/test_base_population_domain.cpp
    tests/test_base_resident_medical_domain.cpp
    tests/test_base_manufacturing_domain.cpp
    tests/test_base_emergency_power_domain.cpp
    tests/test_base_workforce_domain.cpp
    tests/test_base_morale_domain.cpp
    tests/test_base_construction_domain.cpp
    tests/test_base_migration_domain.cpp
    tests/test_base_ground_domain.cpp
    tests/test_home_perimeter_domain.cpp
    tests/test_base_facility_layout_domain.cpp
    tests/test_base_site_feature_domain.cpp
    tests/test_base_siege_domain.cpp
    tests/test_base_service_domain.cpp
    tests/test_base_medical_service_domain.cpp
    tests/test_maintenance_domain.cpp)

raidline_add_tests(BaseServiceTests raidline::services SOURCES
    tests/test_base_wish_expedition.cpp
    tests/test_home_founding.cpp
    tests/test_home_town_armament.cpp
    tests/test_base_facility_management.cpp
    tests/test_base_defense_domain.cpp
    tests/test_base_fortification.cpp
    tests/test_base_fortification_placement.cpp
    tests/test_base_daily_fortification.cpp
    tests/test_base_auto_fortification.cpp
    tests/test_enemy_combat_contract.cpp
    tests/test_base_defense_checkpoint_writer.cpp
    tests/test_base_defense_session.cpp)

raidline_add_tests(BaseSimulationTests raidline::simulation SOURCES
    tests/test_base_defense_runtime.cpp
    tests/test_base_world.cpp
    tests/test_home_region_layout.cpp
    tests/test_base_player_systems.cpp)

raidline_add_tests(BaseUiTests raidline::sdl_client SOURCES
    tests/test_base_build_camera.cpp
    tests/test_base_build_catalog_presentation.cpp
    tests/test_base_operations_presentation.cpp
    tests/test_base_field_medical_supplies.cpp
    tests/test_base_siege_ui.cpp
    tests/test_fortification_build_ui.cpp
    tests/test_ui_base_supply.cpp
    tests/test_merchant_app.cpp
    tests/test_ui_town_needs.cpp
    tests/test_ui_gun_presets.cpp
    tests/test_ui_native_gun.cpp
    tests/test_ui_merchant.cpp
    tests/test_ui_merchant_projection.cpp
    tests/test_ui_base_medical.cpp
    tests/test_ui_base_workshop.cpp
    tests/test_ui_base_dormitory.cpp
    tests/test_ui_base_allocation.cpp
    tests/test_ui_regional_operations.cpp
    tests/test_ui_base_management.cpp)

raidline_add_tests(ClientUiTests raidline::sdl_client SOURCES
    tests/test_input_system.cpp
    tests/test_developer_runtime_panel.cpp
    tests/test_ui_localization.cpp
    tests/test_texture.cpp
    tests/test_noise_decoy_ui.cpp
    tests/test_ui_foundation.cpp
    tests/test_ui_lost_recovery.cpp
    tests/test_ui_final_consolidation.cpp
    tests/test_ui_feedback_layout.cpp)

raidline_add_tests(CombatServiceTests raidline::services TIMED SOURCES
    tests/test_weapon_supply_projection.cpp
    tests/test_authored_weapon_pose.cpp
    tests/test_weapon_components.cpp
    tests/test_night_vision_domain.cpp
    tests/test_melee_attack.cpp
    tests/test_armored_infected.cpp
    tests/test_developer_test_range.cpp
    tests/test_weapon_suppressor_acoustics.cpp
    tests/test_weapon_suppressor_runtime.cpp
    tests/test_grenade_domain.cpp
    tests/test_thrown_illumination.cpp
    tests/test_grenade_runtime.cpp
    tests/test_grenade_session.cpp
    tests/test_grenade_corpse_runtime.cpp
    tests/test_grenade_movement.cpp
    tests/test_runner_infected_runtime.cpp
    tests/test_weapon_handling_runtime.cpp)

raidline_add_tests(CombatSimulationTests raidline::simulation SOURCES
    tests/test_player.cpp
    tests/test_weapon_fire.cpp
    tests/test_weapon_aim.cpp
    tests/test_shot_feedback_presentation.cpp
    tests/test_logical_ballistics.cpp
    tests/test_enemy.cpp
    tests/test_enemy_attack.cpp
    tests/test_enemy_ai.cpp
    tests/test_enemy_squad.cpp
    tests/test_hit_resolution.cpp
    tests/test_animation.cpp
    tests/test_particle.cpp
    tests/test_particle_system.cpp
    tests/test_enemy_attack_contact.cpp
    tests/test_weapon_clear_gesture.cpp
    tests/test_runner_infected_visibility_equivalence.cpp
    tests/test_raid_armed_scavengers_runtime.cpp)

raidline_add_tests(ContentRegistryTest raidline::domain SOURCES tests/test_content_registry.cpp)

raidline_add_tests(ContinuousPlaytestAssetsTest raidline::sdl_client SOURCES tests/test_continuous_playtest_assets.cpp)

raidline_add_tests(FortificationRuntimeTest raidline::simulation TIMED SOURCES tests/test_fortification_runtime.cpp)

raidline_add_tests(FrameDiagnosticsTests raidline::sdl_client SOURCES
    tests/test_frame_timing.cpp
    tests/test_frame_performance.cpp
    tests/test_frame_pacing.cpp)

raidline_add_tests(GameAudioTest raidline::sdl_client SOURCES tests/test_game_audio.cpp)

raidline_add_tests(GameplayWorldTest raidline::simulation TIMED SOURCES tests/test_gameplay_world.cpp)

raidline_add_tests(GrenadePerformanceTest raidline::services TIMED SOURCES tests/test_grenade_performance.cpp)

raidline_add_tests(HealthTest raidline::domain SOURCES tests/test_health.cpp)

raidline_add_tests(GunAmmoTest raidline::services TIMED SOURCES tests/test_gun_ammo.cpp tests/test_gun_presets.cpp)
raidline_add_tests(InventoryDomainTests raidline::domain SOURCES
    tests/test_profile_state.cpp
    tests/test_inventory_domain.cpp
    tests/test_gun_catalog.cpp
    tests/test_weapon_ammo_domain.cpp
    tests/test_loadout_progression.cpp
    tests/test_item_definition.cpp
    tests/test_item_instance.cpp
    tests/test_grid_inventory.cpp
    tests/test_inventory_transfer.cpp
    tests/test_stash_pages.cpp)

raidline_add_tests(InventoryUiTests raidline::sdl_client TIMED SOURCES
    tests/test_profile_container_presentation.cpp
    tests/test_quick_wheel_backdrop.cpp
    tests/test_inventory_interaction.cpp
    tests/test_mouse_inventory_interaction.cpp
    tests/test_profile_inventory_interaction.cpp
    tests/test_melee_inventory_ui.cpp
    tests/test_weapon_inventory_ui.cpp
    tests/test_inventory_presentation_ui.cpp
    tests/test_ui_item_context.cpp
    tests/test_ui_quick_wheel.cpp
    tests/test_ui_item_details.cpp
    tests/test_ui_final_containers.cpp
    tests/test_ui_magazine_wheel.cpp)

raidline_add_tests(NightVisionRuntimeTest raidline::services TIMED SOURCES tests/test_night_vision_runtime.cpp)

raidline_add_tests(NoiseDecoyTest raidline::services TIMED SOURCES tests/test_noise_decoy.cpp)

raidline_add_tests(PersistenceServiceTests raidline::services SOURCES
    tests/test_alpha_hardening.cpp
    tests/test_base_defense_ownership.cpp
    tests/test_persistent_session.cpp
    tests/test_field_medical_save.cpp
    tests/test_raid_squad_save.cpp
    tests/test_weapon_suppressor_save.cpp
    tests/test_grenade_save.cpp
    tests/test_runner_infected_save.cpp
    tests/test_weapon_handling_save.cpp
    tests/test_inventory_ui_persistence.cpp
    tests/test_save_envelope_proof.cpp
    tests/test_player_systems_v3_save.cpp
    tests/test_profile_ui_command.cpp
    tests/test_profile_ui_persistence.cpp)

raidline_add_tests(PlayerInventoryLatencyTest raidline::sdl_client TIMED SOURCES tests/test_player_inventory_latency.cpp)

raidline_add_tests(PlayerMotionAtlasTest raidline::sdl_client SOURCES tests/test_player_motion_atlas.cpp)

raidline_add_tests(RaidDomainTests raidline::domain TIMED SOURCES
    tests/test_combat_damage_domain.cpp
    tests/test_profile_combat_domain.cpp
    tests/test_medical_domain.cpp
    tests/test_shot_resolution.cpp
    tests/test_loot_table.cpp
    tests/test_raid_session.cpp
    tests/test_raid_map_generation.cpp
    tests/test_raid_settlement.cpp
    tests/test_raid_rescue_domain.cpp
    tests/test_world_clock.cpp
    tests/test_raid_action.cpp
    tests/test_raid_lifecycle.cpp
    tests/test_lost_raid_domain.cpp
    tests/test_recovery_task_domain.cpp
    tests/test_regional_operations_domain.cpp
    tests/test_raid_intelligence_domain.cpp
    tests/test_runner_infected_domain.cpp
    tests/test_raid_weapon_handling_domain.cpp
    tests/test_world_weapon_activity_domain.cpp)

raidline_add_tests(RaidFireSupportRuntimeTest raidline::simulation TIMED SOURCES tests/test_raid_fire_support_runtime.cpp)

raidline_add_tests(RaidFreightRuntimeTest raidline::services TIMED SOURCES tests/test_raid_freight_runtime.cpp)

raidline_add_tests(RaidLightConeVisibilityTest raidline::services TIMED SOURCES tests/test_raid_light_cone_visibility.cpp)

raidline_add_tests(RaidScenarioServiceTests raidline::services SOURCES
    tests/test_raid_field_intelligence_trade.cpp
    tests/test_raid_scene_containers.cpp
    tests/test_raid_search_session.cpp
    tests/test_raid_search_opened.cpp
    tests/test_raid_search_locks.cpp
    tests/test_raid_freight_domain.cpp
    tests/test_raid_fuel_runtime.cpp
    tests/test_raid_fuel_domain.cpp
    tests/test_raid_corpse_search.cpp
    tests/test_raid_credential_data.cpp
    tests/test_raid_credential_runtime.cpp
    tests/test_raid_credential_extraction.cpp
    tests/test_raid_indoor_visibility.cpp
    tests/test_enemy_lifecycle_contract.cpp)

raidline_add_tests(RaidUiTests raidline::sdl_client SOURCES
    tests/test_raid_tactical_map_presentation.cpp
    tests/test_raid_credential_session.cpp
    tests/test_raid_indoor_visibility_ui.cpp
    tests/test_raid_light_cone_visibility_ui.cpp
    tests/test_raid_scene_container_ui.cpp
    tests/test_ui_raid_search.cpp
    tests/test_world_environment.cpp
    tests/test_world_search_integration.cpp
    tests/test_raid_freight_ui.cpp
    tests/test_pointer_continuity_ui.cpp
    tests/test_night_vision_ui.cpp
    tests/test_weapon_light_ui.cpp
    tests/test_frontier_road_art.cpp
    tests/test_developer_range_ui.cpp
    tests/test_ui_raid_result.cpp
    tests/test_ui_raid_hud.cpp
    tests/test_grenade_ui.cpp
    tests/test_runner_infected_ui.cpp
    tests/test_weapon_handling_input.cpp)

raidline_add_tests(RaidUrbanWildlifeArtTest raidline::sdl_client SOURCES tests/test_raid_urban_wildlife_art.cpp)

raidline_add_tests(RaidWorldSimulationTests raidline::simulation SOURCES
    tests/test_collision.cpp
    tests/test_raid_space_query.cpp
    tests/test_raid_space_spatial_index.cpp
    tests/test_storage_cabinet.cpp
    tests/test_raid_camera.cpp
    tests/test_extraction_point.cpp
    tests/test_navigation_refresh_selection.cpp
    tests/test_raid_tactical_map.cpp
    tests/test_ground_item.cpp
    tests/test_raid_urban_wildlife_habitat.cpp
    tests/test_raid_urban_wildlife_runtime.cpp
    tests/test_raid_urban_wildlife_integration.cpp)

raidline_add_tests(RunnerInfectedPerformanceTest raidline::services TIMED SOURCES tests/test_runner_infected_performance.cpp)

raidline_add_tests(SaveRepositoryTest raidline::services SOURCES tests/test_save_repository.cpp)

raidline_add_tests(SessionServiceTests raidline::services TIMED SOURCES
    tests/test_first_raid_guidance.cpp
    tests/test_first_raid_lifecycle.cpp
    tests/test_game_session.cpp
    tests/test_alpha_extraction_session.cpp
    tests/test_game_flow.cpp
    tests/test_self_recovery_domain.cpp
    tests/raid_squad_domain_test.cpp
    tests/test_chest_rig_layout.cpp
    tests/test_world_weapon_activity_runtime.cpp
    tests/test_raid_carry_weight.cpp
    tests/test_raid_backpack_domain.cpp
    tests/raid_armed_scavenger_domain_test.cpp)

raidline_add_tests(TemporaryDirectoryTest raidline::domain SOURCES tests/test_temp_directory.cpp)

raidline_add_tests(UiBaseDeploymentTest raidline::sdl_client SOURCES tests/test_ui_base_deployment.cpp)
raidline_add_tests(UiDeploymentBoardTest raidline::sdl_client SOURCES tests/test_ui_deployment_board.cpp)

raidline_add_tests(UiWeaponComponentsTest raidline::sdl_client SOURCES tests/test_ui_weapon_components.cpp)

raidline_add_tests(WeaponHandlingPerformanceTest raidline::services TIMED SOURCES tests/test_weapon_handling_performance.cpp)

raidline_add_tests(WeaponLightTest raidline::services TIMED SOURCES tests/test_weapon_light.cpp)

# Keep fixture-specific options on their original targets.
target_link_libraries(TemporaryDirectoryTest PRIVATE Threads::Threads)
file(TO_CMAKE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/assets" RAIDLINE_SOURCE_ASSET_DIR)
foreach(target IN ITEMS ContentRegistryTest GameAudioTest RaidUrbanWildlifeArtTest)
    target_compile_definitions(${target} PRIVATE "RAIDLINE_SOURCE_ASSET_DIR=\"${RAIDLINE_SOURCE_ASSET_DIR}\"")
endforeach()
# These clients read their assets relative to the test executable. A targeted
# test build needs the same runtime inputs as the game, without a game link.
foreach(target IN ITEMS AuthoredWeaponLayerTest BaseUiTests ClientUiTests ContinuousPlaytestAssetsTest
                        InventoryUiTests RaidUiTests UiWeaponComponentsTest)
    add_dependencies(${target} raidline_player_motion_assets)
endforeach()
if(MSVC)
    target_compile_options(SaveRepositoryTest PRIVATE /bigobj)
    target_compile_options(UiBaseDeploymentTest PRIVATE /bigobj)
    target_compile_options(UiDeploymentBoardTest PRIVATE /bigobj)
endif()

# Run wall-clock cases alone without serialising their functional neighbours.
get_property(raidline_timed_lists DIRECTORY PROPERTY RAIDLINE_TIMED_LISTS)
get_property(raidline_all_lists DIRECTORY PROPERTY RAIDLINE_ALL_LISTS)
configure_file("${CMAKE_CURRENT_LIST_DIR}/GameplayTimingTests.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/RaidlineTiming.cmake" @ONLY)
set_property(DIRECTORY APPEND PROPERTY TEST_INCLUDE_FILES
    "${CMAKE_CURRENT_BINARY_DIR}/RaidlineTiming.cmake")
