# Install layout and bundled resources.
#
# Included from the top-level CMakeLists after production targets are defined.

set_target_properties(nex PROPERTIES BUILD_RPATH "${LLVM_LIBRARY_DIRS};${NEX_Z3_LIBRARY_DIR}" INSTALL_RPATH "${LLVM_LIBRARY_DIRS};${NEX_Z3_LIBRARY_DIR}")
install(TARGETS nex RUNTIME DESTINATION bin)
install(DIRECTORY docs llm runtime examples lib web debug mobile DESTINATION share/nex
  PATTERN node_modules EXCLUDE PATTERN test-results EXCLUDE PATTERN playwright-report EXCLUDE
  PATTERN .DS_Store EXCLUDE
  PATTERN .nex EXCLUDE PATTERN generated EXCLUDE PATTERN __pycache__ EXCLUDE
  PATTERN workboard/var EXCLUDE
  PATTERN .build EXCLUDE PATTERN windows-tic-tac-toe/dist EXCLUDE
  PATTERN windows-tic-tac-toe/src/gui.nex EXCLUDE
  PATTERN tic-tac-toe/dist EXCLUDE PATTERN tic-tac-toe/src/gui.nex EXCLUDE)
install(FILES AGENTS.md README.md README.ru.md LICENSE llms.txt STATUS.md PLAN.md THIRD_PARTY.md DESTINATION share/nex)
install(FILES tests/sqlite_fixture.py tests/host_fixture.py tests/host_test.h tests/ffi_marker.h DESTINATION share/nex/tests)
install(FILES tests/fixtures/pg-pair.nex DESTINATION share/nex/tests/fixtures)
install(FILES tests/fixtures/java-int32/Oracle.java tests/fixtures/java-int32/oracle.json DESTINATION share/nex/tests/fixtures/java-int32)
install(FILES tests/fixtures/java-long/Oracle.java tests/fixtures/java-long/oracle.json DESTINATION share/nex/tests/fixtures/java-long)
install(FILES tests/java_long.py tests/java_long_cases.py tests/support.py tests/standard_library.py
  tests/stdlib_csv_streams.py tests/stdlib_everyday.py tests/stdlib_application.py tests/process_streaming.py
  tests/postgres_notify.py tests/postgres_service.py tests/extended_http.py tests/task_fs_api.py tests/http_binary_service.py tests/websocket_push.py tests/http_operations.py tests/json_format.py
  tests/model_tools.py tests/sdk23.py tests/sdk27.py tests/sdk29.py tests/sdk29_keycloak.mjs tests/sdk29_oidc.mjs tests/mobile_projects.py tests/url_policy.mjs tests/video_batches.py tests/video_colors.cpp tests/native_tensor.py tests/nexdoc.py tests/api_find.py tests/native_packages.py tests/registry_search.py DESTINATION share/nex/tests)
install(FILES tests/ieee_numeric.cpp tests/ieee_numeric.py tests/ieee_numeric_cases.py
  tests/ieee_numeric_build.py tests/numeric_release.py DESTINATION share/nex/tests)
install(DIRECTORY tests/fixtures/java-ieee DESTINATION share/nex/tests/fixtures PATTERN __pycache__ EXCLUDE)
install(FILES tests/cells.cpp tests/managed_cell_resources.cpp tests/managed_references.cpp DESTINATION share/nex/tests)
install(FILES tests/owner_task_runtime.cpp tests/native_reference_tasks.py tests/native_reference_tasks_emit.cpp DESTINATION share/nex/tests)
install(FILES tests/typescript_reference_tasks.py tests/typescript_reference_tasks_emit.cpp DESTINATION share/nex/tests)
install(FILES tests/value_owner.cpp tests/value_owner_module.cpp tests/value_retirement.cpp tests/value_retirement.py DESTINATION share/nex/tests)
install(FILES tests/managed_reference_native.cpp tests/managed_reference_native.py DESTINATION share/nex/tests)
install(FILES tests/managed_reference_requests.cpp tests/managed_reference_request_host.h DESTINATION share/nex/tests)
install(FILES tests/managed_reference_resources.cpp tests/managed_reference_resource_host.h
  tests/managed_reference_resources.py tests/managed_reference_resource_cases.py
  tests/source_exception_host.py tests/host_file_observers.h DESTINATION share/nex/tests)
