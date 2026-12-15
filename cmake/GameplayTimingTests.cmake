# CTest includes this file after discovery. Keep each case in its own process.
set(raidline_timed_lists "@raidline_timed_lists@")
foreach(test_list IN LISTS raidline_timed_lists)
    foreach(case IN LISTS ${test_list})
        if(case MATCHES "PerformanceTest[.]|LatencyTest[.]|Within.*Budget|StayBelowSubstepBudget|Keep.*Budget|MeetUnchanged3msBudget|Measures|ReportsDense|Within3ms|Original3msGate"
           OR case MATCHES "^QuickWheelBackdropTest[.]ReusedTargetsHaveBoundedMeasuredSoftwareComposeCost$"
           OR case MATCHES "^RaidCarryWeightTest[.]CachedReadsStayCheapWithLargeWarehouse$"
           OR case MATCHES "^RaidMapGenerationTest[.]ProceduralMapIsDeterministicAndConnected$"
           OR case MATCHES "^RaidFreightRuntimeTest[.](BreachFromEast|ObservationAndTransfer)")
            set_tests_properties("${case}" PROPERTIES RUN_SERIAL TRUE LABELS raidline_timing)
        endif()
    endforeach()
endforeach()
unset(raidline_timed_lists)

# Start the long tail early on a fresh runner. Costs are scheduling hints
# from the #244 runs, not timeouts. Do not split the cross-seed assertions.
set(raidline_all_lists "@raidline_all_lists@")
foreach(test_list IN LISTS raidline_all_lists)
    foreach(case IN LISTS ${test_list})
        if(case MATCHES "^RaidLifecycleTest[.]FrontierResourceEcologyRemainsValid")
            set_tests_properties("${case}" PROPERTIES COST 200)
        elseif(case MATCHES "AcrossSeeds$|VariesByRaidSeed$|PhysicalStagesCommitAtBoundaries|SideObjectsFollowVisibility|^RaidSearchLockTest[.]ReleaseAndFailure|DarkRoomReplaysLights"
               OR case MATCHES "^UiWeaponComponentsTest[.](FullWarehouseRejects|PreviewChangedWithout|ThreeWindowSizes)")
            set_tests_properties("${case}" PROPERTIES COST 40)
        endif()
    endforeach()
endforeach()
unset(raidline_all_lists)
