cmake_minimum_required(VERSION 3.25)
project(Hermit VERSION 1.0.0 LANGUAGES C CXX)

# The full release version shown by hmt --version, hermitd, /api/health and the Manager, and the
# ProductVersion text of hmt.exe. packaging\release-local.ps1 sets it to the tag version (e.g.
# 0.1.0-beta.1); file versions stay numeric (PROJECT_VERSION). It lands unescaped in C++, JSON and
# .rc strings, hence the character check.
set(WSM_VERSION_LABEL "${PROJECT_VERSION}" CACHE STRING "Release version: ${PROJECT_VERSION} or ${PROJECT_VERSION}-<suffix>")
string(FIND "${WSM_VERSION_LABEL}" "${PROJECT_VERSION}-" _wsm_label_pos)
if(NOT WSM_VERSION_LABEL MATCHES "^[0-9A-Za-z][0-9A-Za-z._-]*$" OR
   NOT (WSM_VERSION_LABEL STREQUAL PROJECT_VERSION OR _wsm_label_pos EQUAL 0))
    message(FATAL_ERROR "WSM_VERSION_LABEL '${WSM_VERSION_LABEL}' must be ${PROJECT_VERSION} or ${PROJECT_VERSION}-<suffix> of [0-9A-Za-z._-]")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC)
    add_compile_options(/W4 /utf-8 /EHsc /MP)
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
endif()

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")

# Vendored nlohmann/json 3.12.0 (single header, MIT). The pin fails the configure on any change.
file(SHA256 "${PROJECT_SOURCE_DIR}/vendor/nlohmann/json.hpp" _hermit_json_sha256)
if(NOT _hermit_json_sha256 STREQUAL "aaf127c04cb31c406e5b04a63f1ae89369fccde6d8fa7cdda1ed4f32dfc5de63")
    message(FATAL_ERROR "vendor/nlohmann/json.hpp hash mismatch")
endif()
add_library(nlohmann_json INTERFACE)
target_include_directories(nlohmann_json INTERFACE "${PROJECT_SOURCE_DIR}/vendor")

# Vendored TweetNaCl 20140427 (public domain): the Ed25519 check of a release's signed
# SHA256SUMS file before an update installs (L-115). Pinned like json.hpp.
foreach(_f "tweetnacl.c=02e65bc3013ff2168983365e55906bc783c4c7e0a60d8100f17bb303a17175c4"
           "tweetnacl.h=43f29ad721d9927b747b0100ab4160c119e7bb180c7c98a66e4bf79d31244287")
    string(REPLACE "=" ";" _pair "${_f}")
    list(GET _pair 0 _name)
    list(GET _pair 1 _want)
    file(SHA256 "${PROJECT_SOURCE_DIR}/vendor/tweetnacl/${_name}" _got)
    if(NOT _got STREQUAL _want)
        message(FATAL_ERROR "vendor/tweetnacl/${_name} hash mismatch")
    endif()
endforeach()
add_library(tweetnacl STATIC vendor/tweetnacl/tweetnacl.c src/wsm-runtime/src/tweetnacl_randombytes.c)
target_include_directories(tweetnacl PUBLIC "${PROJECT_SOURCE_DIR}/vendor/tweetnacl")
target_link_libraries(tweetnacl PRIVATE bcrypt)
if(MSVC)
    set_source_files_properties(vendor/tweetnacl/tweetnacl.c PROPERTIES COMPILE_OPTIONS "/W0")
endif()

# The release signing public key hermitd checks update signatures with (L-115). Release builds
# set HERMIT_REQUIRE_RELEASE_KEY=ON: a release without the key would refuse every update.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/packaging/release-signing-key.txt")
file(STRINGS "${PROJECT_SOURCE_DIR}/packaging/release-signing-key.txt" _hermit_key REGEX "^[^#]")
string(STRIP "${_hermit_key}" _hermit_key)
if(_hermit_key STREQUAL "none")
    set(HERMIT_RELEASE_KEY_HEX "")
elseif(_hermit_key MATCHES "^[0-9a-f]+$")
    string(LENGTH "${_hermit_key}" _hermit_key_len)
    if(NOT _hermit_key_len EQUAL 64)
        message(FATAL_ERROR "packaging/release-signing-key.txt: the key must be 64 lowercase hex digits")
    endif()
    set(HERMIT_RELEASE_KEY_HEX "${_hermit_key}")
else()
    message(FATAL_ERROR "packaging/release-signing-key.txt must hold 64 lowercase hex digits or 'none'")
endif()
option(HERMIT_REQUIRE_RELEASE_KEY "Fail the configure without a release signing key (release builds)" OFF)
if(HERMIT_REQUIRE_RELEASE_KEY AND HERMIT_RELEASE_KEY_HEX STREQUAL "")
    message(FATAL_ERROR "packaging/release-signing-key.txt holds no release signing key ('none'). "
        "A release build needs it, or its hermitd refuses every update. Add the public key first.")
endif()

add_subdirectory(src/wsm-proto)
add_subdirectory(src/wsm-core)
add_subdirectory(src/wsm-compositor)
add_subdirectory(src/wsm-services)
add_subdirectory(src/wsm-runtime)
add_subdirectory(src/hermit-cli)
add_subdirectory(src/hermit-bench)   # P5 H1: a development tool, never packaged

enable_testing()
add_subdirectory(tests)