install(FILES tests/managed_heap_trace.cpp tests/managed_heap_typescript.py tests/managed_heap_driver.ts DESTINATION share/nex/tests)
install(FILES tests/managed_reference_typescript.cpp tests/managed_reference_typescript.py tests/managed_reference_cases.py tests/managed_reference_value_entries.py DESTINATION share/nex/tests)
install(FILES tests/managed_reference_modules.cpp tests/managed_reference_module_cases.py DESTINATION share/nex/tests)
install(FILES tests/references030.cpp tests/references030.py DESTINATION share/nex/tests)
install(FILES tests/references030_cli.py DESTINATION share/nex/tests)
install(DIRECTORY tests/fixtures/language-030-migration DESTINATION share/nex/tests/fixtures)
install(FILES tests/reference_tasks.cpp tests/reference_tasks_boundaries.py tests/host_file_observers.h DESTINATION share/nex/tests)
install(FILES tests/reference_tasks_cli.py DESTINATION share/nex/tests)
install(FILES tests/reference_task_providers.py DESTINATION share/nex/tests)
install(FILES tests/native_task_sessions.py tests/native_task_session.cpp tests/native_task_session_images.cpp
  tests/host_test.h DESTINATION share/nex/tests)
install(FILES tests/persistent_ui.py tests/persistent_ui_cases.mjs DESTINATION share/nex/tests)
install(FILES tests/workboard_application.py tests/workboard_controller.mjs tests/sdk_workboard.py DESTINATION share/nex/tests)
install(FILES tests/insertion_ordered_map.py DESTINATION share/nex/tests)
install(FILES tools/agreement.py DESTINATION share/nex/tools)
install(DIRECTORY tests/agreement DESTINATION share/nex/tests)
install(FILES tests/hash_containers.py tests/hash_containers_cases.py DESTINATION share/nex/tests)
install(FILES tests/sequence_containers.py tests/sequence_containers_cases.py DESTINATION share/nex/tests)
install(FILES tests/reference_library.py tests/reference_library_host.cpp DESTINATION share/nex/tests)
install(FILES tests/reference_http.py DESTINATION share/nex/tests)
install(DIRECTORY tests/fixtures/reference-http DESTINATION share/nex/tests/fixtures)
install(FILES tests/fixtures/managed-references/library.nex DESTINATION share/nex/tests/fixtures/managed-references)
install(FILES tests/fixtures/managed-references/public-baseline.json tests/fixtures/managed-references/value-exports.nex DESTINATION share/nex/tests/fixtures/managed-references)
install(DIRECTORY tools/optional_packages DESTINATION share/nex/tools
  PATTERN __pycache__ EXCLUDE PATTERN "*.pyc" EXCLUDE)
