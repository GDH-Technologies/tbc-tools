cmake_minimum_required(VERSION 3.16)
if(POLICY CMP0144)
    cmake_policy(SET CMP0144 NEW)
endif()

# Enforce out-of-source builds before project() to catch issues early
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_BINARY_DIR)
    message(FATAL_ERROR "In-source builds are not allowed. Please create a build directory and run:
    mkdir build
    cd build
    cmake -DCMAKE_BUILD_TYPE=RelWithDebInfo ..")
endif()

# Also prevent building directly in subdirectories of the source tree
# Exception: Allow 'build' and 'build-*' directories as they are gitignored
get_filename_component(REAL_SOURCE_DIR "${CMAKE_SOURCE_DIR}" REALPATH)
get_filename_component(REAL_BINARY_DIR "${CMAKE_BINARY_DIR}" REALPATH)
get_filename_component(BUILD_DIR_NAME "${CMAKE_BINARY_DIR}" NAME)
file(RELATIVE_PATH REL_PATH "${REAL_SOURCE_DIR}" "${REAL_BINARY_DIR}")

# Check if build directory is inside source tree (rel path doesn't start with ..)
# but allow 'build' or 'build-*' directory names
if(NOT REL_PATH MATCHES "^\\.\\." AND 
   NOT BUILD_DIR_NAME STREQUAL "build" AND 
   NOT BUILD_DIR_NAME MATCHES "^build-")
    message(FATAL_ERROR "Building within the source tree (except 'build/' or 'build-*/') is not allowed.
    Build directory: ${REAL_BINARY_DIR}
    Source directory: ${REAL_SOURCE_DIR}
    
    Please use one of these approaches:
    
    1. Standard build directory (recommended):
       mkdir build
       cd build
       cmake -DCMAKE_BUILD_TYPE=RelWithDebInfo ..
    
    2. Named build directory:
       mkdir build-release
       cd build-release
       cmake -DCMAKE_BUILD_TYPE=Release ..
    
    3. Out-of-tree build:
       mkdir ../tbc-tools-build
       cd ../tbc-tools-build
       cmake -DCMAKE_BUILD_TYPE=RelWithDebInfo ../tbc-tools")
endif()

project(tbc-tools)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_LIST_DIR}/cmake_modules")
include(CTest)

set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Set output directories for binaries and libraries
# All executables will be placed in build/bin
# All libraries will be placed in build/lib
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)

# For multi-configuration generators (like MSVC)
foreach(OUTPUTCONFIG ${CMAKE_CONFIGURATION_TYPES})
    string(TOUPPER ${OUTPUTCONFIG} OUTPUTCONFIG)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_${OUTPUTCONFIG} ${CMAKE_BINARY_DIR}/bin)
    set(CMAKE_LIBRARY_OUTPUT_DIRECTORY_${OUTPUTCONFIG} ${CMAKE_BINARY_DIR}/lib)
    set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY_${OUTPUTCONFIG} ${CMAKE_BINARY_DIR}/lib)
endforeach()

# Options that can be specified with -D

# Needed for ezpwd as it uses alternative operators
if(MSVC)
    add_compile_options(/permissive-)
endif()

option(BUILD_PYTHON
    "Build and install ld-decode's Python library and tools"
    OFF
)

# Path to ezpwd headers (can be overridden by external builds)
set(EZPWD_DIR "" CACHE PATH
    "Path to ezpwd C++ headers (directory containing ezpwd/rs_base)"
)

if(NOT EZPWD_DIR AND DEFINED ENV{EZPWD_DIR})
    set(EZPWD_DIR "$ENV{EZPWD_DIR}" CACHE PATH
        "Path to ezpwd C++ headers (directory containing ezpwd/rs_base)"
        FORCE
    )
endif()

if(NOT EZPWD_DIR)
    set(_EZPWD_CANDIDATES
        "${CMAKE_SOURCE_DIR}/src/efm-decoder/libs/ezpwd/c++"
        "${CMAKE_SOURCE_DIR}/src/efm-decoder/libs/ezpwd"
    )
    foreach(_EZPWD_CANDIDATE IN LISTS _EZPWD_CANDIDATES)
        if(EXISTS "${_EZPWD_CANDIDATE}/ezpwd/rs_base")
            set(EZPWD_DIR "${_EZPWD_CANDIDATE}" CACHE PATH
                "Path to ezpwd C++ headers (directory containing ezpwd/rs_base)"
                FORCE
            )
            break()
        endif()
    endforeach()
    unset(_EZPWD_CANDIDATES)
    unset(_EZPWD_CANDIDATE)
endif()

if(NOT EZPWD_DIR OR NOT EXISTS "${EZPWD_DIR}/ezpwd/rs_base")
    message(FATAL_ERROR "EZPWD_DIR is not set or invalid. Set -DEZPWD_DIR=/path/to/ezpwd/c++ or initialize the ezpwd submodule at src/efm-decoder/libs/ezpwd. (Nix builds pass this automatically).")
endif()

# Check for dependencies

# When using Qt 6.3, you can replace the code block below with qt_standard_project_setup()
set(CMAKE_AUTOMOC ON)
include(GNUInstallDirs)
set(CMAKE_AUTOUIC ON)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets Sql Svg Network)
message(STATUS "Qt Version: ${QT_VERSION}")

find_package(PkgConfig REQUIRED)

pkg_check_modules(FFTW REQUIRED IMPORTED_TARGET fftw3)
set(FFTW_INCLUDE_DIR ${FFTW_INCLUDE_DIRS})
set(FFTW_LIBRARY PkgConfig::FFTW)

