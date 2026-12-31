include(FetchContent)

find_package(Catch2 3 QUIET)
if(NOT Catch2_FOUND)
    FetchContent_Declare(
        Catch2
        GIT_REPOSITORY https://github.com/catchorg/Catch2.git
        GIT_TAG        v3.8.1
        GIT_SHALLOW    TRUE
    )
    FetchContent_MakeAvailable(Catch2)
    list(APPEND CMAKE_MODULE_PATH "${catch2_SOURCE_DIR}/extras")
endif()

include(Catch)

add_executable(unit_tests
    unit/test_cli.cpp
    unit/test_config.cpp
    unit/test_division_conference.cpp
    unit/test_game.cpp
    unit/test_playoffs.cpp
    unit/test_simulator.cpp
    unit/test_team.cpp
    unit/test_tiebreaker.cpp
)
target_link_libraries(unit_tests PRIVATE
    common
    Catch2::Catch2WithMain
)
catch_discover_tests(unit_tests
    TEST_PREFIX "unit::"
    DISCOVERY_MODE PRE_TEST
)

add_executable(acceptance_tests
    acceptance/test_base_acceptance.cpp
    acceptance/test_clubsoccer_acceptance.cpp
    acceptance/test_json_and_threads_acceptance.cpp
    acceptance/test_nfl_acceptance.cpp
    acceptance/test_nhl_acceptance.cpp
    acceptance/test_playoffs_acceptance.cpp
)
target_link_libraries(acceptance_tests PRIVATE
    common
    Catch2::Catch2WithMain
)
target_compile_definitions(acceptance_tests PRIVATE
    SEASON_SIMULATOR_EXE_PATH="$<TARGET_FILE:season-simulator>"
    PROJECT_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
add_dependencies(acceptance_tests season-simulator)
catch_discover_tests(acceptance_tests
    TEST_PREFIX "acceptance::"
    DISCOVERY_MODE PRE_TEST
)
