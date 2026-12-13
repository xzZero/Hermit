add_executable(wsm_core_tests wsm_core_tests.cpp)
target_link_libraries(wsm_core_tests PRIVATE
    wsm-core
    wsm-compositor
    wsm-appman
)
add_test(NAME wsm_core_tests COMMAND wsm_core_tests)

add_executable(wsm_app_sync_tests wsm_app_sync_tests.cpp)
target_link_libraries(wsm_app_sync_tests PRIVATE wsm-appman)
target_compile_definitions(wsm_app_sync_tests PRIVATE WSM_TEST_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fixtures/setup_assistant")
add_test(NAME wsm_app_sync_tests COMMAND wsm_app_sync_tests)

add_executable(wsm_qmp_input_tests wsm_qmp_input_tests.cpp)
add_executable(wsm_child_process_tests wsm_child_process_tests.cpp)
target_link_libraries(wsm_child_process_tests PRIVATE wsm-appman)
add_test(NAME wsm_child_process_tests COMMAND wsm_child_process_tests)
target_link_libraries(wsm_qmp_input_tests PRIVATE wsm-core)
add_test(NAME wsm_qmp_input_tests COMMAND wsm_qmp_input_tests)

add_executable(wsm_fullscreen_tests wsm_fullscreen_tests.cpp)
target_link_libraries(wsm_fullscreen_tests PRIVATE wsm-compositor)
add_test(NAME wsm_fullscreen_tests COMMAND wsm_fullscreen_tests)

add_executable(wsm_qmp_inheritance_tests wsm_qmp_inheritance_tests.cpp)
target_link_libraries(wsm_qmp_inheritance_tests PRIVATE wsm-core)
add_test(NAME wsm_qmp_inheritance_tests COMMAND wsm_qmp_inheritance_tests)

add_executable(wsm_runtime_storage_tests wsm_runtime_storage_tests.cpp)
target_link_libraries(wsm_runtime_storage_tests PRIVATE wsm-appman)
add_test(NAME wsm_runtime_storage_tests COMMAND wsm_runtime_storage_tests)

# Bundled MSYS2 bash if present, else Git for Windows' bash found through PATH or its default
# folder (L-201: find_test_bash.cmake). -DWSM_TEST_BASH=<bash.exe> overrides the search.
include("${CMAKE_CURRENT_SOURCE_DIR}/find_test_bash.cmake")
if(NOT WSM_TEST_BASH)
    wsm_find_test_bash(_wsm_bash "${PROJECT_SOURCE_DIR}")
    set(WSM_TEST_BASH "${_wsm_bash}" CACHE FILEPATH "bash for the shell tests" FORCE)
endif()
# The path goes into C++ string literals (HERMIT_TEST_BASH=L"..."), where a backslash from
# -DWSM_TEST_BASH=F:\Program Files\... would be an escape: use forward slashes.
file(TO_CMAKE_PATH "${WSM_TEST_BASH}" WSM_TEST_BASH)
# A missing bash fails configure instead of silently dropping the shell tests (L-201).
option(WSM_REQUIRE_BASH_TESTS "Fail configure when no bash is found for the bash tests" ON)
if(WSM_REQUIRE_BASH_TESTS AND NOT WSM_TEST_BASH)
    message(FATAL_ERROR "No bash was found for the shell tests. Install Git for Windows, or set "
                        "-DWSM_TEST_BASH=<path to bash.exe>, or build without them: -DWSM_REQUIRE_BASH_TESTS=OFF")
endif()
add_test(NAME hermit_find_test_bash_tests COMMAND "${CMAKE_COMMAND}" "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/find-test-bash-work"
         -P "${CMAKE_CURRENT_SOURCE_DIR}/find-test-bash-tests.cmake")
if(WSM_TEST_BASH)
    add_executable(wsm_recovery_script_tests wsm_recovery_script_tests.cpp)
    target_link_libraries(wsm_recovery_script_tests PRIVATE wsm-appman)
    add_test(NAME wsm_recovery_script_tests COMMAND wsm_recovery_script_tests "${WSM_TEST_BASH}")
    # The login-window restart only after a logout, never during a slow first automatic login.
    add_executable(hermit_desktop_probe_tests hermit_desktop_probe_tests.cpp)
    target_link_libraries(hermit_desktop_probe_tests PRIVATE wsm-appman)
    add_test(NAME hermit_desktop_probe_tests COMMAND hermit_desktop_probe_tests "${WSM_TEST_BASH}")
    # P3 R2 (TD-18): the erase target is the one disk of the VM's exact size.
    add_test(NAME hermit_pick_disk_tests COMMAND "${WSM_TEST_BASH}"
        "${CMAKE_CURRENT_SOURCE_DIR}/hermit-pick-disk-tests.sh"
        "${PROJECT_SOURCE_DIR}/src/wsm-guest/provision/wsm-pick-disk.sh")
    # Dynamic resources D2: the APFS grow after a disk grow names only the system's disk.
    add_test(NAME hermit_grow_disk_tests COMMAND "${WSM_TEST_BASH}"
        "${CMAKE_CURRENT_SOURCE_DIR}/hermit-grow-disk-tests.sh"
        "${PROJECT_SOURCE_DIR}/src/wsm-guest/agent/wsm-grow-disk.sh")
    # L-320: a repair sets the existing account's password (an import has its source's).
    add_test(NAME hermit_offline_setup_tests COMMAND "${WSM_TEST_BASH}"
        "${CMAKE_CURRENT_SOURCE_DIR}/hermit-offline-setup-tests.sh"
        "${PROJECT_SOURCE_DIR}/src/wsm-guest/provision/wsm-offline-setup.sh")
    add_test(NAME wsm_stage_installer_tests COMMAND "${WSM_TEST_BASH}"
        "${CMAKE_CURRENT_SOURCE_DIR}/wsm-stage-installer-tests.sh"
        "${PROJECT_SOURCE_DIR}/src/wsm-guest/provision/wsm-stage-installer.sh")
endif()

add_executable(hermit_product_tests hermit_product_tests.cpp)
target_link_libraries(hermit_product_tests PRIVATE wsm-appman)
target_compile_definitions(hermit_product_tests PRIVATE WSM_TEST_VERSION_LABEL="${WSM_VERSION_LABEL}")
add_test(NAME hermit_product_tests COMMAND hermit_product_tests)

# Clean break (0.3.0): no trace of the earlier product name in the public tree or in the built programs.
add_test(NAME hermit_old_name_check
    COMMAND powershell -NoProfile -ExecutionPolicy Bypass -File "${CMAKE_CURRENT_SOURCE_DIR}/old_name_check.ps1"
    -Root "${PROJECT_SOURCE_DIR}" -BinDir "$<TARGET_FILE_DIR:wsmd>")
add_test(NAME fork_hygiene_check
    COMMAND powershell -NoProfile -ExecutionPolicy Bypass -File "${CMAKE_CURRENT_SOURCE_DIR}/fork_hygiene_check.ps1")

# Packaging safety (L-13, GPL source bundle); the script lives with the packaging it checks.
add_test(NAME hermit_packaging_tests
    COMMAND powershell -NoProfile -ExecutionPolicy Bypass -File "${PROJECT_SOURCE_DIR}/packaging/tests/packaging-tests.ps1")

# P3 I3: the instance rule (no hermit-default or runtime-ready.json literal in src outside
# product.hpp and vm_paths.*) fails on a fixture tree that breaks it and passes on one that does not.
add_test(NAME fork_hygiene_instance_rule_bad
    COMMAND powershell -NoProfile -ExecutionPolicy Bypass -File "${CMAKE_CURRENT_SOURCE_DIR}/fork_hygiene_check.ps1"
    -Root "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/hygiene-instance/bad")
set_tests_properties(fork_hygiene_instance_rule_bad PROPERTIES PASS_REGULAR_EXPRESSION "2 WSM identifier")
add_test(NAME fork_hygiene_instance_rule_allowed
    COMMAND powershell -NoProfile -ExecutionPolicy Bypass -File "${CMAKE_CURRENT_SOURCE_DIR}/fork_hygiene_check.ps1"
    -Root "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/hygiene-instance/allowed")
# Owner 2026-12-10: a root *.md naming WSM's author as a contact (the @ handle) fails; the upstream credit
# (author name without @, link to the upstream repository) passes.
add_test(NAME fork_hygiene_md_contact_bad
    COMMAND powershell -NoProfile -ExecutionPolicy Bypass -File "${CMAKE_CURRENT_SOURCE_DIR}/fork_hygiene_check.ps1"
    -Root "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/hygiene-md/bad")
set_tests_properties(fork_hygiene_md_contact_bad PROPERTIES PASS_REGULAR_EXPRESSION "1 WSM identifier")
# A docs *.md holding a BEL (an escape-processed \a in a Windows path) fails.
add_test(NAME fork_hygiene_docs_control_bad
    COMMAND powershell -NoProfile -ExecutionPolicy Bypass -File "${CMAKE_CURRENT_SOURCE_DIR}/fork_hygiene_check.ps1"
    -Root "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/hygiene-docs/bad")
set_tests_properties(fork_hygiene_docs_control_bad PROPERTIES PASS_REGULAR_EXPRESSION "STATUS.md:4: control character 0x07[\r\n]+fork_hygiene_check: 1 WSM identifier")
# GI1: DEL and the C1 controls (U+0080-U+009F) fail too, and so does a docs *.md that is not
# UTF-8; non-ASCII UTF-8 text (its bytes 0x80-0x9F are inside multibyte sequences) passes.
add_test(NAME fork_hygiene_docs_control_del
    COMMAND powershell -NoProfile -ExecutionPolicy Bypass -File "${CMAKE_CURRENT_SOURCE_DIR}/fork_hygiene_check.ps1"
    -Root "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/hygiene-docs/del")
set_tests_properties(fork_hygiene_docs_control_del PROPERTIES PASS_REGULAR_EXPRESSION "STATUS.md:4: control character 0x7F[\r\n]+fork_hygiene_check: 1 WSM identifier")
add_test(NAME fork_hygiene_docs_control_c1
    COMMAND powershell -NoProfile -ExecutionPolicy Bypass -File "${CMAKE_CURRENT_SOURCE_DIR}/fork_hygiene_check.ps1"
    -Root "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/hygiene-docs/c1")
set_tests_properties(fork_hygiene_docs_control_c1 PROPERTIES PASS_REGULAR_EXPRESSION "STATUS.md:4: control character 0x85[\r\n]+fork_hygiene_check: 1 WSM identifier")
add_test(NAME fork_hygiene_docs_not_utf8
    COMMAND powershell -NoProfile -ExecutionPolicy Bypass -File "${CMAKE_CURRENT_SOURCE_DIR}/fork_hygiene_check.ps1"
    -Root "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/hygiene-docs/notutf8")
set_tests_properties(fork_hygiene_docs_not_utf8 PROPERTIES PASS_REGULAR_EXPRESSION "STATUS.md: not valid UTF-8[\r\n]+fork_hygiene_check: 1 WSM identifier")
add_test(NAME fork_hygiene_docs_utf8_allowed
    COMMAND powershell -NoProfile -ExecutionPolicy Bypass -File "${CMAKE_CURRENT_SOURCE_DIR}/fork_hygiene_check.ps1"
    -Root "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/hygiene-docs/utf8")
add_test(NAME fork_hygiene_md_contact_allowed
    COMMAND powershell -NoProfile -ExecutionPolicy Bypass -File "${CMAKE_CURRENT_SOURCE_DIR}/fork_hygiene_check.ps1"
    -Root "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/hygiene-md/allowed")

# P3 B1: the native build's pins agree with reims_contract.hpp; a bad pins file is refused.
add_test(NAME reims_pins_check
    COMMAND powershell -NoProfile -ExecutionPolicy Bypass -File "${CMAKE_CURRENT_SOURCE_DIR}/reims_pins_check.ps1")
add_test(NAME reims_pins_check_refuses_bad
    COMMAND powershell -NoProfile -ExecutionPolicy Bypass -File "${CMAKE_CURRENT_SOURCE_DIR}/reims_pins_check.ps1"
    -Env "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/reims-pins/bad.env")
set_tests_properties(reims_pins_check_refuses_bad PROPERTIES PASS_REGULAR_EXPRESSION "REIMS_REV .* differs from kReimsRev")

# Alpha checklist: the downloaded-release checker passes a good fake release and fails each broken one.
add_test(NAME hermit_verify_release_tests
    COMMAND powershell -NoProfile -ExecutionPolicy Bypass -File "${PROJECT_SOURCE_DIR}/packaging/tests/verify-release-tests.ps1")
# A2-7 L3: verify-release.ps1 reads the version from hmt.exe's ProductVersion, so the build sets it:
# the full release version (WSM_VERSION_LABEL) as text, and project(VERSION) as the numeric file version.
add_test(NAME hermit_cli_product_version
    COMMAND powershell -NoProfile -Command
    "$i = (Get-Item -LiteralPath '$<TARGET_FILE:hermit>').VersionInfo; $n = '{0}.{1}.{2}' -f $i.FileMajorPart, $i.FileMinorPart, $i.FileBuildPart; if ($i.ProductVersion -ne '${WSM_VERSION_LABEL}' -or $n -ne '${PROJECT_VERSION}' -or $i.FilePrivatePart -ne 0) { Write-Host \"ProductVersion '$($i.ProductVersion)', file version $n.$($i.FilePrivatePart), expected '${WSM_VERSION_LABEL}' and ${PROJECT_VERSION}.0\"; exit 1 }")

# L-113: every Hermit program embeds hermit.manifest (long paths, UTF-8 code page). The manifest
# resource is plain UTF-8 text inside the exe, so a byte search finds it.
foreach(t hermit wsm wsmd WsmManager wsmlaunch)
    add_test(NAME hermit_manifest_${t}
        COMMAND powershell -NoProfile -Command
        "$s = [Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes('$<TARGET_FILE:${t}>')); if ($s -notmatch '<longPathAware[^>]*>true</longPathAware>' -or $s -notmatch '<activeCodePage[^>]*>UTF-8</activeCodePage>') { Write-Host '$<TARGET_FILE_NAME:${t}> does not embed hermit.manifest (longPathAware, activeCodePage UTF-8)'; exit 1 }")
endforeach()

# P3 M3.6-F G2: the QEMU ship gate refuses an unpatched or unpinned QEMU.
add_test(NAME hermit_qemu_gate_tests
    COMMAND powershell -NoProfile -ExecutionPolicy Bypass -File "${PROJECT_SOURCE_DIR}/packaging/tests/qemu-gate-tests.ps1")

# A2-14: packaging/release-local.ps1 mirrors every release.yml step and pinned input.
add_test(NAME hermit_release_drift_tests
    COMMAND powershell -NoProfile -ExecutionPolicy Bypass -File "${PROJECT_SOURCE_DIR}/packaging/tests/release-drift-tests.ps1")

add_executable(hermit_remote_command_tests hermit_remote_command_tests.cpp)
target_link_libraries(hermit_remote_command_tests PRIVATE hermit-cli-lib)
if(WSM_TEST_BASH)
    add_test(NAME hermit_remote_command_tests COMMAND hermit_remote_command_tests "${WSM_TEST_BASH}")
else()
    add_test(NAME hermit_remote_command_tests COMMAND hermit_remote_command_tests)
endif()

add_executable(hermit_port_forward_tests hermit_port_forward_tests.cpp)
target_include_directories(hermit_port_forward_tests PRIVATE "${PROJECT_SOURCE_DIR}/src/wsm-runtime/include")
add_test(NAME hermit_port_forward_tests COMMAND hermit_port_forward_tests)

add_executable(hermit_paths_tests hermit_paths_tests.cpp)
target_include_directories(hermit_paths_tests PRIVATE "${PROJECT_SOURCE_DIR}/src/wsm-runtime/include")
target_compile_definitions(hermit_paths_tests PRIVATE HERMIT_PATHS_VECTORS="${CMAKE_CURRENT_SOURCE_DIR}/fixtures/hermit_paths_vectors.tsv"
    HERMIT_SHARES_TABLE="${CMAKE_CURRENT_SOURCE_DIR}/fixtures/hermit_shares.tsv")
target_link_libraries(hermit_paths_tests PRIVATE wsm-appman)
add_test(NAME hermit_paths_tests COMMAND hermit_paths_tests)
if(WSM_TEST_BASH)
    add_test(NAME hmtpath_tests COMMAND "${WSM_TEST_BASH}" "${CMAKE_CURRENT_SOURCE_DIR}/hmtpath-tests.sh"
        "${PROJECT_SOURCE_DIR}/src/wsm-guest/agent/hmtpath.sh"
        "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/hermit_paths_vectors.tsv"
        "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/hermit_shares.tsv")
endif()

add_executable(hermit_config_tests hermit_config_tests.cpp)
target_include_directories(hermit_config_tests PRIVATE
    "${PROJECT_SOURCE_DIR}/src/wsm-core/include" "${PROJECT_SOURCE_DIR}/src/wsm-runtime/include")
add_test(NAME hermit_config_tests COMMAND hermit_config_tests)
add_executable(hermit_host_proxy_tests hermit_host_proxy_tests.cpp)
target_include_directories(hermit_host_proxy_tests PRIVATE "${PROJECT_SOURCE_DIR}/src/wsm-runtime/include")
add_test(NAME hermit_host_proxy_tests COMMAND hermit_host_proxy_tests)
if(WSM_TEST_BASH)
    add_test(NAME hermit_boot_tests COMMAND "${WSM_TEST_BASH}" "${CMAKE_CURRENT_SOURCE_DIR}/hermit-boot-tests.sh"
        "${PROJECT_SOURCE_DIR}/src/wsm-guest/agent/hermit-boot.sh")
    add_test(NAME hermit_sim_tests COMMAND "${WSM_TEST_BASH}" "${CMAKE_CURRENT_SOURCE_DIR}/hmt-sim-tests.sh"
        "${PROJECT_SOURCE_DIR}/src/wsm-guest/agent/hmt-sim.sh")
endif()

add_executable(hermit_http_message_tests hermit_http_message_tests.cpp)
target_link_libraries(hermit_http_message_tests PRIVATE wsm-appman)
add_test(NAME hermit_http_message_tests COMMAND hermit_http_message_tests)

add_executable(hermit_api_router_tests hermit_api_router_tests.cpp)
target_link_libraries(hermit_api_router_tests PRIVATE wsm-appman)
add_test(NAME hermit_api_router_tests COMMAND hermit_api_router_tests)

add_executable(hermit_secret_tests hermit_secret_tests.cpp)
target_link_libraries(hermit_secret_tests PRIVATE wsm-appman)
add_test(NAME hermit_secret_tests COMMAND hermit_secret_tests)

add_executable(hermit_http_server_tests hermit_http_server_tests.cpp)
target_link_libraries(hermit_http_server_tests PRIVATE wsm-appman)
add_test(NAME hermit_http_server_tests COMMAND hermit_http_server_tests)

add_executable(hermit_wsmd_routes_tests hermit_wsmd_routes_tests.cpp)
target_link_libraries(hermit_wsmd_routes_tests PRIVATE wsm-appman)
add_dependencies(hermit_wsmd_routes_tests fake_reims_ctl)
add_test(NAME hermit_wsmd_routes_tests COMMAND hermit_wsmd_routes_tests $<TARGET_FILE:fake_reims_ctl>)

# 0.3.2: the Xcode .xip check (setup wizard, Settings > Developer).
add_executable(hermit_xcode_xip_tests hermit_xcode_xip_tests.cpp)
target_link_libraries(hermit_xcode_xip_tests PRIVATE wsm-appman)
add_test(NAME hermit_xcode_xip_tests COMMAND hermit_xcode_xip_tests)

add_executable(fake_reims_ctl fake_reims_ctl.cpp)
add_executable(hermit_reims_runner_tests hermit_reims_runner_tests.cpp)
target_link_libraries(hermit_reims_runner_tests PRIVATE wsm-appman)
add_dependencies(hermit_reims_runner_tests fake_reims_ctl)
add_test(NAME hermit_reims_runner_tests COMMAND hermit_reims_runner_tests $<TARGET_FILE:fake_reims_ctl>)

add_executable(hermit_api_client_tests hermit_api_client_tests.cpp)
target_link_libraries(hermit_api_client_tests PRIVATE wsm-appman)
add_test(NAME hermit_api_client_tests COMMAND hermit_api_client_tests)

add_executable(hermit_cli_args_tests hermit_cli_args_tests.cpp)
target_link_libraries(hermit_cli_args_tests PRIVATE hermit-cli-lib)
add_test(NAME hermit_cli_args_tests COMMAND hermit_cli_args_tests)

add_executable(hermit_cli_control_tests hermit_cli_control_tests.cpp)
target_link_libraries(hermit_cli_control_tests PRIVATE hermit-cli-lib wsm-appman)
add_test(NAME hermit_cli_control_tests COMMAND hermit_cli_control_tests)

add_executable(hermit_fake_ssh fake_ssh.cpp)
add_executable(hermit_session_tests hermit_session_tests.cpp)
target_link_libraries(hermit_session_tests PRIVATE hermit-cli-lib)
target_compile_definitions(hermit_session_tests PRIVATE HERMIT_FAKE_SSH="$<TARGET_FILE:hermit_fake_ssh>")
add_dependencies(hermit_session_tests hermit_fake_ssh)
add_test(NAME hermit_session_tests COMMAND hermit_session_tests)

add_executable(hermit_interop_tests hermit_interop_tests.cpp)
target_link_libraries(hermit_interop_tests PRIVATE wsm-appman)
add_test(NAME hermit_interop_tests COMMAND hermit_interop_tests)
if(WSM_TEST_BASH)   # Git for Windows: Authenticode-signed, not by Microsoft
    target_compile_definitions(hermit_interop_tests PRIVATE HERMIT_OTHER_SIGNED=L"${WSM_TEST_BASH}")
endif()

if(WSM_TEST_BASH)
    add_test(NAME hermit_interop_shim_tests COMMAND "${WSM_TEST_BASH}" "${CMAKE_CURRENT_SOURCE_DIR}/hermit-interop-shim-tests.sh"
        "${PROJECT_SOURCE_DIR}/src/wsm-guest/agent/hermit-interop.sh")
    add_test(NAME hermit_git_credential_helper_tests COMMAND "${WSM_TEST_BASH}"   # P4 E3
        "${CMAKE_CURRENT_SOURCE_DIR}/hermit-git-credential-tests.sh"
        "${PROJECT_SOURCE_DIR}/src/wsm-guest/agent/git-credential-hermit.sh")
endif()

add_executable(hermit_env_tests hermit_env_tests.cpp)
target_link_libraries(hermit_env_tests PRIVATE hermit-cli-lib)
add_test(NAME hermit_env_tests COMMAND hermit_env_tests)

add_executable(hermit_port_forwarder_tests hermit_port_forwarder_tests.cpp)
target_link_libraries(hermit_port_forwarder_tests PRIVATE wsm-appman)
target_compile_definitions(hermit_port_forwarder_tests PRIVATE HERMIT_FAKE_SSH=L"$<TARGET_FILE:hermit_fake_ssh>")
add_dependencies(hermit_port_forwarder_tests hermit_fake_ssh)
add_test(NAME hermit_port_forwarder_tests COMMAND hermit_port_forwarder_tests)
# B-5: manual port rules (HMP lines, checks, the per-QEMU sync, the UDP probe).
add_executable(hermit_port_rules_tests hermit_port_rules_tests.cpp)
target_link_libraries(hermit_port_rules_tests PRIVATE wsm-appman)
add_test(NAME hermit_port_rules_tests COMMAND hermit_port_rules_tests)

add_executable(hermit_guest_setup_tests hermit_guest_setup_tests.cpp)
target_link_libraries(hermit_guest_setup_tests PRIVATE wsm-appman)
target_compile_definitions(hermit_guest_setup_tests PRIVATE HERMIT_FAKE_SSH=L"$<TARGET_FILE:hermit_fake_ssh>"
    HERMIT_AGENT_DIR=L"${PROJECT_SOURCE_DIR}/src/wsm-guest/agent"
    HERMIT_SETUP_TESTS=L"${CMAKE_CURRENT_SOURCE_DIR}/hermit-guest-setup-tests.sh")
if(WSM_TEST_BASH)
    target_compile_definitions(hermit_guest_setup_tests PRIVATE HERMIT_TEST_BASH=L"${WSM_TEST_BASH}")
endif()
add_dependencies(hermit_guest_setup_tests hermit_fake_ssh)
add_test(NAME hermit_guest_setup_tests COMMAND hermit_guest_setup_tests)

if(WSM_TEST_BASH)   # P4 D1
    add_test(NAME hermit_devtools_tests COMMAND "${WSM_TEST_BASH}" "${CMAKE_CURRENT_SOURCE_DIR}/hermit-devtools-tests.sh"
        "${PROJECT_SOURCE_DIR}/src/wsm-guest/agent/hermit-devtools.sh")
endif()

if(WSM_TEST_BASH)   # P4 X1
    add_test(NAME hermit_install_xcode_tests COMMAND "${WSM_TEST_BASH}" "${CMAKE_CURRENT_SOURCE_DIR}/hermit-install-xcode-tests.sh"
        "${PROJECT_SOURCE_DIR}/src/wsm-guest/agent/wsm-install.sh")
    # 0.3.2 security review M-28.1: the root part of the Xcode install
    add_test(NAME hermit_xcode_root_tests COMMAND "${WSM_TEST_BASH}" "${CMAKE_CURRENT_SOURCE_DIR}/hermit-xcode-root-tests.sh"
        "${PROJECT_SOURCE_DIR}/src/wsm-guest/agent/hermit-xcode-root.sh")
endif()

add_executable(hermit_integrate_tests hermit_integrate_tests.cpp)
target_link_libraries(hermit_integrate_tests PRIVATE hermit-cli-lib wsm-appman)
add_test(NAME hermit_integrate_tests COMMAND hermit_integrate_tests)

add_executable(hermit_share_mount_tests hermit_share_mount_tests.cpp)
target_link_libraries(hermit_share_mount_tests PRIVATE wsm-appman)
add_test(NAME hermit_share_mount_tests COMMAND hermit_share_mount_tests)

add_executable(hermit_job_runner_tests hermit_job_runner_tests.cpp)
target_link_libraries(hermit_job_runner_tests PRIVATE wsm-appman)
add_test(NAME hermit_job_runner_tests COMMAND hermit_job_runner_tests)

add_executable(hermit_lifecycle_tests hermit_lifecycle_tests.cpp)
target_link_libraries(hermit_lifecycle_tests PRIVATE wsm-core)
add_test(NAME hermit_lifecycle_tests COMMAND hermit_lifecycle_tests)

add_executable(hermit_webdav_tests hermit_webdav_tests.cpp)
target_link_libraries(hermit_webdav_tests PRIVATE wsm-appman)
add_test(NAME hermit_webdav_tests COMMAND hermit_webdav_tests)

add_executable(hermit_ssh_tests hermit_ssh_tests.cpp)
target_link_libraries(hermit_ssh_tests PRIVATE wsm-appman)
add_test(NAME hermit_ssh_tests COMMAND hermit_ssh_tests)

add_executable(hermit_runtime_sockets_tests hermit_runtime_sockets_tests.cpp)
target_link_libraries(hermit_runtime_sockets_tests PRIVATE wsm-appman)
add_test(NAME hermit_runtime_sockets_tests COMMAND hermit_runtime_sockets_tests)

add_executable(hermit_setup_payload_tests hermit_setup_payload_tests.cpp)
target_link_libraries(hermit_setup_payload_tests PRIVATE wsm-appman)
add_test(NAME hermit_setup_payload_tests COMMAND hermit_setup_payload_tests)

add_executable(hermit_bundle_id_tests hermit_bundle_id_tests.cpp)
target_link_libraries(hermit_bundle_id_tests PRIVATE wsm-appman)
add_test(NAME hermit_bundle_id_tests COMMAND hermit_bundle_id_tests)

add_executable(hermit_clipboard_tests hermit_clipboard_tests.cpp)
target_link_libraries(hermit_clipboard_tests PRIVATE wsm-services)
add_test(NAME hermit_clipboard_tests COMMAND hermit_clipboard_tests)

add_executable(hermit_updater_tests hermit_updater_tests.cpp)
target_link_libraries(hermit_updater_tests PRIVATE wsm-appman tweetnacl)
add_test(NAME hermit_updater_tests COMMAND hermit_updater_tests)

add_executable(hermit_app_registry_json_tests hermit_app_registry_json_tests.cpp)
target_link_libraries(hermit_app_registry_json_tests PRIVATE wsm-appman)
add_test(NAME hermit_app_registry_json_tests COMMAND hermit_app_registry_json_tests)

add_executable(hermit_app_quit_tests hermit_app_quit_tests.cpp)
target_link_libraries(hermit_app_quit_tests PRIVATE wsm-appman)
add_test(NAME hermit_app_quit_tests COMMAND hermit_app_quit_tests)

add_executable(hermit_background_work_tests hermit_background_work_tests.cpp)
target_link_libraries(hermit_background_work_tests PRIVATE wsm-appman)
add_test(NAME hermit_background_work_tests COMMAND hermit_background_work_tests)

add_executable(hermit_streamer_stop_tests hermit_streamer_stop_tests.cpp)
target_link_libraries(hermit_streamer_stop_tests PRIVATE wsm-appman)
add_test(NAME hermit_streamer_stop_tests COMMAND hermit_streamer_stop_tests)

# Built with the same manifest as Hermit's programs (UTF-8 code page, long paths).
add_executable(hermit_utf8_paths_tests hermit_utf8_paths_tests.cpp "${PROJECT_SOURCE_DIR}/src/wsm-runtime/hermit.manifest")
target_link_libraries(hermit_utf8_paths_tests PRIVATE wsm-core)
add_test(NAME hermit_utf8_paths_tests COMMAND hermit_utf8_paths_tests)

add_executable(hermit_log_rotation_tests hermit_log_rotation_tests.cpp)
target_link_libraries(hermit_log_rotation_tests PRIVATE wsm-appman)
add_test(NAME hermit_log_rotation_tests COMMAND hermit_log_rotation_tests)

add_executable(hermit_vm_paths_tests hermit_vm_paths_tests.cpp)
target_link_libraries(hermit_vm_paths_tests PRIVATE wsm-appman)
add_test(NAME hermit_vm_paths_tests COMMAND hermit_vm_paths_tests)

add_executable(hermit_vm_toml_tests hermit_vm_toml_tests.cpp)
target_link_libraries(hermit_vm_toml_tests PRIVATE wsm-appman)
target_compile_definitions(hermit_vm_toml_tests PRIVATE HERMIT_VM_TOML_FIXTURE="${CMAKE_CURRENT_SOURCE_DIR}/fixtures/vm.toml")
add_test(NAME hermit_vm_toml_tests COMMAND hermit_vm_toml_tests)

add_executable(hermit_reims_args_tests hermit_reims_args_tests.cpp)
target_link_libraries(hermit_reims_args_tests PRIVATE wsm-appman)
add_test(NAME hermit_reims_args_tests COMMAND hermit_reims_args_tests)

add_executable(hermit_macos_profile_tests hermit_macos_profile_tests.cpp)
target_link_libraries(hermit_macos_profile_tests PRIVATE wsm-appman)
add_test(NAME hermit_macos_profile_tests COMMAND hermit_macos_profile_tests)

# P3 R1: parse ack and retype, stall watchdog, scaled waits, the VM disk's size for the disk pick.
add_executable(hermit_recovery_robust_tests hermit_recovery_robust_tests.cpp)
target_link_libraries(hermit_recovery_robust_tests PRIVATE wsm-appman)
target_compile_definitions(hermit_recovery_robust_tests PRIVATE WSM_TEST_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fixtures/setup_assistant")
add_test(NAME hermit_recovery_robust_tests COMMAND hermit_recovery_robust_tests)

# P3 R3 (TD-52): GPU list, refusal check, fallback to the next GPU.
add_executable(hermit_gpu_choice_tests hermit_gpu_choice_tests.cpp)
target_link_libraries(hermit_gpu_choice_tests PRIVATE wsm-appman)
target_compile_definitions(hermit_gpu_choice_tests PRIVATE WSM_TEST_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
add_test(NAME hermit_gpu_choice_tests COMMAND hermit_gpu_choice_tests)

# P6 N1, N3 (TD-26): wheel notches and virtual key codes.
add_executable(hermit_input_map_tests hermit_input_map_tests.cpp)
target_link_libraries(hermit_input_map_tests PRIVATE wsm-appman)
target_compile_definitions(hermit_input_map_tests PRIVATE WSM_SOURCE_DIR="${PROJECT_SOURCE_DIR}")   # L-18/L-19 source check
add_test(NAME hermit_input_map_tests COMMAND hermit_input_map_tests)
# KB-1 captureSystemKeys: the hook's pure decision logic (no hook is installed).
add_executable(hermit_system_keys_tests hermit_system_keys_tests.cpp)
target_link_libraries(hermit_system_keys_tests PRIVATE wsm-compositor)
add_test(NAME hermit_system_keys_tests COMMAND hermit_system_keys_tests)
# H11-2: USB passthrough filter and the re-enumeration-safe usb-host filter.
add_executable(hermit_usb_filter_tests hermit_usb_filter_tests.cpp)
target_link_libraries(hermit_usb_filter_tests PRIVATE wsm-appman)
add_test(NAME hermit_usb_filter_tests COMMAND hermit_usb_filter_tests)

add_executable(hermit_instance_archive_tests hermit_instance_archive_tests.cpp)
target_link_libraries(hermit_instance_archive_tests PRIVATE wsm-appman)
add_test(NAME hermit_instance_archive_tests COMMAND hermit_instance_archive_tests)

# Manager JS logic (P6), plain node scripts on a small fake DOM (tests/js/fake_dom.js); no npm.
# Dynamic resources M1-M3: storage move (copy, verify, switch, resume, cleanup).
add_executable(hermit_storage_move_tests hermit_storage_move_tests.cpp)
target_link_libraries(hermit_storage_move_tests PRIVATE wsm-appman)
add_test(NAME hermit_storage_move_tests COMMAND hermit_storage_move_tests)
# T2 harness on real drives (L-321); built, never run by CTest.
add_executable(storage_move_t2 t2/storage_move_t2.cpp)
target_link_libraries(storage_move_t2 PRIVATE wsm-appman)

# Dynamic resources D1, D2, R1: disk grow, the guest grow step, memory and CPU with restart.
add_executable(fake_qemu_img fake_qemu_img.cpp)
add_executable(hermit_resource_change_tests hermit_resource_change_tests.cpp)
target_link_libraries(hermit_resource_change_tests PRIVATE wsm-appman)
add_dependencies(hermit_resource_change_tests fake_qemu_img fake_reims_ctl)
add_test(NAME hermit_resource_change_tests COMMAND hermit_resource_change_tests $<TARGET_FILE:fake_qemu_img> $<TARGET_FILE:fake_reims_ctl>)

find_program(WSM_TEST_NODE NAMES node)
if(WSM_TEST_NODE)
    add_test(NAME hermit_manager_setup_js_tests COMMAND "${WSM_TEST_NODE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/js/setup_install_test.js" "${PROJECT_SOURCE_DIR}/src/wsm-manager/setup.js")
    add_test(NAME hermit_manager_quit_js_tests COMMAND "${WSM_TEST_NODE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/js/quit_notice_test.js" "${PROJECT_SOURCE_DIR}/src/wsm-manager/app.js")
    add_test(NAME hermit_manager_settings_js_tests COMMAND "${WSM_TEST_NODE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/js/settings_test.js" "${PROJECT_SOURCE_DIR}/src/wsm-manager/app.js")
    add_test(NAME hermit_manager_setup_access_js_tests COMMAND "${WSM_TEST_NODE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/js/setup_access_test.js" "${PROJECT_SOURCE_DIR}/src/wsm-manager/setup.js")
    add_test(NAME hermit_manager_setup_xcode_js_tests COMMAND "${WSM_TEST_NODE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/js/setup_xcode_test.js" "${PROJECT_SOURCE_DIR}/src/wsm-manager/setup.js")
    # UI settings redesign (UI-3 to UI-6, UI-9); instances: P6 U2; settings_keyboard: KB-2
    foreach(_ui IN ITEMS settings_nav settings_sync settings_pages settings_keyboard instances)
        add_test(NAME hermit_manager_${_ui}_js_tests COMMAND "${WSM_TEST_NODE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/js/${_ui}_test.js" "${PROJECT_SOURCE_DIR}/src/wsm-manager/app.js")
    endforeach()
    add_test(NAME hermit_manager_contrast_js_tests COMMAND "${WSM_TEST_NODE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/js/contrast_test.js" "${PROJECT_SOURCE_DIR}/src/wsm-manager/styles.css")
    # A2-6: keyboard order, accessible names and roles, focus ring, Orchard leftovers (both styles)
    add_test(NAME hermit_manager_a11y_js_tests COMMAND "${WSM_TEST_NODE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/js/a11y_test.js" "${PROJECT_SOURCE_DIR}/src/wsm-manager/styles.css")
    add_test(NAME hermit_manager_library_menu_js_tests COMMAND "${WSM_TEST_NODE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/js/library_menu_test.js" "${PROJECT_SOURCE_DIR}/src/wsm-manager/app.js")
else()
    message(STATUS "node not found: the Manager JS tests are not registered")
endif()

# P5 H1: hermit-bench's pure parts.
add_executable(hermit_bench_tests hermit_bench_tests.cpp)
target_include_directories(hermit_bench_tests PRIVATE "${PROJECT_SOURCE_DIR}/src/hermit-bench/include")
target_link_libraries(hermit_bench_tests PRIVATE nlohmann_json)
add_test(NAME hermit_bench_tests COMMAND hermit_bench_tests)

add_executable(hermit_sleep_ledger_tests hermit_sleep_ledger_tests.cpp)
target_include_directories(hermit_sleep_ledger_tests PRIVATE "${PROJECT_SOURCE_DIR}/src/wsm-runtime/include")
add_test(NAME hermit_sleep_ledger_tests COMMAND hermit_sleep_ledger_tests)

add_executable(hermit_stream_dirty_tests hermit_stream_dirty_tests.cpp)   # P5 W3, W4, F2, D2
target_link_libraries(hermit_stream_dirty_tests PRIVATE wsm-appman)   # D2: kWindowScript
add_test(NAME hermit_stream_dirty_tests COMMAND hermit_stream_dirty_tests)

add_executable(hermit_guest_clock_tests hermit_guest_clock_tests.cpp)
target_include_directories(hermit_guest_clock_tests PRIVATE "${PROJECT_SOURCE_DIR}/src/wsm-runtime/include")
add_test(NAME hermit_guest_clock_tests COMMAND hermit_guest_clock_tests)

# 0.3.2 (security review L-4.1/L-9.1): Hermit's privileged login and the macOS user's sudo.
add_executable(hermit_guest_privileged_tests hermit_guest_privileged_tests.cpp)
target_link_libraries(hermit_guest_privileged_tests PRIVATE wsm-appman)
add_test(NAME hermit_guest_privileged_tests COMMAND hermit_guest_privileged_tests)
if(WSM_TEST_BASH)
    add_test(NAME hermit_privileged_script_tests COMMAND "${WSM_TEST_BASH}" "${CMAKE_CURRENT_SOURCE_DIR}/hermit-privileged-tests.sh"
        "${PROJECT_SOURCE_DIR}/src/wsm-guest/agent/hermit-privileged.sh")
endif()

add_executable(hermit_instance_snapshot_tests hermit_instance_snapshot_tests.cpp)   # P4 V1
target_link_libraries(hermit_instance_snapshot_tests PRIVATE wsm-appman)
target_compile_definitions(hermit_instance_snapshot_tests PRIVATE HERMIT_SNAPSHOT_FIXTURE="${CMAKE_CURRENT_SOURCE_DIR}/fixtures/qemu-img-snapshot-l.txt")
add_test(NAME hermit_instance_snapshot_tests COMMAND hermit_instance_snapshot_tests)

add_executable(hermit_keychain_tests hermit_keychain_tests.cpp)   # P4 K1
target_link_libraries(hermit_keychain_tests PRIVATE wsm-appman)
target_compile_definitions(hermit_keychain_tests PRIVATE HERMIT_FAKE_SSH=L"$<TARGET_FILE:hermit_fake_ssh>"
    HERMIT_KEYCHAIN_SCRIPT=L"${PROJECT_SOURCE_DIR}/src/wsm-guest/agent/hermit-keychain.sh"
    HERMIT_KEYCHAIN_TESTS=L"${CMAKE_CURRENT_SOURCE_DIR}/hermit-keychain-tests.sh")
if(WSM_TEST_BASH)
    target_compile_definitions(hermit_keychain_tests PRIVATE HERMIT_TEST_BASH=L"${WSM_TEST_BASH}")
endif()
add_dependencies(hermit_keychain_tests hermit_fake_ssh)
add_test(NAME hermit_keychain_tests COMMAND hermit_keychain_tests)

add_executable(hermit_git_credential_tests hermit_git_credential_tests.cpp)   # P4 E3
target_link_libraries(hermit_git_credential_tests PRIVATE wsm-appman)
add_test(NAME hermit_git_credential_tests COMMAND hermit_git_credential_tests "${WSM_TEST_BASH}")

# P6 G1 (TD-23): title-bar buttons, caption and background fill on light and dark frames.
add_executable(hermit_window_pixels_tests hermit_window_pixels_tests.cpp)
target_include_directories(hermit_window_pixels_tests PRIVATE "${PROJECT_SOURCE_DIR}/src/wsm-runtime/include")
target_compile_definitions(hermit_window_pixels_tests PRIVATE WSM_TEST_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fixtures/window_pixels")
add_test(NAME hermit_window_pixels_tests COMMAND hermit_window_pixels_tests)

# CI runs every hermit_* test by regex, so a test file that is not registered would be skipped
# without a failure. Every tests/hermit_<name>_tests.cpp must be a registered test (L-101).
file(GLOB _hermit_test_sources RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/hermit_*_tests.cpp")
foreach(_source IN LISTS _hermit_test_sources)
    string(REGEX REPLACE "\.cpp$" "" _test "${_source}")
    if(NOT TEST ${_test})
        message(FATAL_ERROR "tests/${_source} has no registered test named ${_test}")
    endif()
endforeach()