set(_ONNXRUNTIME_SEARCH_ROOTS
    ${ONNXRUNTIME_ROOT}
    $ENV{ONNXRUNTIME_ROOT}
)
# Forward slashes: vcpkg's find_package() is a macro that re-parses its
# arguments, and a Windows "C:\ci-tools\..." root fails there as an escape.
string(REPLACE "\\" "/" _ONNXRUNTIME_SEARCH_ROOTS "${_ONNXRUNTIME_SEARCH_ROOTS}")
list(FILTER _ONNXRUNTIME_SEARCH_ROOTS EXCLUDE REGEX "^$")
list(REMOVE_DUPLICATES _ONNXRUNTIME_SEARCH_ROOTS)
if(_ONNXRUNTIME_SEARCH_ROOTS)
    # An explicit ONNXRUNTIME_ROOT is the only ORT this build may use: a host
    # onnxruntimeConfig.cmake (e.g. /usr/lib64/cmake/onnxruntime) must not win.
    unset(onnxruntime_DIR CACHE)
    find_package(onnxruntime CONFIG QUIET PATHS ${_ONNXRUNTIME_SEARCH_ROOTS} NO_DEFAULT_PATH)
else()
    find_package(onnxruntime CONFIG QUIET)
endif()
if(NOT TARGET onnxruntime::onnxruntime)
    unset(ONNXRUNTIME_INCLUDE_DIR CACHE)
    unset(ONNXRUNTIME_LIBRARY CACHE)
    if(WIN32)
        unset(ONNXRUNTIME_DLL CACHE)
    endif()
    find_path(ONNXRUNTIME_INCLUDE_DIR
        NAMES onnxruntime_cxx_api.h
        PATHS
            ${_ONNXRUNTIME_SEARCH_ROOTS}
        PATH_SUFFIXES
            include
        NO_DEFAULT_PATH
    )
    find_library(ONNXRUNTIME_LIBRARY
        NAMES onnxruntime
        PATHS
            ${_ONNXRUNTIME_SEARCH_ROOTS}
        PATH_SUFFIXES
            lib
        NO_DEFAULT_PATH
    )
    if(WIN32)
        find_file(ONNXRUNTIME_DLL
            NAMES onnxruntime.dll
            PATHS
                ${_ONNXRUNTIME_SEARCH_ROOTS}
            PATH_SUFFIXES
                bin
                lib
            NO_DEFAULT_PATH
        )
    endif()

    if(NOT ONNXRUNTIME_INCLUDE_DIR OR NOT ONNXRUNTIME_LIBRARY OR (WIN32 AND NOT ONNXRUNTIME_DLL))
        message(FATAL_ERROR "Could not find ONNX Runtime. Set ONNXRUNTIME_ROOT to an SDK containing include/ and lib/, or provide onnxruntimeConfig.cmake.")
    endif()

    add_library(onnxruntime::onnxruntime SHARED IMPORTED GLOBAL)
    if(WIN32)
        set_target_properties(onnxruntime::onnxruntime PROPERTIES
            IMPORTED_IMPLIB "${ONNXRUNTIME_LIBRARY}"
            IMPORTED_IMPLIB_RELEASE "${ONNXRUNTIME_LIBRARY}"
            IMPORTED_LOCATION "${ONNXRUNTIME_DLL}"
            IMPORTED_LOCATION_RELEASE "${ONNXRUNTIME_DLL}"
            INTERFACE_INCLUDE_DIRECTORIES "${ONNXRUNTIME_INCLUDE_DIR}"
        )
    else()
        set_target_properties(onnxruntime::onnxruntime PROPERTIES
            IMPORTED_LOCATION "${ONNXRUNTIME_LIBRARY}"
            INTERFACE_INCLUDE_DIRECTORIES "${ONNXRUNTIME_INCLUDE_DIR}"
        )
    endif()
    unset(ONNXRUNTIME_DLL)
endif()
unset(_ONNXRUNTIME_SEARCH_ROOTS)

function(stage_windows_onnxruntime_runtime target_name)
    if(NOT WIN32)
        return()
    endif()
    if(NOT TARGET onnxruntime::onnxruntime)
        return()
    endif()
    set(_onnxruntime_provider_copy_commands)
    get_target_property(_onnxruntime_runtime_release onnxruntime::onnxruntime IMPORTED_LOCATION_RELEASE)
    get_target_property(_onnxruntime_runtime_default onnxruntime::onnxruntime IMPORTED_LOCATION)
    if(_onnxruntime_runtime_release)
        set(_onnxruntime_runtime_dll "${_onnxruntime_runtime_release}")
    else()
        set(_onnxruntime_runtime_dll "${_onnxruntime_runtime_default}")
    endif()
    if(_onnxruntime_runtime_dll)
        get_filename_component(_onnxruntime_runtime_dir "${_onnxruntime_runtime_dll}" DIRECTORY)
        foreach(_onnxruntime_provider_dll
            onnxruntime_providers_shared.dll
            onnxruntime_providers_cuda.dll
        )
            if(EXISTS "${_onnxruntime_runtime_dir}/${_onnxruntime_provider_dll}")
                list(APPEND _onnxruntime_provider_copy_commands
                    COMMAND ${CMAKE_COMMAND} -E copy_if_different
                        "${_onnxruntime_runtime_dir}/${_onnxruntime_provider_dll}"
                        "$<TARGET_FILE_DIR:${target_name}>"
                )
            endif()
        endforeach()
    endif()

    add_custom_command(TARGET ${target_name} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "$<TARGET_FILE:onnxruntime::onnxruntime>"
            "$<TARGET_FILE_DIR:${target_name}>"
        ${_onnxruntime_provider_copy_commands}
        VERBATIM
    )
