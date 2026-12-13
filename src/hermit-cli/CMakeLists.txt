add_library(hermit-cli-lib STATIC
    src/remote_command.cpp
    src/cli_args.cpp
    src/cli_control.cpp
    src/session.cpp
    src/hermitenv.cpp
    src/cwd.cpp
    src/integrate.cpp
)
target_include_directories(hermit-cli-lib
    PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include" "${PROJECT_SOURCE_DIR}/src/wsm-runtime/include"
    PRIVATE "${PROJECT_BINARY_DIR}/src/wsm-runtime/generated"
)
target_link_libraries(hermit-cli-lib PUBLIC wsm-core wsm-appman nlohmann_json ws2_32)   # wsm-appman: the share policy

# The exe name comes from wsm::product::kUserCliExe, the single source for it.
file(STRINGS "${PROJECT_SOURCE_DIR}/src/wsm-core/include/wsm/product.hpp" _hermit_cli_line
     REGEX "kUserCliExe = L\"[A-Za-z0-9_-]+\\.exe\"")
string(REGEX REPLACE ".*L\"([A-Za-z0-9_-]+)\\.exe\".*" "\\1" HERMIT_CLI_NAME "${_hermit_cli_line}")
if(NOT HERMIT_CLI_NAME MATCHES "^[A-Za-z0-9_-]+$")
    message(FATAL_ERROR "kUserCliExe not found in wsm/product.hpp")
endif()

add_executable(hermit src/main.cpp)
target_link_libraries(hermit PRIVATE hermit-cli-lib)
# UTF-8 code page and long paths (TD-28, L-113), like every Hermit program.
target_sources(hermit PRIVATE "${PROJECT_SOURCE_DIR}/src/wsm-runtime/hermit.manifest")
set_target_properties(hermit PROPERTIES OUTPUT_NAME "${HERMIT_CLI_NAME}")

# Version resource (ProductVersion = WSM_VERSION_LABEL), read by verify-release.ps1 (A2-7 L3).
# Compiled with rc.exe directly, as wsm.rc is (the Ninja RC rule passes "-I dir", which this rc rejects).
configure_file("${CMAKE_CURRENT_SOURCE_DIR}/hermit-version.rc.in" "${CMAKE_CURRENT_BINARY_DIR}/hermit-version.rc" @ONLY)
set(HERMIT_VERSION_RES "${CMAKE_CURRENT_BINARY_DIR}/hermit-version.res")
add_custom_command(OUTPUT "${HERMIT_VERSION_RES}"
    COMMAND "${CMAKE_RC_COMPILER}" /nologo /fo "${HERMIT_VERSION_RES}" "${CMAKE_CURRENT_BINARY_DIR}/hermit-version.rc"
    DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/hermit-version.rc")
add_custom_target(hermit_version_res DEPENDS "${HERMIT_VERSION_RES}")
add_dependencies(hermit hermit_version_res)
target_link_options(hermit PRIVATE "${HERMIT_VERSION_RES}")
