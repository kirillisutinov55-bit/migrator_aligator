cmake_minimum_required(VERSION 3.22)
project(SqliteMigrator VERSION 1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

find_package(Qt6 6.5 REQUIRED COMPONENTS Core)
qt_standard_project_setup()
include(CTest)

set(sqlite_archive "${CMAKE_CURRENT_SOURCE_DIR}/third_party/sqlite-amalgamation-3550000.zip")
file(SHA256 "${sqlite_archive}" sqlite_hash)
if(NOT sqlite_hash STREQUAL "c3408626159420e3096ff78825648787eb92e3e1250ecbae1ea096cfeb1fd782")
    message(FATAL_ERROR "SQLite archive checksum mismatch")
endif()
set(sqlite_dir "${CMAKE_CURRENT_BINARY_DIR}/sqlite-amalgamation-3550000")
if(NOT EXISTS "${sqlite_dir}/sqlite3.c" OR NOT EXISTS "${sqlite_dir}/sqlite3.h")
    file(ARCHIVE_EXTRACT INPUT "${sqlite_archive}" DESTINATION "${CMAKE_CURRENT_BINARY_DIR}")
endif()

qt_add_executable(sqlite-migrator
    src/main.cpp
    src/database.cpp src/database.h
    src/migrations.cpp src/migrations.h
    "${sqlite_dir}/sqlite3.c"
    migrator_resources.qrc
)
file(GLOB_RECURSE migration_sql CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/migrations/*.sql")
set_source_files_properties(${migration_sql} PROPERTIES HEADER_FILE_ONLY TRUE)
target_sources(sqlite-migrator PRIVATE ${migration_sql})
source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${migration_sql})
set_target_properties(sqlite-migrator PROPERTIES AUTORCC ON)
target_include_directories(sqlite-migrator PRIVATE src "${sqlite_dir}")
target_compile_definitions(sqlite-migrator PRIVATE SQLITE_OMIT_LOAD_EXTENSION SQLITE_DQS=0)
target_link_libraries(sqlite-migrator PRIVATE Qt6::Core)
if(UNIX)
    find_package(Threads REQUIRED)
    target_link_libraries(sqlite-migrator PRIVATE Threads::Threads m)
endif()

if(BUILD_TESTING)
    find_package(Qt6 6.5 REQUIRED COMPONENTS Test)
    target_sources(sqlite-migrator PRIVATE tests/migrator_test.cpp)
    target_link_libraries(sqlite-migrator PRIVATE Qt6::Test)
    target_compile_definitions(sqlite-migrator PRIVATE
        MIGRATOR_SELF_TEST
        MIGRATOR_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
    )
    add_test(NAME migrations COMMAND sqlite-migrator --self-test -o -,txt)
    if(WIN32)
        set_tests_properties(migrations PROPERTIES
            ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    endif()
endif()
