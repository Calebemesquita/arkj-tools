cmake_minimum_required(VERSION 3.20)
project(estudos VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Curses REQUIRED)
find_package(SQLite3 REQUIRED)

add_executable(estudos
    src/main.cpp
    src/collector.cpp
    src/date.cpp
    src/database.cpp
    src/dashboard.cpp
    src/terminal_ui.cpp
)
target_include_directories(estudos PRIVATE include ${CURSES_INCLUDE_DIRS})
target_link_libraries(estudos PRIVATE SQLite::SQLite3 ${CURSES_LIBRARIES})
target_compile_options(estudos PRIVATE
    -Wall -Wextra -Wpedantic -Wconversion -Wshadow
)

install(TARGETS estudos RUNTIME DESTINATION bin)
