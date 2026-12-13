# P5 H1: hermit-bench, a development tool. It is never packaged (packaging/build-release.ps1 does
# not copy it); copy it next to a hermitd.exe to measure that install (the API token goes only to
# the hermitd.exe beside it).
add_executable(hermit-bench main.cpp)
target_include_directories(hermit-bench PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(hermit-bench PRIVATE wsm-core nlohmann_json dxgi psapi)
