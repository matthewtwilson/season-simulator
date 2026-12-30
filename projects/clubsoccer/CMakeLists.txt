add_library(clubsoccer_lib STATIC
    simulator.h
    src/simulator.cpp
)
target_include_directories(clubsoccer_lib PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(clubsoccer_lib PUBLIC common)

set(EXECUTABLE_NAME "clubsoccer")

add_executable(${EXECUTABLE_NAME}
    src/main.cpp
)

target_include_directories(${EXECUTABLE_NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(${EXECUTABLE_NAME} PRIVATE clubsoccer_lib)
