cmake_minimum_required(VERSION 3.20)
project(estudos VERSION 1.0.0 LANGUAGES CXX)

include(CTest)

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

if(BUILD_TESTING)
    add_executable(estudos_database_tests
        tests/database_test.cpp
        src/database.cpp
        src/date.cpp
    )
    target_include_directories(estudos_database_tests PRIVATE include)
    target_link_libraries(estudos_database_tests PRIVATE SQLite::SQLite3)
    target_compile_options(estudos_database_tests PRIVATE
        -Wall -Wextra -Wpedantic -Wconversion -Wshadow
    )
    add_test(NAME estudos_daily_tasks COMMAND estudos_database_tests daily_tasks)
    add_test(NAME estudos_study_history COMMAND estudos_database_tests study_history)
    add_test(NAME estudos_legacy_migration COMMAND estudos_database_tests legacy_migration)
    add_test(NAME estudos_task_validation COMMAND estudos_database_tests task_validation)
endif()