endfunction()

function(stage_windows_qt_platform_runtime target_name)
    if(NOT WIN32)
        return()
    endif()
    if(NOT TARGET Qt::Core)
        return()
    endif()

    set(_qt_plugins_root "")
    set(_qt_runtime_bin_dir "")

    if(DEFINED Qt6_DIR AND EXISTS "${Qt6_DIR}")
        get_filename_component(_qt6_share_dir "${Qt6_DIR}" DIRECTORY)
        get_filename_component(_qt6_prefix_dir "${_qt6_share_dir}" DIRECTORY)
        set(_qt6_plugins_candidate "${_qt6_prefix_dir}/Qt6/plugins")
        if(EXISTS "${_qt6_plugins_candidate}/platforms/qwindows.dll")
            set(_qt_plugins_root "${_qt6_plugins_candidate}")
            set(_qt_runtime_bin_dir "${_qt6_prefix_dir}/bin")
        endif()
    endif()

    if(NOT _qt_plugins_root)
        get_target_property(_qt_core_imported_release Qt::Core IMPORTED_LOCATION_RELEASE)
        if(_qt_core_imported_release)
            get_filename_component(_qt_core_bin_dir "${_qt_core_imported_release}" DIRECTORY)
            get_filename_component(_qt_core_prefix_dir "${_qt_core_bin_dir}" DIRECTORY)
            set(_qt_core_plugins_candidate "${_qt_core_prefix_dir}/plugins")
            if(EXISTS "${_qt_core_plugins_candidate}/platforms/qwindows.dll")
                set(_qt_plugins_root "${_qt_core_plugins_candidate}")
                set(_qt_runtime_bin_dir "${_qt_core_bin_dir}")
            endif()
        endif()
    endif()

    if(NOT _qt_plugins_root)
        get_target_property(_qt_core_imported_default Qt::Core IMPORTED_LOCATION)
        if(_qt_core_imported_default)
            get_filename_component(_qt_core_bin_dir "${_qt_core_imported_default}" DIRECTORY)
            get_filename_component(_qt_core_prefix_dir "${_qt_core_bin_dir}" DIRECTORY)
            set(_qt_core_plugins_candidate "${_qt_core_prefix_dir}/plugins")
            if(EXISTS "${_qt_core_plugins_candidate}/platforms/qwindows.dll")
                set(_qt_plugins_root "${_qt_core_plugins_candidate}")
                set(_qt_runtime_bin_dir "${_qt_core_bin_dir}")
            endif()
        endif()
    endif()

    if(NOT _qt_plugins_root)
        message(FATAL_ERROR "Could not locate Qt plugin runtime root (with platforms/qwindows.dll) for target ${target_name}.")
    endif()

    set(_qt_conf_local "${CMAKE_BINARY_DIR}/qt.conf")
    file(WRITE "${_qt_conf_local}" "[Paths]\nPrefix = .\nPlugins = .\n")

    set(_qt_optional_plugin_dirs
        generic
        iconengines
        imageformats
        networkinformation
        sqldrivers
        styles
        tls
    )
    set(_qt_plugin_copy_commands)
    foreach(_qt_plugin_dir IN LISTS _qt_optional_plugin_dirs)
        if(EXISTS "${_qt_plugins_root}/${_qt_plugin_dir}")
            list(APPEND _qt_plugin_copy_commands
                COMMAND ${CMAKE_COMMAND} -E copy_directory
                    "${_qt_plugins_root}/${_qt_plugin_dir}"
                    "$<TARGET_FILE_DIR:${target_name}>/${_qt_plugin_dir}"
            )
        endif()
    endforeach()

    set(_qt_optional_runtime_dlls
        libcrypto-3-x64.dll
        libssl-3-x64.dll
    )
    set(_qt_runtime_copy_commands)
    if(_qt_runtime_bin_dir)
        foreach(_qt_runtime_dll IN LISTS _qt_optional_runtime_dlls)
            if(EXISTS "${_qt_runtime_bin_dir}/${_qt_runtime_dll}")
                list(APPEND _qt_runtime_copy_commands
                    COMMAND ${CMAKE_COMMAND} -E copy_if_different
                        "${_qt_runtime_bin_dir}/${_qt_runtime_dll}"
                        "$<TARGET_FILE_DIR:${target_name}>"
                )
            endif()
        endforeach()
    endif()

    add_custom_command(TARGET ${target_name} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory
            "$<TARGET_FILE_DIR:${target_name}>/platforms"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${_qt_plugins_root}/platforms/qwindows.dll"
            "$<TARGET_FILE_DIR:${target_name}>/platforms"
        ${_qt_plugin_copy_commands}
        ${_qt_runtime_copy_commands}
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${_qt_conf_local}"
            "$<TARGET_FILE_DIR:${target_name}>/qt.conf"
        VERBATIM
    )
endfunction()

