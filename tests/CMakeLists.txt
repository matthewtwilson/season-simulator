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
    unit/test_team.cpp
    unit/test_game.cpp
    unit/test_division_conference.cpp
    unit/test_simulator.cpp
)
target_link_libraries(unit_tests PRIVATE
    common
    nfl_lib
    clubsoccer_lib
    Catch2::Catch2WithMain
)
target_include_directories(unit_tests PRIVATE
    "${CMAKE_SOURCE_DIR}/projects"
)
catch_discover_tests(unit_tests
    TEST_PREFIX "unit::"
    DISCOVERY_MODE PRE_TEST
)

add_executable(acceptance_tests
    acceptance/test_base_acceptance.cpp
    acceptance/test_nfl_acceptance.cpp
    acceptance/test_clubsoccer_acceptance.cpp
)
target_link_libraries(acceptance_tests PRIVATE
    common
    nfl_lib
    clubsoccer_lib
    Catch2::Catch2WithMain
)
target_include_directories(acceptance_tests PRIVATE
    "${CMAKE_SOURCE_DIR}/projects"
)
target_compile_definitions(acceptance_tests PRIVATE
    BASE_EXE_PATH="$<TARGET_FILE:base>"
    NFL_EXE_PATH="$<TARGET_FILE:nfl>"
    CLUBSOCCER_EXE_PATH="$<TARGET_FILE:clubsoccer>"
    PROJECT_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
add_dependencies(acceptance_tests base nfl clubsoccer)
catch_discover_tests(acceptance_tests
    TEST_PREFIX "acceptance::"
    DISCOVERY_MODE PRE_TEST
)
