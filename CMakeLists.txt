cmake_minimum_required(VERSION 3.21)
project(QuirewiseRender VERSION 0.1.0 LANGUAGES C)

# Quirewise Render: format-independent Graphics display-list scheduler.
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
include(CTest)

option(QUIREWISE_RENDER_BUILD_SHARED "Build quirewise_render as a shared library" OFF)
option(QUIREWISE_RENDER_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)
set(QUIREWISE_GRAPHICS_SOURCE_DIR "" CACHE PATH
    "quirewise-graphics source tree used when Quirewise::Graphics is not already a target")

if(QUIREWISE_RENDER_BUILD_SHARED)
    set(QWR_LIBRARY_TYPE SHARED)
else()
    set(QWR_LIBRARY_TYPE STATIC)
endif()

if(NOT TARGET Quirewise::Graphics)
    if(QUIREWISE_GRAPHICS_SOURCE_DIR)
        set(BUILD_TESTING OFF)
        add_subdirectory("${QUIREWISE_GRAPHICS_SOURCE_DIR}"
                         "${CMAKE_CURRENT_BINARY_DIR}/quirewise-graphics"
                         EXCLUDE_FROM_ALL)
        unset(BUILD_TESTING)
    else()
        find_package(QuirewiseGraphics CONFIG REQUIRED)
    endif()
endif()

add_library(quirewise_render ${QWR_LIBRARY_TYPE} src/render.c)
add_library(Quirewise::Render ALIAS quirewise_render)
set_target_properties(quirewise_render PROPERTIES
    EXPORT_NAME Render
    OUTPUT_NAME quirewise_render
    POSITION_INDEPENDENT_CODE ON
    C_STANDARD 11
    C_STANDARD_REQUIRED ON
    C_EXTENSIONS OFF)
target_include_directories(quirewise_render
    PUBLIC
        "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
        "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")
target_link_libraries(quirewise_render PUBLIC Quirewise::Graphics)
if(QUIREWISE_RENDER_BUILD_SHARED)
    target_compile_definitions(quirewise_render
        PRIVATE QUIREWISE_RENDER_EXPORTS
        PUBLIC QUIREWISE_RENDER_SHARED)
    if(NOT WIN32)
        set_target_properties(quirewise_render PROPERTIES
            C_VISIBILITY_PRESET hidden
            VISIBILITY_INLINES_HIDDEN ON)
    endif()
    if(UNIX AND NOT APPLE)
        # When Graphics is supplied as a static archive, its qgr_* symbols are
        # an implementation detail of this shared API, not Render's export
        # surface. Keep the dynamic API to the declared qwrender_* prefix.
        target_link_options(quirewise_render PRIVATE "-Wl,--exclude-libs,ALL")
    endif()
endif()
if(NOT WIN32 AND NOT MSVC)
    target_link_libraries(quirewise_render PUBLIC m)
endif()

function(qwr_apply_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4)
        if(QUIREWISE_RENDER_WARNINGS_AS_ERRORS)
            target_compile_options(${target} PRIVATE /WX)
        endif()
    else()
        target_compile_options(${target} PRIVATE
            -Wall -Wextra -Wpedantic -Wshadow
            -Wstrict-prototypes -Wmissing-prototypes)
        if(QUIREWISE_RENDER_WARNINGS_AS_ERRORS)
            target_compile_options(${target} PRIVATE -Werror)
        endif()
    endif()
endfunction()
qwr_apply_warnings(quirewise_render)

install(TARGETS quirewise_render EXPORT QuirewiseRenderTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(FILES include/quirewise/render/render.h
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/quirewise/render)
install(EXPORT QuirewiseRenderTargets
    NAMESPACE Quirewise::
    FILE QuirewiseRenderTargets.cmake
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/QuirewiseRender)
configure_package_config_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/QuirewiseRenderConfig.cmake.in"
    "${CMAKE_CURRENT_BINARY_DIR}/QuirewiseRenderConfig.cmake"
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/QuirewiseRender)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/QuirewiseRenderConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion)
install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/QuirewiseRenderConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/QuirewiseRenderConfigVersion.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/QuirewiseRender)
install(FILES README.md CHANGELOG.md VERSION LICENSE DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/doc/quirewise-render)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/docs")
    install(DIRECTORY docs/ DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/doc/quirewise-render)
