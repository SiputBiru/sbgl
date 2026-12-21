# Internal tests for math and memory management.
# These tests are self-contained and do not require the full engine graphics stack.

include(CTest)

macro(add_internal_test name src)
    add_executable(${name} ${src})
    if(UNIX AND NOT APPLE)
        target_link_libraries(${name} PRIVATE m)
    endif()
    target_include_directories(${name} PRIVATE 
        ${CMAKE_SOURCE_DIR}/include 
        ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_SOURCE_DIR}/src/core
        ${CMAKE_SOURCE_DIR}/src/voxel
    )
    add_test(NAME ${name} COMMAND ${name})
endmacro()

macro(add_engine_test name src)
    if(SBGL_BUILD_STANDALONE)
        # In CMake < 3.18, the GENERATED property is directory-scoped.
        # must mark the Wayland protocol file as generated in this directory too.
        if(SBGL_USE_WAYLAND AND NOT WIN32 AND NOT APPLE)
            set_source_files_properties("${PROJECT_BINARY_DIR}/xdg-shell-protocol.c" PROPERTIES GENERATED TRUE)
            set_source_files_properties("${PROJECT_BINARY_DIR}/pointer-constraints-unstable-v1-protocol.c" PROPERTIES GENERATED TRUE)
            set_source_files_properties("${PROJECT_BINARY_DIR}/relative-pointer-unstable-v1-protocol.c" PROPERTIES GENERATED TRUE)
        endif()

        add_executable(${name} ${src} ${SBGL_SOURCES})
        
        add_dependencies(${name} example_shaders)

        # Ensure Wayland protocols are generated before compilation if needed
        if(SBGL_USE_WAYLAND AND NOT WIN32 AND NOT APPLE)
            add_dependencies(${name} wayland_protocols)
        endif()
        
        target_compile_definitions(${name} PRIVATE ${SBGL_PLATFORM_DEFINITIONS})
        
        target_include_directories(${name} PRIVATE 
            ${CMAKE_SOURCE_DIR}/include 
            ${CMAKE_SOURCE_DIR}/src
            ${CMAKE_SOURCE_DIR}/src/core
            ${CMAKE_SOURCE_DIR}/src/voxel
            ${PROJECT_BINARY_DIR}
            ${PROJECT_BINARY_DIR}/example_shaders/shaders
        )
        target_link_libraries(${name} PRIVATE ${PLATFORM_LIBS} m volk)
    else()
        add_executable(${name} ${src})
        add_dependencies(${name} example_shaders)
        target_include_directories(${name} PRIVATE 
            ${CMAKE_SOURCE_DIR}/include 
            ${CMAKE_SOURCE_DIR}/src
            ${CMAKE_SOURCE_DIR}/src/core
            ${CMAKE_SOURCE_DIR}/src/voxel
            ${PROJECT_BINARY_DIR}
            ${PROJECT_BINARY_DIR}/example_shaders/shaders
        )
        target_link_libraries(${name} PRIVATE sbgl m)
    endif()
endmacro()

add_internal_test(math_test math_test.c)
add_internal_test(arena_test arena_test.c)
add_internal_test(core_flags_test core_flags_test.c)
add_internal_test(checkerboard_logic_test checkerboard_logic_test.c)
add_internal_test(voxel_bitmask_test voxel_bitmask_test.c)
add_internal_test(input_test input_test.c)
add_internal_test(gpu_memory_test gpu_memory_test.c)
target_sources(gpu_memory_test PRIVATE "${CMAKE_SOURCE_DIR}/src/core/sbgl_log.c")
target_compile_definitions(gpu_memory_test PRIVATE ${SBGL_PLATFORM_DEFINITIONS})
target_link_libraries(gpu_memory_test PRIVATE volk)
add_internal_test(voxel_benchmark_test voxel_benchmark_test.c)
target_sources(voxel_benchmark_test PRIVATE "${CMAKE_SOURCE_DIR}/examples/voxels/voxel_benchmark.c")
target_include_directories(voxel_benchmark_test PRIVATE "${CMAKE_SOURCE_DIR}/examples/voxels")

add_engine_test(voxel_pool_test voxel_pool_test.c)
add_test(NAME voxel_pool_test COMMAND voxel_pool_test)

# Engine tests (require core modules)
add_engine_test(batcher_test batcher_test.c)
add_test(NAME batcher_test COMMAND batcher_test)

add_engine_test(packet_packing_test packet_packing_test.c)
add_test(NAME packet_packing_test COMMAND packet_packing_test)

add_engine_test(sort_test sort_test.c)
add_test(NAME sort_test COMMAND sort_test)

add_engine_test(heightmap_test heightmap_test.c)
add_test(NAME heightmap_test COMMAND heightmap_test)

add_engine_test(voxel_logic_test voxel_logic_test.c)
add_test(NAME voxel_logic_test COMMAND voxel_logic_test)

