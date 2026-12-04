cmake_minimum_required(VERSION 3.21)

project(TC_DiskDir_Unicode
    VERSION 1.0.0
    DESCRIPTION "DiskDir Unicode - WCX packer plugin for Total Commander"
    LANGUAGES CXX RC
)

if(NOT WIN32)
    message(FATAL_ERROR "This project targets Windows only.")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# ---------------------------------------------------------------------------
# Paths and options
# ---------------------------------------------------------------------------

set(DISKDIR_WCX_SDK_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/WCX-SDK"
    CACHE PATH "Directory containing the WCX SDK (wcxhead.h)")

if(NOT EXISTS "${DISKDIR_WCX_SDK_DIR}/src/wcxhead.h")
    message(FATAL_ERROR
        "WCX SDK was not found in '${DISKDIR_WCX_SDK_DIR}'.\n"
        "Run: git submodule update --init --recursive")
endif()

option(DISKDIR_BUILD_TESTS "Build the smoke tests" ON)

if(CMAKE_SIZEOF_VOID_P EQUAL 8)
    set(DISKDIR_ARCH "x64")
    set(DISKDIR_PLUGIN_SUFFIX ".wcx64")
else()
    set(DISKDIR_ARCH "x86")
    set(DISKDIR_PLUGIN_SUFFIX ".wcx")
endif()

message(STATUS "DiskDir Unicode: building ${DISKDIR_ARCH} plugin (diskdir${DISKDIR_PLUGIN_SUFFIX})")

# ---------------------------------------------------------------------------
# Generated files
# ---------------------------------------------------------------------------

configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/diskdir_version.h.in"
    "${CMAKE_CURRENT_BINARY_DIR}/generated/diskdir_version.h"
    @ONLY
)

# Total Commander looks up plain, undecorated export names.  On 32-bit the
# compiler decorates __stdcall functions (e.g. _ReadHeader@8), so a .def file
# with aliases is required.  On x64 __stdcall is ignored and names are plain.
set(DISKDIR_EXPORTS
    "OpenArchive:4"
    "OpenArchiveW:4"
    "CloseArchive:4"
    "ReadHeader:8"
    "ReadHeaderEx:8"
    "ReadHeaderExW:8"
    "ProcessFile:16"
    "ProcessFileW:16"
    "PackFiles:20"
    "PackFilesW:20"
    "DeleteFiles:8"
    "DeleteFilesW:8"
    "GetPackerCaps:0"
    "ConfigurePacker:8"
    "SetChangeVolProc:8"
    "SetChangeVolProcW:8"
    "SetProcessDataProc:8"
    "SetProcessDataProcW:8"
)

set(DISKDIR_DEF_CONTENT "EXPORTS\n")
foreach(entry IN LISTS DISKDIR_EXPORTS)
    string(REPLACE ":" ";" entry_parts "${entry}")
    list(GET entry_parts 0 export_name)
    list(GET entry_parts 1 export_args)
    if(CMAKE_SIZEOF_VOID_P EQUAL 4)
        string(APPEND DISKDIR_DEF_CONTENT "    ${export_name}=_${export_name}@${export_args}\n")
    else()
        string(APPEND DISKDIR_DEF_CONTENT "    ${export_name}\n")
    endif()
endforeach()

file(GENERATE
    OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/generated/diskdir_exports.def"
    CONTENT "${DISKDIR_DEF_CONTENT}"
)

# ---------------------------------------------------------------------------
# Plugin target
# ---------------------------------------------------------------------------

set(DISKDIR_SOURCES
    src/archive.cpp
    src/diskdir.cpp
    src/path_utils.cpp
    src/text_file.cpp
    src/unicode.cpp
    src/diskdir.rc
    "${CMAKE_CURRENT_BINARY_DIR}/generated/diskdir_exports.def"
)

add_library(diskdir SHARED ${DISKDIR_SOURCES})

set_target_properties(diskdir PROPERTIES
    PREFIX ""
    OUTPUT_NAME "diskdir"
    SUFFIX "${DISKDIR_PLUGIN_SUFFIX}"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib"
    PDB_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>"
)

target_include_directories(diskdir PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${CMAKE_CURRENT_BINARY_DIR}/generated"
    "${DISKDIR_WCX_SDK_DIR}/src"
)

target_compile_definitions(diskdir PRIVATE
    UNICODE
    _UNICODE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    STRICT
)

target_compile_options(diskdir PRIVATE
    /W4
    /permissive-
    /utf-8
    /Zc:__cplusplus
    $<$<CONFIG:Release>:/O2>
)

target_link_libraries(diskdir PRIVATE user32)

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------

if(DISKDIR_BUILD_TESTS)
    enable_testing()

    add_executable(diskdir_tests tests/plugin_test.cpp)

    set_target_properties(diskdir_tests PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
        MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>"
    )

    target_include_directories(diskdir_tests PRIVATE
        "${DISKDIR_WCX_SDK_DIR}/src"
    )

    target_compile_definitions(diskdir_tests PRIVATE
        UNICODE
        _UNICODE
        WIN32_LEAN_AND_MEAN
        NOMINMAX
        STRICT
    )

    target_compile_options(diskdir_tests PRIVATE
        /W4
        /permissive-
        /utf-8
        /Zc:__cplusplus
    )

    add_dependencies(diskdir_tests diskdir)

    add_test(
        NAME diskdir_smoke
        COMMAND diskdir_tests "$<TARGET_FILE:diskdir>"
    )
endif()