endif()

if(BUILD_TESTING)
    add_executable(quirewise_render_test tests/render_test.c)
    target_link_libraries(quirewise_render_test PRIVATE Quirewise::Render)
    target_compile_features(quirewise_render_test PRIVATE c_std_11)
    qwr_apply_warnings(quirewise_render_test)
    add_test(NAME quirewise_render_test COMMAND quirewise_render_test)
    add_executable(quirewise_render_pattern_test tests/pattern_test.c)
    target_link_libraries(quirewise_render_pattern_test PRIVATE Quirewise::Render)
    target_compile_features(quirewise_render_pattern_test PRIVATE c_std_11)
    qwr_apply_warnings(quirewise_render_pattern_test)
    add_test(NAME quirewise_render_pattern_test COMMAND quirewise_render_pattern_test)
    include(CheckLanguage)
    check_language(CXX)
    if(CMAKE_CXX_COMPILER)
        enable_language(CXX)
        add_executable(quirewise_render_cpp_test tests/cpp_test.cpp)
        target_compile_features(quirewise_render_cpp_test PRIVATE cxx_std_11)
        target_link_libraries(quirewise_render_cpp_test PRIVATE Quirewise::Render)
        add_test(NAME quirewise_render_cpp_test COMMAND quirewise_render_cpp_test)
        if(CMAKE_BUILD_TYPE)
            set(QWR_CTEST_BUILD_TYPE "${CMAKE_BUILD_TYPE}")
        else()
            set(QWR_CTEST_BUILD_TYPE "Debug")
        endif()
        # Graphics can be built by the parent project or embedded here.
        # Only source targets own an install script in this build tree.
        get_target_property(QWR_GRAPHICS_IMPORTED Quirewise::Graphics IMPORTED)
        set(QWR_GRAPHICS_BINARY "")
        set(QWR_GRAPHICS_CONFIG "")
        if(QWR_GRAPHICS_IMPORTED)
            set(QWR_GRAPHICS_CONFIG "${QuirewiseGraphics_DIR}")
        else()
            get_target_property(QWR_GRAPHICS_BINARY Quirewise::Graphics BINARY_DIR)
        endif()
        add_test(NAME quirewise_render_install_consumer
            COMMAND ${CMAKE_COMMAND}
                "-DQUIREWISE_RENDER_SOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}"
                "-DQUIREWISE_RENDER_BINARY_DIR=${CMAKE_CURRENT_BINARY_DIR}"
                "-DQUIREWISE_RENDER_GRAPHICS_BINARY_DIR=${QWR_GRAPHICS_BINARY}"
                "-DQUIREWISE_RENDER_GRAPHICS_CONFIG_DIR=${QWR_GRAPHICS_CONFIG}"
                "-DQUIREWISE_RENDER_BUILD_TYPE=${QWR_CTEST_BUILD_TYPE}"
                "-DQUIREWISE_RENDER_GENERATOR=${CMAKE_GENERATOR}"
                "-DQUIREWISE_RENDER_C_COMPILER=${CMAKE_C_COMPILER}"
                "-DQUIREWISE_RENDER_CXX_COMPILER=${CMAKE_CXX_COMPILER}"
                "-DQUIREWISE_RENDER_EXPECT_SHARED=${QUIREWISE_RENDER_BUILD_SHARED}"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/install_consumer.cmake")
        set_tests_properties(quirewise_render_install_consumer PROPERTIES RUN_SERIAL TRUE)
    endif()
endif()