set_tests_properties(
  math_test arena_test checkerboard_logic_test voxel_bitmask_test input_test
  gpu_memory_test voxel_pool_test batcher_test packet_packing_test sort_test
  heightmap_test voxel_logic_test voxel_benchmark_test
  PROPERTIES LABELS cpu
)
set_tests_properties(core_flags_test PROPERTIES LABELS mocked-core)

add_engine_test(compute_test compute_test.c)
add_test(NAME compute_test COMMAND compute_test)

add_engine_test(voxel_compute_test voxel_compute_test.c)
add_test(NAME voxel_compute_test COMMAND voxel_compute_test)

add_engine_test(voxel_generation_band_test voxel_generation_band_test.c)
add_test(NAME voxel_generation_band_test COMMAND voxel_generation_band_test)
add_engine_test(voxel_deterministic_instances_test voxel_deterministic_instances_test.c)
add_test(NAME voxel_deterministic_instances_test COMMAND voxel_deterministic_instances_test)

add_engine_test(voxel_visibility_test voxel_visibility_test.c)
add_test(NAME voxel_visibility_test COMMAND voxel_visibility_test)

add_engine_test(voxel_cached_mesh_test voxel_cached_mesh_test.c)
add_test(NAME voxel_cached_mesh_test COMMAND voxel_cached_mesh_test)

add_engine_test(voxel_profile_test voxel_profile_test.c)
add_test(NAME voxel_profile_test COMMAND voxel_profile_test)

set_tests_properties(compute_test voxel_compute_test voxel_generation_band_test voxel_deterministic_instances_test
    voxel_visibility_test voxel_profile_test voxel_cached_mesh_test
    PROPERTIES LABELS "gui;gpu" TIMEOUT 60 RUN_SERIAL TRUE
               FAIL_REGULAR_EXPRESSION "Validation Error")
if(APPLE)
    set_property(TEST compute_test voxel_compute_test voxel_generation_band_test voxel_deterministic_instances_test
        voxel_visibility_test voxel_profile_test voxel_cached_mesh_test
        APPEND PROPERTY ENVIRONMENT "SBGL_COCOA_ACCESSORY=1")
endif()

if(TARGET voxel3D_main)
    add_test(NAME voxel_benchmark_smoke COMMAND voxel3D_main --benchmark
        --warmup 2 --stationary 2 --moving 3 --validation
        --csv "${CMAKE_CURRENT_BINARY_DIR}/voxel-benchmark-smoke.csv")
    add_test(NAME voxel_cached_benchmark_smoke COMMAND voxel3D_main --benchmark
        --scenario reverse --warmup 2 --stationary 2 --moving 18 --validation
        --voxel-meshing cached-columns)
    set_tests_properties(voxel_benchmark_smoke voxel_cached_benchmark_smoke PROPERTIES
        LABELS "gui;gpu" TIMEOUT 120 RUN_SERIAL TRUE
        FAIL_REGULAR_EXPRESSION "Validation Error")
    set_tests_properties(voxel_benchmark_smoke PROPERTIES PASS_REGULAR_EXPRESSION "chunks: generated=84")
    if(APPLE)
        set_property(TEST voxel_benchmark_smoke voxel_cached_benchmark_smoke
            APPEND PROPERTY ENVIRONMENT "SBGL_COCOA_ACCESSORY=1")
    endif()
endif()

if(APPLE AND NOT SBGL_BUILD_STANDALONE)
    add_engine_test(macos_window_smoke macos_window_smoke.c)
    add_engine_test(macos_window_resize_test macos_window_resize_test.m)
    target_link_libraries(macos_window_resize_test PRIVATE ${PLATFORM_LIBS})
    add_engine_test(macos_input_test macos_input_test.m)
    target_link_libraries(macos_input_test PRIVATE ${PLATFORM_LIBS})
    add_engine_test(macos_swapchain_lifecycle_test macos_swapchain_lifecycle_test.m)
    target_link_libraries(macos_swapchain_lifecycle_test PRIVATE ${PLATFORM_LIBS})

    foreach(test_name macos_window_smoke macos_window_resize_test macos_input_test macos_swapchain_lifecycle_test)
        add_test(NAME ${test_name} COMMAND ${test_name})
        set_tests_properties(${test_name} PROPERTIES LABELS "macos;gui" TIMEOUT 60 RUN_SERIAL TRUE)
        set_property(TEST ${test_name} APPEND PROPERTY ENVIRONMENT "SBGL_COCOA_ACCESSORY=1")
    endforeach()
    set_property(TEST macos_window_smoke macos_swapchain_lifecycle_test APPEND PROPERTY LABELS gpu)
    set_tests_properties(macos_window_smoke macos_swapchain_lifecycle_test
        PROPERTIES FAIL_REGULAR_EXPRESSION "Validation Error")
endif()
