# CTest includes this file after discovery. Keep each case in its own process.
set(raidline_timed_lists "@raidline_timed_lists@")
foreach(test_list IN LISTS raidline_timed_lists)
    foreach(case IN LISTS ${test_list})
        if(case MATCHES "PerformanceTest[.]|LatencyTest[.]|Within.*Budget|StayBelowSubstepBudget|Keep.*Budget|MeetUnchanged3msBudget|Measures|ReportsDense|Within3ms|Original3msGate"
           OR case MATCHES "^QuickWheelBackdropTest[.]ReusedTargetsHaveBoundedMeasuredSoftwareComposeCost$"
           OR case MATCHES "^RaidCarryWeightTest[.]CachedReadsStayCheapWithLargeWarehouse$"
           OR case MATCHES "^RaidMapGenerationTest[.]ProceduralMapIsDeterministicAndConnected$"
           OR case MATCHES "^RaidFreightRuntimeTest[.](BreachFromEast|ObservationAndTransfer)")
            set_tests_properties("${case}" PROPERTIES RUN_SERIAL TRUE)
        endif()
    endforeach()
endforeach()
unset(raidline_timed_lists)