# Build identity (see src/library/tbc/buildinfo.h): how the build was made
# ("nix", "git") and which source tree it came from ("src-<store hash>",
# "tree-<git tree>"). The flake passes both; for a build from a git checkout
# the gdh-version block below fills them in. "unknown" means neither.
set(APP_BUILD "unknown" CACHE STRING "How this build was made: nix, git or unknown")
set(APP_SOURCE_ID "unknown" CACHE STRING "Source tree id (src-<hash> or tree-<hash>), not a commit")
# Release version: <upstream>-gdh-<major>.<minor>, with +<N>.g<sha>[.dirty]
# after the release commit. A release is a committed .gdh-version, which
# .github/workflows/gdh-release.yml commits on main and tags in the same push.
# Resolution order:
#   1. an explicit -DAPP_VERSION=               (packagers, the Nix flake)
#   2. in a git checkout, the newer of the nearest gdh tag (git describe) and
#      the committed .gdh-version -- the file exact on the first-parent commit
#      that introduced it, so the version holds even where the tag has not
#      been fetched
#   3. the .gdh-version file                    (no .git: tarball, Nix sandbox)
#   4. the "version" field of vcpkg.json        (upstream's own, pre-first-bump)
#
# scripts/gdh_version.py implements this same rule for the tooling side, and
# ci/gdh/test_gdh_version.py holds the two in agreement. Change one, change both.
#
# This resolves on EVERY configure. It used to be written back to the cache,
# which made a reused build directory keep its first version forever (win0's
# reported 3.2.9-gdh-2.0+10.gf41224ca long after that commit).
# --- gdh-version block: begin (extracted verbatim by ci/gdh/test_gdh_version.py) ---
# Drop our own stale cache entry from a build directory configured before the
# fix above. An explicit -DAPP_VERSION carries a different helpstring and stays.
if(NOT CMAKE_SCRIPT_MODE_FILE AND DEFINED CACHE{APP_VERSION})
    get_property(_GDH_APP_VERSION_HELP CACHE APP_VERSION PROPERTY HELPSTRING)
    if(_GDH_APP_VERSION_HELP STREQUAL "Release version identifier")
        unset(APP_VERSION CACHE)
    endif()
    unset(_GDH_APP_VERSION_HELP)
endif()