install(DIRECTORY tools/linux DESTINATION share/nex/tools PATTERN __pycache__ EXCLUDE)
install(DIRECTORY tools/accelerators DESTINATION share/nex/tools PATTERN __pycache__ EXCLUDE)
install(DIRECTORY tools/tcp_provider DESTINATION share/nex/tools PATTERN __pycache__ EXCLUDE)
install(DIRECTORY tools/dns_provider DESTINATION share/nex/tools PATTERN __pycache__ EXCLUDE)
install(DIRECTORY tools/http_provider DESTINATION share/nex/tools PATTERN __pycache__ EXCLUDE)
install(DIRECTORY tools/http_stream_provider DESTINATION share/nex/tools PATTERN __pycache__ EXCLUDE)
install(DIRECTORY tools/process_provider DESTINATION share/nex/tools PATTERN __pycache__ EXCLUDE)
install(DIRECTORY tools/jetstream_provider DESTINATION share/nex/tools PATTERN __pycache__ EXCLUDE)
install(DIRECTORY tools/linux_devices DESTINATION share/nex/tools PATTERN __pycache__ EXCLUDE)
install(DIRECTORY tools/macos DESTINATION share/nex/tools PATTERN __pycache__ EXCLUDE)
install(FILES tools/sdk_memcheck.py tools/sdk_acceptance.py tools/sdk_host.py tools/sdk_stdlib.py tools/sdk_references.py tools/sdk_workboard.py tools/sdk_source_contracts.py tools/sdk_typed_source.py tools/sdk_task_limits.py tools/sdk_source_exceptions.py tools/sdk_source_handlers.py tools/server_workload.py tools/provider_sdk.py DESTINATION share/nex/tools)
install(FILES tools/compiler_cohort.py DESTINATION share/nex/tools)
install(FILES tools/nex_rename.py DESTINATION share/nex/tools)
install(DIRECTORY plugins/nex DESTINATION share/nex/plugins COMPONENT AgentTools
  PATTERN __pycache__ EXCLUDE)
install(FILES .agents/plugins/marketplace.json
  DESTINATION share/nex/.agents/plugins COMPONENT AgentTools)
install(FILES .claude-plugin/marketplace.json
  DESTINATION share/nex/.claude-plugin COMPONENT AgentTools)
install(DIRECTORY tools/ui29 DESTINATION share/nex/tools PATTERN .nex EXCLUDE PATTERN node_modules EXCLUDE PATTERN __pycache__ EXCLUDE)
install(FILES tools/nex_memcheck.py tools/nex_device_memory.py tools/nex_sample.py tools/nex_dep.py tools/nex_bindgen.py tools/nex_link.py tools/nex_openapi.py
  tools/build_native_packages.py tools/nex_registry.py tools/nex_incident.py tools/nex_find.py tools/nex_model.py DESTINATION share/nex/tools)
install(DIRECTORY registry DESTINATION share/nex FILES_MATCHING PATTERN "*.json")
install(DIRECTORY packages DESTINATION share/nex FILES_MATCHING
  PATTERN "nex-package.json" PATTERN "*.nex" PATTERN ".nex" EXCLUDE)
install(FILES tools/ctest_report.py DESTINATION share/nex/tools)
install(DIRECTORY tools/llm/ DESTINATION share/nex/tools/llm PATTERN __pycache__ EXCLUDE)
install(FILES tests/task_http_server.py tests/http_file_transfers.py tests/http_realtime.py
  tests/http_file_browser.cjs tests/http_realtime_browser.cjs DESTINATION share/nex/tests)
install(DIRECTORY tools/tensor DESTINATION share/nex/tools PATTERN __pycache__ EXCLUDE)
install(DIRECTORY experiments/models/ DESTINATION share/nex/tools/models
  PATTERN __pycache__ EXCLUDE)
install(DIRECTORY experiments/owned-opencl/ DESTINATION share/nex/tools/owned-opencl
  PATTERN __pycache__ EXCLUDE)
install(DIRECTORY experiments/owned-metal/ DESTINATION share/nex/tools/owned-metal
  PATTERN __pycache__ EXCLUDE)
install(DIRECTORY experiments/owned-metal-matmul/ DESTINATION share/nex/tools/owned-metal-matmul
  PATTERN __pycache__ EXCLUDE)
install(DIRECTORY experiments/owned-metal-codegen/ DESTINATION share/nex/tools/owned-metal-codegen
  PATTERN __pycache__ EXCLUDE)
install(DIRECTORY experiments/owned-cuda-codegen/ DESTINATION share/nex/tools/owned-cuda-codegen
  PATTERN __pycache__ EXCLUDE)
install(DIRECTORY experiments/metal/ DESTINATION share/nex/tools/metal
  PATTERN __pycache__ EXCLUDE)
