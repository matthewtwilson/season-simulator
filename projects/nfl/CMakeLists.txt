add_library(nfl_lib STATIC
    simulator.h
    src/simulator.cpp
)
target_include_directories(nfl_lib PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(nfl_lib PUBLIC common)

set(EXECUTABLE_NAME "nfl")

add_executable(${EXECUTABLE_NAME}
    src/main.cpp
)

target_include_directories(${EXECUTABLE_NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(${EXECUTABLE_NAME} PRIVATE nfl_lib)