if(NOT APP_VERSION)
    set(_APP_VERSION_DEFAULT "0.0.0")
    if(EXISTS "${CMAKE_SOURCE_DIR}/vcpkg.json")
        file(READ "${CMAKE_SOURCE_DIR}/vcpkg.json" _VCPKG_JSON_CONTENT)
        string(REGEX MATCH "\"version\"[ \t\r\n]*:[ \t\r\n]*\"([^\"]+)\"" _VCPKG_VERSION_MATCH "${_VCPKG_JSON_CONTENT}")
        if(CMAKE_MATCH_1)
            set(_APP_VERSION_DEFAULT "${CMAKE_MATCH_1}")
        endif()
        unset(_VCPKG_JSON_CONTENT)
        unset(_VCPKG_VERSION_MATCH)
    endif()

    # Upstream's own declared version, and the last-resort fallback.
    set(_GDH_UPSTREAM "${_APP_VERSION_DEFAULT}")

    # For builds with no .git. A file naming a different upstream base is stale
    # -- upstream moved and the GDH counters reset -- so it is ignored rather
    # than trusted. The git block below overwrites this whenever it can
    # resolve, because only git knows distance and dirty state.
    if(EXISTS "${CMAKE_SOURCE_DIR}/.gdh-version")
        file(READ "${CMAKE_SOURCE_DIR}/.gdh-version" _GDH_VERSION_FILE)
        string(STRIP "${_GDH_VERSION_FILE}" _GDH_VERSION_FILE)
        string(REGEX MATCH "^([0-9]+(\\.[0-9]+)*)-gdh-[0-9]+\\.[0-9]+$"
            _GDH_VERSION_FILE_MATCH "${_GDH_VERSION_FILE}")
        if(_GDH_VERSION_FILE_MATCH AND CMAKE_MATCH_1 STREQUAL "${_GDH_UPSTREAM}")
            set(_APP_VERSION_DEFAULT "${_GDH_VERSION_FILE}")
        endif()
        unset(_GDH_VERSION_FILE)
        unset(_GDH_VERSION_FILE_MATCH)
    endif()

    find_package(Git QUIET)
    if(GIT_FOUND AND EXISTS "${CMAKE_SOURCE_DIR}/.git")
        # No commit-ish here: git refuses to combine one with --dirty, and the
        # dirty state is read separately below anyway.
        execute_process(
            COMMAND "${GIT_EXECUTABLE}" describe --tags --long --abbrev=8 --match "v*-gdh-*"
            WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
            OUTPUT_VARIABLE _GDH_DESCRIBE
            OUTPUT_STRIP_TRAILING_WHITESPACE
            RESULT_VARIABLE _GDH_DESCRIBE_RESULT
            ERROR_QUIET
        )
        execute_process(
            COMMAND "${GIT_EXECUTABLE}" status --porcelain
            WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
            OUTPUT_VARIABLE _GDH_STATUS
            OUTPUT_STRIP_TRAILING_WHITESPACE
            ERROR_QUIET
        )
        set(_GDH_DIRTY FALSE)
        if(NOT _GDH_STATUS STREQUAL "")
            set(_GDH_DIRTY TRUE)
        endif()

        set(_GDH_MATCHED FALSE)
        set(_GDH_MAJOR 0)
        set(_GDH_MINOR 0)
        if(_GDH_DESCRIBE_RESULT EQUAL 0)
            string(REGEX MATCH
                "^v([0-9]+(\\.[0-9]+)*)-gdh-([0-9]+)\\.([0-9]+)-([0-9]+)-g([0-9a-f]+)$"
                _GDH_DESCRIBE_MATCH "${_GDH_DESCRIBE}")
            # A gdh tag naming a different upstream base means upstream moved:
            # the counters reset, so report gdh-0.0 until the next bump.
            if(_GDH_DESCRIBE_MATCH AND CMAKE_MATCH_1 STREQUAL "${_GDH_UPSTREAM}")
                set(_GDH_MAJOR "${CMAKE_MATCH_3}")
                set(_GDH_MINOR "${CMAKE_MATCH_4}")
                set(_GDH_DISTANCE "${CMAKE_MATCH_5}")
                set(_GDH_NODE "g${CMAKE_MATCH_6}")
                set(_GDH_MATCHED TRUE)
            endif()
            unset(_GDH_DESCRIBE_MATCH)
        endif()

        if(NOT _GDH_MATCHED)
            # `git describe --match v*-gdh-*` cannot supply a distance before the
            # first gdh tag exists, so count from the tag naming the upstream
            # base. Counting from the repo root would be wrong -- ~1800 here.
            execute_process(
                COMMAND "${GIT_EXECUTABLE}" rev-parse "--short=8" HEAD
                WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
                OUTPUT_VARIABLE _GDH_HEAD
                OUTPUT_STRIP_TRAILING_WHITESPACE
                ERROR_QUIET
            )
            set(_GDH_NODE "g${_GDH_HEAD}")
            execute_process(
                COMMAND "${GIT_EXECUTABLE}" rev-parse --verify --quiet "refs/tags/v${_GDH_UPSTREAM}"
                WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
                RESULT_VARIABLE _GDH_ANCHOR_RESULT
                OUTPUT_QUIET
                ERROR_QUIET
            )
            set(_GDH_COUNT_RANGE "HEAD")
            if(_GDH_ANCHOR_RESULT EQUAL 0)
                set(_GDH_COUNT_RANGE "v${_GDH_UPSTREAM}..HEAD")
            endif()
            execute_process(
                COMMAND "${GIT_EXECUTABLE}" rev-list --count "${_GDH_COUNT_RANGE}"
                WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
                OUTPUT_VARIABLE _GDH_DISTANCE
                OUTPUT_STRIP_TRAILING_WHITESPACE
                ERROR_QUIET
            )
            unset(_GDH_HEAD)
            unset(_GDH_ANCHOR_RESULT)
            unset(_GDH_COUNT_RANGE)
        endif()

        # A committed .gdh-version newer than the nearest gdh tag is the release
        # (see above): exact on the first-parent commit that introduced it --
        # --first-parent so that on main it is the PR's merge commit -- with the
        # distance counted over all ancestors, as describe counts, so nothing
        # moves when the tag later lands there. The committed value, not the
        # working tree: an uncommitted edit is reported as dirty instead.
        execute_process(
            COMMAND "${GIT_EXECUTABLE}" show "HEAD:.gdh-version"
            WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
            OUTPUT_VARIABLE _GDH_FILE
            RESULT_VARIABLE _GDH_FILE_RESULT
            OUTPUT_STRIP_TRAILING_WHITESPACE
            ERROR_QUIET
        )
        if(_GDH_FILE_RESULT EQUAL 0)
            string(STRIP "${_GDH_FILE}" _GDH_FILE)
            string(REGEX MATCH "^([0-9]+(\\.[0-9]+)*)-gdh-([0-9]+)\\.([0-9]+)$"
                _GDH_FILE_MATCH "${_GDH_FILE}")
            set(_GDH_FILE_UPSTREAM "${CMAKE_MATCH_1}")
            set(_GDH_FILE_MAJOR "${CMAKE_MATCH_3}")
            set(_GDH_FILE_MINOR "${CMAKE_MATCH_4}")
            if(_GDH_FILE_MATCH AND _GDH_FILE_UPSTREAM STREQUAL "${_GDH_UPSTREAM}"
               AND "${_GDH_FILE_MAJOR}.${_GDH_FILE_MINOR}" VERSION_GREATER "${_GDH_MAJOR}.${_GDH_MINOR}")
                execute_process(
                    COMMAND "${GIT_EXECUTABLE}" log --first-parent -1 "--format=%H" HEAD -- .gdh-version
                    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
                    OUTPUT_VARIABLE _GDH_ANCHOR
                    OUTPUT_STRIP_TRAILING_WHITESPACE
                    ERROR_QUIET
                )
                if(NOT _GDH_ANCHOR STREQUAL "")
                    execute_process(
                        COMMAND "${GIT_EXECUTABLE}" rev-list --count "${_GDH_ANCHOR}..HEAD"
                        WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
                        OUTPUT_VARIABLE _GDH_DISTANCE
                        OUTPUT_STRIP_TRAILING_WHITESPACE
                        ERROR_QUIET
                    )
                    execute_process(
                        COMMAND "${GIT_EXECUTABLE}" rev-parse "--short=8" HEAD
                        WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
                        OUTPUT_VARIABLE _GDH_HEAD
                        OUTPUT_STRIP_TRAILING_WHITESPACE
                        ERROR_QUIET
                    )
                    set(_GDH_NODE "g${_GDH_HEAD}")
                    set(_GDH_MAJOR "${_GDH_FILE_MAJOR}")
                    set(_GDH_MINOR "${_GDH_FILE_MINOR}")
                    # A shallow clone's grafted root looks like the commit that
                    # introduced the file, so the file cannot make it exact.
                    execute_process(
                        COMMAND "${GIT_EXECUTABLE}" rev-parse --is-shallow-repository
                        WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
                        OUTPUT_VARIABLE _GDH_SHALLOW
                        OUTPUT_STRIP_TRAILING_WHITESPACE
                        ERROR_QUIET
                    )
                    set(_GDH_MATCHED TRUE)
                    if(_GDH_SHALLOW STREQUAL "true")
                        set(_GDH_MATCHED FALSE)
                    endif()
                    unset(_GDH_HEAD)
                    unset(_GDH_SHALLOW)
                endif()
                unset(_GDH_ANCHOR)
            endif()
            unset(_GDH_FILE_MATCH)
            unset(_GDH_FILE_UPSTREAM)
            unset(_GDH_FILE_MAJOR)
            unset(_GDH_FILE_MINOR)
        endif()
        unset(_GDH_FILE)
        unset(_GDH_FILE_RESULT)

        if(_GDH_NODE AND NOT _GDH_DISTANCE STREQUAL "")
            # gdh-0.0 is a sentinel, never a release, so it always shows its distance.
            set(_APP_VERSION_DEFAULT "${_GDH_UPSTREAM}-gdh-${_GDH_MAJOR}.${_GDH_MINOR}")
            if(NOT (_GDH_MATCHED AND _GDH_DISTANCE EQUAL 0 AND NOT _GDH_DIRTY))
                string(APPEND _APP_VERSION_DEFAULT "+${_GDH_DISTANCE}.${_GDH_NODE}")
                if(_GDH_DIRTY)
                    string(APPEND _APP_VERSION_DEFAULT ".dirty")
                endif()
            endif()
        endif()

        unset(_GDH_DESCRIBE)
        unset(_GDH_DESCRIBE_RESULT)
        unset(_GDH_STATUS)
        unset(_GDH_DIRTY)
        unset(_GDH_MATCHED)
        unset(_GDH_MAJOR)
        unset(_GDH_MINOR)
        unset(_GDH_DISTANCE)
        unset(_GDH_NODE)
    endif()

    # A normal variable, resolved on every configure (see above).
    set(APP_VERSION "${_APP_VERSION_DEFAULT}")
    unset(_APP_VERSION_DEFAULT)
    unset(_GDH_UPSTREAM)