install(DIRECTORY experiments/owned-cuda/ DESTINATION share/nex/tools/owned-cuda
  PATTERN __pycache__ EXCLUDE)
install(DIRECTORY experiments/cix-p1/include/ DESTINATION share/nex/tools/owned-opencl/include)
install(FILES tools/sdk_task_file_migration.py DESTINATION share/nex/tools)
install(FILES tools/sdk_source_resources.py DESTINATION share/nex/tools)
install(FILES tests/resource_dependency_source.py tests/source_resource_cli.py tests/dependent_resource_module.c tests/legacy_resource_prefix_module.c tests/legacy_parent_prefix_module.c DESTINATION share/nex/tests)
install(FILES tests/fixtures/ffi-resource-prefix-0.130/nex_ffi.h tests/fixtures/ffi-resource-prefix-0.130/README.md DESTINATION share/nex/tests/fixtures/ffi-resource-prefix-0.130)
install(FILES tests/fixtures/ffi-parent-prefix-0.163/nex_ffi.h tests/fixtures/ffi-parent-prefix-0.163/README.md DESTINATION share/nex/tests/fixtures/ffi-parent-prefix-0.163)
install(FILES tools/sdk_resource_executor.py DESTINATION share/nex/tools)
install(FILES tools/sdk_resource_regions.py DESTINATION share/nex/tools)
install(FILES tools/sdk_request_resources.py DESTINATION share/nex/tools)
install(FILES tests/request_resource_regions.cpp DESTINATION share/nex/tools RENAME request_resource_regions_acceptance.cpp)
install(FILES tests/native_request_resources.cpp DESTINATION share/nex/tools RENAME native_request_resources_acceptance.cpp)
install(FILES tests/resource_regions.cpp DESTINATION share/nex/tools RENAME resource_regions_acceptance.cpp)
install(FILES tools/sdk_task_value_retirement.py DESTINATION share/nex/tools)
install(FILES tests/task_value_retirement.cpp DESTINATION share/nex/tools RENAME task_value_retirement_acceptance.cpp)
install(FILES tests/resource_executor.cpp DESTINATION share/nex/tools RENAME resource_executor_acceptance.cpp)
install(FILES tests/resource_executor_module.cpp DESTINATION share/nex/tools)
install(FILES tests/source_resource_debug.py DESTINATION share/nex/tools RENAME resource_debug_acceptance.py)
file(GLOB NEX_RESOURCE_MIGRATION_FIXTURES CONFIGURE_DEPENDS
  "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/language-0.20-sdk122-resource-*.json"
  "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/language-0.20-sdk122-resource-*.sql")
install(FILES ${NEX_RESOURCE_MIGRATION_FIXTURES} DESTINATION share/nex/examples/resource-migration)
file(GLOB NEX_TASK_FOREIGN_MIGRATION_FIXTURES CONFIGURE_DEPENDS
  "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/language-0.21-sdk128-task-foreign-*.json"
  "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/language-0.21-sdk128-task-foreign-*.sql")
install(FILES ${NEX_TASK_FOREIGN_MIGRATION_FIXTURES} DESTINATION share/nex/examples/task-foreign-migration)
install(FILES experiments/quality/scale_100x100.py
  experiments/quality/acceptance_support.py experiments/quality/server_web_edit.py
  experiments/quality/server_web_edit.spec.mjs experiments/quality/type_edit_workflow.py
  experiments/quality/task_cleanup_workflow.py experiments/quality/repair_workflow.py
  experiments/quality/quality_dap.py experiments/quality/run_acceptance.py DESTINATION share/nex/tools)
