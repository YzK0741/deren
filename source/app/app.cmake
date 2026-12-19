# The executable, backend loader, app support and final link.
include_guard(GLOBAL)

# THE APPLICATION (the runtime switch and the S1-S3 gate that used to wrap this are retired: see the
# comment above `deren_engine`).
add_executable(deren source/app/main.cpp)
if(WIN32)
    enable_language(RC)
    target_sources(deren PRIVATE source/app/resources/deren.rc)
    set_source_files_properties(source/app/resources/deren.rc PROPERTIES
        OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/source/app/resources/deren.ico;${CMAKE_CURRENT_SOURCE_DIR}/source/app/resources/deren-splash.bmp")
    target_include_directories(deren PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/source/app/resources")
    target_link_libraries(deren user32 gdi32)
endif()
# Every build links as a Windows GUI-subsystem executable: no console window appears when running.
# On the MSYS2 clang64 / MinGW-w64 toolchain WIN32_EXECUTABLE maps to -mwindows; the CRT still calls
# main(), only the subsystem changes. Logging writes deren-debug.log in every build (no console log
# route), so no configuration needs the terminal.
set_target_properties(${PROJECT_NAME} PROPERTIES WIN32_EXECUTABLE ON)


# shared_utility: the process-wide half. vessel containers route allocations through the
# vendored mimalloc (source/third_party/mimalloc), so the dependency moved here with the allocator hook -
# the executable no longer needs MSYS2's libmimalloc.dll. vstd_lib is all it needs besides: the
# module imports NEITHER the contract nor static_utility.
# ============================================================================================
# backend_loader - WHERE THE BACKEND IS LOADED AND THE DEVICE ROOT IS ACQUIRED (batch ⑥).
#
# WHY A separate TARGET: the runtime used to do this (it loaded deren_vulkan.dll, resolved the one
# export and called it before its construction), so the APPLICATION could not answer which
# backend, from where, with which search rules, or what a failure means - and the renderer had to make a
# policy decision that is not its job. The module now sits between them:
#
#     auto core = deren::vulkan::load_api_core(core_options);   // deren.app.application (the app decides)
#     deren::vulkan::runtime runtime{core, core_options};       // the renderer (given a root)
#
# NOT IN static_utility, deliberately: that half is the pure-CPU toolkit with no loading semantics,
# and deren.utility.dynamic_link (which it holds) is the MECHANISM - open a named image, resolve a
# named symbol - not a policy about backends. This target is the policy: the file name, the search
# rules, the creation-side handshake, the named diagnosis. It links BOTH the toolkit and glfw, because
# it is also the module that crosses the image boundary and therefore translates the caller's window
# handle into the native one the DLL can understand (see the module's banner).
# ============================================================================================
add_library(backend_loader STATIC)
target_sources(backend_loader
    PUBLIC
        FILE_SET CXX_MODULES
        FILES
        source/engine/runtime/backend_loader.cppm
)
target_link_libraries(backend_loader
        promise          # the contract: create_info / api_core / abi_version
        static_utility   # deren.utility (executable_directory / the diagnosis channel) + dynamic_link
        glfw             # glfwGetWin32Window: the ONE field translated for the wire
)

# The file dialog (source/utility/platform_dialog.cpp, for the config's `model = "ask"`) is GetOpenFileNameW,
# which lives in the common dialog library. Windows-only, like the backend itself.


# Application-level support modules. The renderer's pass wiring lives here, not in deren_engine:
# the engine records whatever chain it is handed, while this target holds the chain this app builds.
# It holds the managed host glue only: project config, pipeline setup, the renderer, the scripting
# bridge and the environment baker. There is no native preview mode left to support.
add_library(app_support STATIC)
target_sources(app_support
    PUBLIC
        FILE_SET CXX_MODULES
        FILES
        source/app/app_config.cppm
        source/app/app_pipelines.cppm
        source/app/app_renderer.cppm
        source/app/app_application.cppm
        source/app/app_toon.cppm
        source/app/capture.cppm
        source/app/environment_loader.cppm
        source/app/glfw.cppm
        source/app/window_ime.cppm
        source/app/image_loader.cppm
        source/app/startup_splash.cppm
        PRIVATE
        source/app/app_config.cpp
        source/app/app_pipelines.cpp
        source/app/app_renderer.cpp
        source/app/app_toon.cpp
        source/app/run.cpp
        source/app/bindings/registry.cpp
        source/app/bindings/frame.cpp
        source/app/bindings/environment.cpp
        source/app/bindings/animation.cpp
        source/app/bindings/scene.cpp
        source/app/bindings/assets.cpp
        source/app/bindings/window.cpp
        source/app/bindings/camera.cpp
        source/app/bindings/diagnostics.cpp
        source/app/bindings/lighting.cpp
        source/app/bindings/rendering.cpp
        source/app/bindings/toon.cpp
        source/app/bindings/capture.cpp
        source/app/window_ime.cpp
    )
target_link_libraries(app_support
        deren_scripting_audio
        app_config
        asset_library
        deren_assets
        deren_engine
        static_utility
        vstd_lib
        backend_loader   # deren.app.application calls load_api_core(): the app holds the acquisition (batch ⑥)
)

target_sources(app_support PRIVATE FILE_SET app_scripting_modules TYPE CXX_MODULES FILES
    source/app/app_scripting.cppm
    source/app/scripting/scene_values.cppm
    source/app/scripting/validation.cppm
    source/app/bindings/animation_buffers.cppm
    source/app/bindings/animation_state.cppm
    source/app/bindings/context.cppm)
target_sources(app_support PRIVATE
    source/app/app_scripting.cpp
    source/app/scripting/animation.cpp
    source/app/scripting/audio.cpp
    source/app/scripting/assets.cpp
    source/app/scripting/bounds.cpp
    source/app/scripting/camera.cpp
    source/app/scripting/capture.cpp
    source/app/scripting/collision.cpp
    source/app/scripting/diagnostics.cpp
    source/app/scripting/lighting.cpp
    source/app/scripting/material.cpp
    source/app/scripting/modules.cpp
    source/app/scripting/node_rotation.cpp
    source/app/scripting/node_transform.cpp
    source/app/scripting/rendering.cpp
    source/app/scripting/scene.cpp
    source/app/scripting/transform.cpp
    source/app/scripting/ui.cpp
    source/app/scripting/window.cpp
)
target_link_libraries(app_support deren_managed_host)
if(WIN32)
    # dwmapi: the dark caption attributes of the system frame. imm32: the IME seam's
    # ImmGetCompositionStringW / ImmSetCandidateWindow (see source/app/window_ime.cppm).
    target_link_libraries(app_support dwmapi imm32)
endif()
get_property(managed_runtime_files TARGET deren_scripts_base PROPERTY DEREN_MANAGED_RUNTIME_FILES)
add_custom_target(deren_managed_runtime
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:deren>/managed"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${managed_runtime_files} "$<TARGET_FILE_DIR:deren>/managed"
    DEPENDS deren_scripts_base
    VERBATIM)
add_dependencies(deren deren_managed_runtime)
# The sample's baked environment is part of the build tree, like the managed assemblies: a
# relative environment_hdr resolves against the executable's directory, so a fresh checkout needs
# these files beside deren.exe before the first run.
add_custom_target(deren_environment_assets
    COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/asset/environments" "$<TARGET_FILE_DIR:deren>/environments"
    VERBATIM)
add_dependencies(deren deren_environment_assets)

target_link_libraries(${PROJECT_NAME}
        static_utility
        deren_engine
        app_support
        # AUTO-IMPORT, and it is the opposite rule from the two graphics plugins, which are resolved
        # BY NAME at run time and are not in this link line at all (see the add_dependencies below).
        # Linking deren_assets' import library is what makes the image load before main. Its banner
        # states why an asset loader, unlike a backend, has nothing to gain from the manual regime.
        deren_assets
        deren_audio      # automatic import; the Meyers mixer remains lazy until first playback
        app_config
        vstd_lib
        glm::glm
        # (imgui is NOT linked here: the GUI is a plugin loaded by name - see deren_gui_vulkan.)
)
# BUILD ORDER, NOT LINKAGE: the runtime resolves deren_make_api_core out of deren_vulkan.dll at run
# time (source/engine/runtime/runtime.constructor.cppm), so the DLL has to exist beside the executable - but the
# executable must NOT link it (an import library would load the backend before main, which is the
# load-time binding the flip removes). A missing DLL is then a NAMED loader panic instead of a system
# 'entry point not found' dialog. shared_utility.dll comes in through static_utility's link interface;
# listing deren_vulkan here also drags it in, and the explicit pair below documents the package: the
# backend ships as deren_vulkan.dll + shared_utility.dll, both beside the executable.
add_dependencies(${PROJECT_NAME} deren_vulkan shared_utility)

add_library(rmlui_support STATIC)
target_sources(rmlui_support PUBLIC FILE_SET CXX_MODULES FILES
    source/ui/rml_document.cppm source/ui/rml_overlay.cppm source/ui/rml_scripting.cppm)
target_sources(rmlui_support PRIVATE source/ui/rml_document.cpp source/ui/rml_overlay.cpp)
target_link_libraries(rmlui_support PUBLIC promise vstd_lib static_utility deren_script_api
    PRIVATE RmlUi::Core stb_vendored)
target_link_libraries(app_support rmlui_support)

if(VR_BUILD_TESTS)
    target_compile_definitions(app_support PRIVATE DEREN_APP_SCRIPTING_TEST_ACCESS)
    target_sources(app_support PRIVATE source/app/app_scripting_test_access.cpp)

    add_executable(test_scene_transform_revision source/tests/test_scene_transform_revision.cpp)
    target_link_libraries(test_scene_transform_revision PRIVATE
        "$<TARGET_FILE:app_support>"
        deren_scripting_audio
        app_config
        asset_library
        deren_assets
        deren_engine
        static_utility
        vstd_lib
        backend_loader
        rmlui_support
        deren_managed_host)
    add_dependencies(test_scene_transform_revision app_support)
    target_compile_definitions(test_scene_transform_revision PRIVATE
        VR_SCENE_TRANSFORM_TEST_GAME="${CMAKE_BINARY_DIR}/source/scripting/scene_transform_revision_game/Game.dll")
    add_dependencies(test_scene_transform_revision deren_managed_runtime deren_managed_scene_transform_test_game)
    add_test(NAME test_scene_transform_revision COMMAND test_scene_transform_revision)
    list(APPEND DEREN_OPTIONAL_TEST_TARGETS test_scene_transform_revision)
endif()

if(VR_BUILD_TESTS AND WIN32)
    add_executable(test_ime_text source/tests/test_ime_text.cpp)
    target_link_libraries(test_ime_text PRIVATE vstd_lib)
    add_test(NAME test_ime_text COMMAND test_ime_text)
    add_executable(test_glfw_input source/tests/test_glfw_input.cpp)
    target_sources(test_glfw_input PRIVATE FILE_SET CXX_MODULES FILES source/app/glfw.cppm)
    target_link_libraries(test_glfw_input PRIVATE app_config static_utility glfw vstd_lib dwmapi)
    add_test(NAME test_glfw_input COMMAND test_glfw_input)
    list(APPEND DEREN_OPTIONAL_TEST_TARGETS test_ime_text test_glfw_input)
endif()

if(VR_BUILD_TESTS)
    add_executable(test_rml_document source/tests/test_rml_document.cpp)
    target_link_libraries(test_rml_document PRIVATE rmlui_support vstd_lib static_utility)
    target_compile_definitions(test_rml_document PRIVATE
        VR_RMLUI_DEMO_DIR="${CMAKE_CURRENT_SOURCE_DIR}/source/ui/demo")
    add_test(NAME test_rml_document COMMAND test_rml_document)
    list(APPEND DEREN_OPTIONAL_TEST_TARGETS test_rml_document)
endif()

if(VR_BUILD_TESTS)
    add_executable(test_rml_scripting source/tests/test_rml_scripting.cpp)
    target_link_libraries(test_rml_scripting PRIVATE rmlui_support deren_script_api)
    target_compile_definitions(test_rml_scripting PRIVATE
        VR_RMLUI_DEMO_DIR="${CMAKE_CURRENT_SOURCE_DIR}/source/ui/demo")
    add_test(NAME test_rml_scripting COMMAND test_rml_scripting)
    list(APPEND DEREN_OPTIONAL_TEST_TARGETS test_rml_scripting)
endif()
