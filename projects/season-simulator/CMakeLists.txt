set(EXECUTABLE_NAME "season-simulator")

add_executable(${EXECUTABLE_NAME}
    src/main.cpp
)

target_link_libraries(${EXECUTABLE_NAME} PRIVATE common)