install(FILES tests/task_provider_debug_lifetime.py DESTINATION share/nex/tools RENAME quality_task_fence.py)
install(FILES tests/task_provider_debug_lifetime.cpp DESTINATION share/nex/tools RENAME quality_task_fence.cpp)
install(FILES experiments/quality/llm_cost.py DESTINATION share/nex/tools)
install(FILES experiments/quality/llm_cost.py DESTINATION share/nex/experiments/quality)
install(DIRECTORY experiments/quality/codex-native-packages DESTINATION share/nex/experiments/quality
  FILES_MATCHING PATTERN "README.md" PATTERN "comparison.json" PATTERN "pilot.json"
  PATTERN "run.py" PATTERN "*.nex" PATTERN __pycache__ EXCLUDE)
install(DIRECTORY experiments/quality/llm-campaign-v1 DESTINATION share/nex/experiments/quality PATTERN __pycache__ EXCLUDE)
install(DIRECTORY experiments/quality/llm-campaign-v2 DESTINATION share/nex/experiments/quality PATTERN __pycache__ EXCLUDE)
install(DIRECTORY experiments/quality/llm-campaign-v3 DESTINATION share/nex/experiments/quality PATTERN __pycache__ EXCLUDE)
install(DIRECTORY experiments/quality/llm-campaign-v4 DESTINATION share/nex/experiments/quality PATTERN __pycache__ EXCLUDE)
install(FILES tools/windows/job_observer.py DESTINATION share/nex/tools/windows)
install(FILES experiments/quality/README.md experiments/quality/llm_cost.md
  DESTINATION share/nex/experiments/quality COMPONENT Documentation)
install(FILES tests/fixtures/language-0.19-sdk115-history.json tests/fixtures/language-0.19-sdk115-history.sql tests/fixtures/language-0.19-sdk115-tasks.json tests/fixtures/language-0.19-sdk115-tasks.sql tests/fixtures/language-0.19-sdk115-fs-helper.json tests/fixtures/language-0.19-sdk115-fs-helper.sql DESTINATION share/nex/examples/task-migration)
install(FILES tools/mobile_project.py tools/mobile_devices.py tools/mobile_android.py tools/mobile_harmony.py DESTINATION share/nex/tools)
install(FILES tools/core_capsule.py DESTINATION share/nex/tools)
install(FILES tools/sdk_bundle.py tools/windows_pe.py tools/windows_files.py DESTINATION share/nex/tools)
install(FILES tools/sdk_archive.py DESTINATION share/nex/tools)
install(FILES tools/sdk_compatibility.py tools/sdk_compat_cli.py tools/sdk_compat_stdlib.py tools/sdk_compat_project.py
  tools/sdk_compat_examples.py tools/sdk_compat_snapshot.py DESTINATION share/nex/tools)
install(FILES tools/app_bundle.py DESTINATION share/nex/tools)
install(FILES tools/foreign_bundle.py DESTINATION share/nex/tools)
install(FILES tools/application_acceptance.py DESTINATION share/nex/tools)
install(DIRECTORY editor DESTINATION share/nex
  PATTERN node_modules EXCLUDE PATTERN "*.vsix" EXCLUDE
  PATTERN .DS_Store EXCLUDE PATTERN __pycache__ EXCLUDE PATTERN "*.pyc" EXCLUDE)

install(FILES tests/typed_task_protocol.py DESTINATION share/nex/tests)

install(FILES tools/bench_sdk27.py tools/bench_cuda_numeric.py tools/bench_native_numeric.py tools/bench_sdk_storage.py tools/bench_fixed_cpp.py tools/bench_mixed_cpp.py tools/bench_sdk_avx2.py DESTINATION share/nex/tools)
install(FILES tools/memcheck_cix.cpp tools/memcheck_rknn.cpp DESTINATION share/nex/tools)
install(FILES experiments/cix-p1/model.json DESTINATION share/nex/experiments/cix-p1)
install(FILES experiments/cix-p1/include/onnxruntime_c_api.h
  experiments/cix-p1/include/zhouyi_provider_factory.h experiments/cix-p1/include/ONNX-LICENSE
  DESTINATION share/nex/experiments/cix-p1/include)
