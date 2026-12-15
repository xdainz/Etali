cmake_minimum_required(VERSION 3.16)
project(etali VERSION 1.2.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release)
endif()

# Release binaries: also link the C++ runtime statically, so the binary only
# needs the OS itself (use with vcpkg's static triplets for curl/jsoncpp).
option(ETALI_STATIC "Link the C++ runtime statically" OFF)
if(ETALI_STATIC AND MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

find_package(CURL REQUIRED)

# jsoncpp: use its CMake package when available (Fedora, Debian/Ubuntu, vcpkg),
# otherwise fall back to pkg-config (e.g. Homebrew).
find_package(jsoncpp CONFIG QUIET)
if(TARGET JsonCpp::JsonCpp)
    set(JSONCPP_TARGET JsonCpp::JsonCpp)
elseif(TARGET jsoncpp_lib)
    set(JSONCPP_TARGET jsoncpp_lib)
else()
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(JSONCPP REQUIRED IMPORTED_TARGET jsoncpp)
    set(JSONCPP_TARGET PkgConfig::JSONCPP)
endif()

add_executable(etali
    main.cpp
    cli/help.cpp
    cli/render.cpp
    cli/term.cpp
    cli/signature.cpp
    cli/update.cpp
    fetch/fetch.cpp
    parse/parse_json.cpp
    third_party/monocypher/monocypher.c
    third_party/monocypher/monocypher-ed25519.c
)

target_compile_definitions(etali PRIVATE ETALI_VERSION="${PROJECT_VERSION}")
if(MSVC)
    target_compile_options(etali PRIVATE /W3)
else()
    target_compile_options(etali PRIVATE -Wall -Wextra)
endif()
if(WIN32)
    # windows.h (also pulled in by curl.h) defines min/max macros that break std::min/std::max
    target_compile_definitions(etali PRIVATE NOMINMAX)
    # MSVC deprecates getenv in favor of _dupenv_s; read-only use is fine
    target_compile_definitions(etali PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()
target_link_libraries(etali PRIVATE CURL::libcurl ${JSONCPP_TARGET})
if(ETALI_STATIC AND NOT MSVC AND NOT APPLE)
    target_link_options(etali PRIVATE -static-libstdc++ -static-libgcc)
endif()

include(GNUInstallDirs)
install(TARGETS etali RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