endif()

# Build identity for a CMake build from a git checkout. "unknown" is the
# placeholder the flake overrides; anything else was passed explicitly and
# wins. The tree, not the commit: the deploy reuses a PR's build of an
# identical tree, whose commit (refs/pull/N/merge) never lands on main -- the
# same reason the flake stamps src-<tree>. So it is labelled "Source", never
# "Commit".
if(DEFINED APP_BUILD AND DEFINED APP_SOURCE_ID
   AND APP_BUILD STREQUAL "unknown" AND APP_SOURCE_ID STREQUAL "unknown")
    find_package(Git QUIET)
    if(GIT_FOUND AND EXISTS "${CMAKE_SOURCE_DIR}/.git")
        execute_process(
            COMMAND "${GIT_EXECUTABLE}" rev-parse "HEAD^{tree}"
            WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
            OUTPUT_VARIABLE _GDH_TREE
            RESULT_VARIABLE _GDH_TREE_RESULT
            OUTPUT_STRIP_TRAILING_WHITESPACE
            ERROR_QUIET
        )
        if(_GDH_TREE_RESULT EQUAL 0)
            string(SUBSTRING "${_GDH_TREE}" 0 12 _GDH_TREE)
            set(APP_BUILD "git")
            set(APP_SOURCE_ID "tree-${_GDH_TREE}")
        endif()
        unset(_GDH_TREE)
        unset(_GDH_TREE_RESULT)
    endif()
endif()
# --- gdh-version block: end ---

# APP_BUILD, APP_SOURCE_ID and APP_VERSION are NOT global compile definitions.
# Only src/library/tbc/buildinfo.cpp receives them (see src/library/CMakeLists.txt),
# and every tool reads them through TbcBuildInfo. As global flags they changed
# every translation unit's command line on every commit, so an identical source
# tree still recompiled everything.

# Subdirectories

add_subdirectory(src/tbc-analyse)
add_subdirectory(src/tbc-chroma-decoder)
add_subdirectory(src/tbc-chroma-decoder/encoder)
add_subdirectory(src/ld-disc-stacker)
add_subdirectory(src/ld-discmap)
add_subdirectory(src/tbc-dropout-correct)
add_subdirectory(src/tbc-export-metadata)
add_subdirectory(src/tbc-segments)
add_subdirectory(src/tbc-metadata-converter)
add_subdirectory(src/audio-align)
add_subdirectory(src/ld-lds-converter)
add_subdirectory(src/tbc-process-vbi)
add_subdirectory(src/ac3-decoder)
add_subdirectory(src/library)
add_subdirectory(src/efm-decoder)
add_subdirectory(src/tbc-video-export)

