find_package(Threads REQUIRED)

add_library(common STATIC
    common/cli.h
    common/conference.h
    common/config.h
    common/division.h
    common/game.h
    common/playoffs.h
    common/simulator.h
    common/team.h
    common/tiebreaker.h
    common/src/cli.cpp
    common/src/conference.cpp
    common/src/config.cpp
    common/src/division.cpp
    common/src/game.cpp
    common/src/playoffs.cpp
    common/src/simulator.cpp
    common/src/team.cpp
    common/src/tiebreaker.cpp
)

# Make sure these libraries are available to dependents
target_include_directories(common PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(common PUBLIC Threads::Threads)
