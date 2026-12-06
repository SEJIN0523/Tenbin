cmake_minimum_required(VERSION 3.21)

project(Tenbin
    VERSION 0.1.0
    DESCRIPTION "Fair OS benchmark: responsiveness, idle efficiency, performance per watt"
    HOMEPAGE_URL "https://github.com/SEJIN0523/Tenbin"
    LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(TENBIN_BUILD_TESTS "Build unit tests" ON)
option(TENBIN_PORTABLE "Static C++ runtime so the binary runs on any target OS install" ON)
option(TENBIN_BUILD_GUI "Build the Qt Quick GUI (needs Qt 6.4 or newer)" OFF)

# ---------------------------------------------------------------- version info
set(TENBIN_GIT_COMMIT "unknown")
find_package(Git QUIET)
if(GIT_FOUND)
    execute_process(
        COMMAND ${GIT_EXECUTABLE} rev-parse --short=12 HEAD
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
        OUTPUT_VARIABLE _commit OUTPUT_STRIP_TRAILING_WHITESPACE
        RESULT_VARIABLE _rc ERROR_QUIET)
    if(_rc EQUAL 0 AND _commit)
        set(TENBIN_GIT_COMMIT "${_commit}")
    endif()
endif()
if(CMAKE_CONFIGURATION_TYPES)
    set(TENBIN_BUILD_TYPE "multi-config")
else()
    set(TENBIN_BUILD_TYPE "${CMAKE_BUILD_TYPE}")
endif()
configure_file(src/core/version.hpp.in ${CMAKE_BINARY_DIR}/generated/version.hpp @ONLY)

# ---------------------------------------------------------------- compiler flags
# The same optimisation level everywhere and no -march=native: Tenbin compares
# operating systems, so the binary must not be tuned to one machine.
if(MSVC)
    set(TENBIN_WARNINGS /W4 /permissive- /utf-8 /wd4996)
    if(TENBIN_PORTABLE AND NOT TENBIN_BUILD_GUI)
        # Static C runtime for the stand-alone CLI. The GUI uses Qt's DLLs, so it
        # (and the CLI shipped with it) use the shared runtime like Qt does.
        set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    endif()
else()
    set(TENBIN_WARNINGS -Wall -Wextra -Wpedantic)
    # CMake defaults to -O3 for GCC/Clang Release; use -O2 to match MSVC /O2.
    set(CMAKE_CXX_FLAGS_RELEASE "-O2 -DNDEBUG")
endif()

find_package(Threads REQUIRED)

# ---------------------------------------------------------------- engine library
add_library(tenbin_core STATIC
    src/core/json.cpp
    src/core/stats.cpp
    src/core/platform_common.cpp
    src/core/hwinfo.cpp
    src/core/telemetry.cpp
    src/core/benchmarks.cpp
    src/core/scoring.cpp
    src/core/runner.cpp
    src/core/result_tools.cpp
    src/core/library.cpp)
if(WIN32)
    target_sources(tenbin_core PRIVATE src/core/platform_windows.cpp)
    target_link_libraries(tenbin_core PUBLIC powrprof setupapi advapi32)
    target_compile_definitions(tenbin_core PUBLIC NOMINMAX _CRT_SECURE_NO_WARNINGS)
elseif(UNIX AND NOT APPLE)
    target_sources(tenbin_core PRIVATE src/core/platform_linux.cpp)
else()
    message(FATAL_ERROR "Tenbin supports Linux and Windows")
endif()
target_include_directories(tenbin_core PUBLIC src/core ${CMAKE_BINARY_DIR}/generated)
target_link_libraries(tenbin_core PUBLIC Threads::Threads)
target_compile_options(tenbin_core PRIVATE ${TENBIN_WARNINGS})

# ---------------------------------------------------------------- CLI
add_executable(tenbin src/cli/main.cpp)
target_link_libraries(tenbin PRIVATE tenbin_core)
target_compile_options(tenbin PRIVATE ${TENBIN_WARNINGS})
if(TENBIN_PORTABLE AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT MSVC)
    # One binary for Fedora Kinoite, Debian 13 and anything else with glibc.
    target_link_options(tenbin PRIVATE -static-libstdc++ -static-libgcc)
endif()

include(GNUInstallDirs)
install(TARGETS tenbin RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

# ---------------------------------------------------------------- GUI (Qt Quick)
if(TENBIN_BUILD_GUI)
    find_package(Qt6 6.4 REQUIRED COMPONENTS Quick QuickControls2)
    qt_standard_project_setup()
    qt_add_executable(tenbin-gui WIN32 src/gui/main.cpp src/gui/backend.cpp src/gui/backend.hpp)
    set(TENBIN_QML Main Theme Page Card Label2 Chip ScoreBar TButton Segment NavIcon Sparkline ProgressRing
        ScaleBeam PowerToggle RunPage ResultPage ComparePage RecommendPage HistoryPage HardwarePage)
    set(TENBIN_QML_FILES "")
    foreach(name IN LISTS TENBIN_QML)
        set(f src/gui/qml/${name}.qml)
        # Keep every file at the module root: qrc:/TenbinUi/<Name>.qml next to its qmldir.
        set_source_files_properties(${f} PROPERTIES QT_RESOURCE_ALIAS ${name}.qml)
        if(Qt6_VERSION VERSION_LESS 6.5)
            # qmlcachegen in Qt 6.4 can crash on Canvas code; compile QML at run time instead.
            set_source_files_properties(${f} PROPERTIES QT_QML_SKIP_CACHEGEN TRUE)
        endif()
        list(APPEND TENBIN_QML_FILES ${f})
    endforeach()
    set_source_files_properties(src/gui/qml/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
    qt_add_qml_module(tenbin-gui
        URI TenbinUi
        VERSION 1.0
        RESOURCE_PREFIX /
        QML_FILES ${TENBIN_QML_FILES})
    target_link_libraries(tenbin-gui PRIVATE tenbin_core Qt6::Quick Qt6::QuickControls2)
    target_compile_options(tenbin-gui PRIVATE ${TENBIN_WARNINGS})
    set_target_properties(tenbin-gui PROPERTIES OUTPUT_NAME tenbin-gui)
    install(TARGETS tenbin-gui RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
endif()

# ---------------------------------------------------------------- tests
if(TENBIN_BUILD_TESTS)
    enable_testing()
    add_executable(tenbin_tests tests/unit_tests.cpp)
    target_link_libraries(tenbin_tests PRIVATE tenbin_core)
    target_compile_options(tenbin_tests PRIVATE ${TENBIN_WARNINGS})
    add_test(NAME unit COMMAND tenbin_tests)

    # End-to-end: a tiny run must produce a file that passes validation.
    set(_smoke ${CMAKE_BINARY_DIR}/smoke-result.json)
    add_test(NAME cli_smoke_run
        COMMAND tenbin run --profile smoke --no-settle --skip fs.seq_write --out ${_smoke}
                --work-dir ${CMAKE_BINARY_DIR}/work --label ctest --tag ci)
    add_test(NAME cli_smoke_validate COMMAND tenbin validate ${_smoke})
    set_tests_properties(cli_smoke_validate PROPERTIES DEPENDS cli_smoke_run)
    add_test(NAME cli_compare COMMAND tenbin compare ${_smoke} ${_smoke})
    set(_stress ${CMAKE_BINARY_DIR}/stress-result.json)
    add_test(NAME cli_stress_run
        COMMAND tenbin run --profile stress --minutes 0.1 --no-settle --out ${_stress} --label ctest-stress)
    add_test(NAME cli_stress_validate COMMAND tenbin validate ${_stress})
    set_tests_properties(cli_stress_validate PROPERTIES DEPENDS cli_stress_run)
    set_tests_properties(cli_compare PROPERTIES DEPENDS cli_smoke_run)
endif()