if(BUILD_TESTING)
    # Qt Test, for QTest::wheelEvent and friends: only the tests need it
    find_package(Qt6 REQUIRED COMPONENTS Test)

    add_subdirectory(src/library/filter/testfilter)
    add_subdirectory(src/library/gui/testprocessprogressrunner)
    add_subdirectory(src/library/tbc/testlinenumber)
    add_subdirectory(src/library/tbc/testmetadata)
    add_subdirectory(src/library/tbc/testvbidecoder)
    add_subdirectory(src/library/tbc/testvitcdecoder)
    add_subdirectory(src/library/tbc/testwheelguard)
    add_subdirectory(src/library/tbc/testthemedapplication)
    add_subdirectory(src/library/tbc/testtimecodestream)
    add_subdirectory(src/tbc-process-vbi/testvitccode)
    add_subdirectory(src/tbc-chroma-decoder/testsourcefield)
    add_subdirectory(src/tbc-analyse/testexportarguments)
    add_subdirectory(src/tbc-analyse/testprocessshutdown)
    add_subdirectory(src/tbc-analyse/testchromadecodername)
    add_subdirectory(src/tbc-analyse/testmetadatasave)
    add_subdirectory(src/tbc-analyse/testconfiguration)
    add_subdirectory(src/tbc-analyse/testframesnapshot)
    add_subdirectory(src/tbc-analyse/testtheme)
    add_subdirectory(src/tbc-process-vbi/testclosedcaption)
    add_subdirectory(src/tbc-export-metadata/testffmetadata)
    add_subdirectory(src/tbc-export-metadata/testclosedcaptions)
    add_subdirectory(src/tbc-analyse/testchromaconfigdialog)
    add_subdirectory(src/tbc-analyse/testthemeconfiguration)
    add_subdirectory(src/tbc-analyse/testcudapluginmanager)
    add_subdirectory(src/tbc-analyse/testcompositevectorscope)

    # Tests for the ld-decode tools.
    # Decode fixtures (.tbc + .tbc.json + .tbc.db) are tracked in-repo under
    # test-data/<system>/ (ntsc, pal, secam); the scripts copy them to a
    # build-dir output before running. Chroma tests run sequentially to
    # avoid file conflicts

    set(SCRIPTS_DIR ${CMAKE_SOURCE_DIR}/scripts)

    # --version must name the version this build resolved. It used to print
    # only branch and commit, so no host could be checked after a release, and
    # win0's then showed the "nix" / "0.0.0" placeholders. The source id is a
    # tree id, so its label is "Source", not "Commit".
    string(REGEX REPLACE "([][+.*()^$?|\\\\])" "\\\\\\1" _APP_VERSION_REGEX "${APP_VERSION}")
    add_test(NAME version-line COMMAND tbc-chroma-decoder --version)
    set_tests_properties(version-line PROPERTIES
        PASS_REGULAR_EXPRESSION "tbc-tools ${_APP_VERSION_REGEX} - Build: (nix|git|unknown) / Source: (src-|tree-|unknown)[^ ]*")
    unset(_APP_VERSION_REGEX)

    add_test(
        NAME chroma-ntsc-rgb
        COMMAND ${SCRIPTS_DIR}/test-chroma
            --build ${CMAKE_BINARY_DIR}
            --system ntsc
            --expect-psnr 25
            --expect-psnr-range 0.5
    )

    add_test(
        NAME chroma-ntsc-ycbcr
        COMMAND ${SCRIPTS_DIR}/test-chroma
            --build ${CMAKE_BINARY_DIR}
            --system ntsc
            --expect-psnr 25
            --expect-psnr-range 0.5
            --input-format yuv
    )
    set_tests_properties(chroma-ntsc-ycbcr PROPERTIES DEPENDS chroma-ntsc-rgb)

    add_test(
        NAME chroma-pal-rgb
        COMMAND ${SCRIPTS_DIR}/test-chroma
            --build ${CMAKE_BINARY_DIR}
            --system pal
            --expect-psnr 25
            --expect-psnr-range 0.5
    )
    set_tests_properties(chroma-pal-rgb PROPERTIES DEPENDS chroma-ntsc-ycbcr)

    add_test(
        NAME chroma-pal-ycbcr
        COMMAND ${SCRIPTS_DIR}/test-chroma
            --build ${CMAKE_BINARY_DIR}
            --system pal
            --expect-psnr 25
            --expect-psnr-range 0.5
            --input-format yuv
    )
    set_tests_properties(chroma-pal-ycbcr PROPERTIES DEPENDS chroma-pal-rgb)

    # Tests using pre-generated TBC files (ld-decode/ld-cut not part of this repo)
    # Note: These tests were previously named ld-cut-ntsc and decode-ntsc-cav but both
    # used the same source file. Now using pre-generated TBC, they test the same pipeline.
    add_test(
        NAME decode-pretbc-ntsc-cav
        COMMAND ${SCRIPTS_DIR}/test-decode-pretbc
            --build ${CMAKE_BINARY_DIR}
            --decoder mono --decoder ntsc2d --decoder ntsc3d
            --expect-frames 29
            --expect-bpsnr 43.3
            --expect-vbi 9151563,15925840,15925840
            --expect-efm-samples 40572
            ${CMAKE_SOURCE_DIR}/test-data/ntsc/ve-snw-cut
    )

    # nnTransform3D (the ONNX chroma model). Pinned to the CPU provider so the
    # result does not depend on the machine having a GPU or the CUDA plugin.
    # On macOS the CPU provider takes about 12 s a frame on air0 (8 GB M1), so
    # the full 29-frame clip cost six minutes of every CI run; four frames still
    # exercise the model end to end there. Other platforms decode the whole clip.
    if(APPLE)
        set(_nntransform3d_frames 4)
        set(_nntransform3d_length --length 4)
    else()
        set(_nntransform3d_frames 29)
        set(_nntransform3d_length)
    endif()
    add_test(
        NAME decode-pretbc-ntsc-nntransform3d
        COMMAND ${SCRIPTS_DIR}/test-decode-pretbc
            --build ${CMAKE_BINARY_DIR}
            --decoder nntransform3d
            ${_nntransform3d_length}
            --expect-frames ${_nntransform3d_frames}
            ${CMAKE_SOURCE_DIR}/test-data/ntsc/ve-snw-cut
    )
    set_tests_properties(decode-pretbc-ntsc-nntransform3d PROPERTIES
        ENVIRONMENT LDDECODE_NNTRANSFORM3D_PROVIDER=cpu
        DEPENDS decode-pretbc-ntsc-cav
    )

    add_test(
        NAME decode-pretbc-ntsc-clv
        COMMAND ${SCRIPTS_DIR}/test-decode-pretbc
            --build ${CMAKE_BINARY_DIR}
            --no-efm-timecodes
            --expect-frames 4
            --expect-bpsnr 37.6
            --expect-vbi 9167913,15785241,15785241
            ${CMAKE_SOURCE_DIR}/test-data/ntsc/issue176
    )

    add_test(
        NAME decode-pretbc-pal-cav
        COMMAND ${SCRIPTS_DIR}/test-decode-pretbc
            --build ${CMAKE_BINARY_DIR}
            --pal
            --decoder mono --decoder pal2d --decoder transform2d --decoder transform3d
            --expect-frames 4
            --expect-bpsnr 38.4
            --expect-vbi 9151527,16065688,16065688
            --expect-vitc 2,10,8,13,4,3,0,1
            --expect-efm-samples 5292
            ${CMAKE_SOURCE_DIR}/test-data/pal/jason-testpattern
    )

    add_test(
        NAME decode-pretbc-pal-clv
        COMMAND ${SCRIPTS_DIR}/test-decode-pretbc
            --build ${CMAKE_BINARY_DIR}
            --pal
            --no-efm
            --expect-frames 9
            --expect-bpsnr 30.3
            --expect-vbi 0,8449774,8449774
            ${CMAKE_SOURCE_DIR}/test-data/pal/kagemusha-leadout-cbar
    )

    add_test(
        NAME decode-pretbc-pal-ggv
        COMMAND ${SCRIPTS_DIR}/test-decode-pretbc
            --build ${CMAKE_BINARY_DIR}
            --pal
            --no-efm  # GGV discs do not contain EFM data
            --expect-frames 24
            --expect-vbi 9152512,15730528,15730528
            ${CMAKE_SOURCE_DIR}/test-data/pal/ggv-mb-1khz
    )

    # SECAM/ME-SECAM fixtures: 10-frame FLAC-Chop snips (fields 1-20) of
    # Quadruplex/tape captures, plus RF-capture snips; see
    # test-data/secam/README.md for provenance and FLAC restore commands.
    # Expectations measured on the snips: etienne bPSNR median 47.3 dB
    # (min 45.9), tape275 bPSNR median 32.2 dB (min 30.3).
    # The etienne fixture is combined luma+chroma, so the SECAM FM decoder
    # runs in-chain on it; the tape275 fixture is a split Y/C pair, so the
    # luma .tbc runs mono in-chain and the _chroma.tbc fixture exercises
    # the SECAM FM decoder directly on the restored FM block.
    add_test(
        NAME decode-pretbc-secam-etienne-cbars
        COMMAND ${SCRIPTS_DIR}/test-decode-pretbc
            --build ${CMAKE_BINARY_DIR}
            --pal
            --no-efm  # tape sources carry no EFM data
            --decoder mono --decoder secam
            --expect-frames 10
            --expect-bpsnr 45
            ${CMAKE_SOURCE_DIR}/test-data/secam/secam-etienne-cbars-10f
            ${CMAKE_BINARY_DIR}/testout/decode-secam-etienne-cbars
    )

    add_test(
        NAME decode-pretbc-mesecam-tape275
        COMMAND ${SCRIPTS_DIR}/test-decode-pretbc
            --build ${CMAKE_BINARY_DIR}
            --pal
            --no-efm  # tape sources carry no EFM data
            --decoder mono
            --expect-frames 9
            --expect-bpsnr 30
            ${CMAKE_SOURCE_DIR}/test-data/secam/mesecam-tape275-testcard-10f
            ${CMAKE_BINARY_DIR}/testout/decode-mesecam-tape275
    )

    add_test(
        NAME decode-pretbc-mesecam-tape275-chroma
        COMMAND ${SCRIPTS_DIR}/test-decode-pretbc
            --build ${CMAKE_BINARY_DIR}
            --pal
            --no-efm  # tape sources carry no EFM data
            --decoder secam
            --expect-frames 9
            ${CMAKE_SOURCE_DIR}/test-data/secam/mesecam-tape275-testcard-10f_chroma
            ${CMAKE_BINARY_DIR}/testout/decode-mesecam-tape275-chroma
    )

    # Targeted support/regression checks:
    # decode using a freshly generated SQLite metadata DB from current fixtures.
    add_test(
        NAME decode-pretbc-freshdb-ntsc-clv
        COMMAND ${SCRIPTS_DIR}/test-decode-pretbc
            --build ${CMAKE_BINARY_DIR}
            --fresh-db-decode
            --no-efm-timecodes
            --expect-frames 4
            --expect-bpsnr 37.6
            --expect-vbi 9167913,15785241,15785241
            ${CMAKE_SOURCE_DIR}/test-data/ntsc/issue176
            ${CMAKE_BINARY_DIR}/testout/decode-freshdb-ntsc-clv
    )
    set_tests_properties(decode-pretbc-freshdb-ntsc-clv PROPERTIES
        LABELS "decode-targeted;decode-regression"
    )

    add_test(
        NAME decode-pretbc-freshdb-pal-clv
        COMMAND ${SCRIPTS_DIR}/test-decode-pretbc
            --build ${CMAKE_BINARY_DIR}
            --fresh-db-decode
            --pal
            --no-efm
            --expect-frames 9
            --expect-bpsnr 30.3
            --expect-vbi 0,8449774,8449774
            ${CMAKE_SOURCE_DIR}/test-data/pal/kagemusha-leadout-cbar
            ${CMAKE_BINARY_DIR}/testout/decode-freshdb-pal-clv
    )
    set_tests_properties(decode-pretbc-freshdb-pal-clv PROPERTIES
        LABELS "decode-targeted;decode-regression"
    )
endif()
