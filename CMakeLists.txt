cmake_minimum_required(VERSION 3.24)
project(plr-engine VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(PLR_BUILD_TESTS "Build unit tests" ON)
option(PLR_BUILD_EXAMPLES "Build examples" ON)
option(PLR_BUILD_OPENGL "Build the OpenGL backend and GLFW platform (desktop only)" ON)
option(PLR_BUILD_TESTING_SUPPORT "Build plr::testing (golden-image helpers for render tests)" ${PLR_BUILD_TESTS})

if(EMSCRIPTEN)
    set(PLR_PLATFORM web)
else()
    set(PLR_PLATFORM desktop)
endif()

find_package(glm REQUIRED)
find_package(nlohmann_json REQUIRED)

add_library(plr
    src/shader/Reflection.cpp
    src/shader/FileWatcher.cpp
    src/shader/ReloadableShader.cpp
    src/shader/ReloadablePipeline.cpp
    src/rhi/Types.cpp
    src/platform/Input.cpp
    src/platform/Touch.cpp
    src/platform/Capture.cpp
    src/platform/Hardware.cpp
    src/core/Camera.cpp
    src/core/Controls.cpp
    src/core/PropertySystem.cpp
    src/core/Quality.cpp)
target_link_libraries(plr PUBLIC glm::glm PRIVATE nlohmann_json::nlohmann_json)
add_library(plr::plr ALIAS plr)
target_include_directories(plr PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>)
target_compile_features(plr PUBLIC cxx_std_20)
if(MSVC)
    target_compile_options(plr PRIVATE /W4)
else()
    target_compile_options(plr PRIVATE -Wall -Wextra -Wpedantic)
endif()

list(APPEND CMAKE_MODULE_PATH ${CMAKE_CURRENT_SOURCE_DIR}/cmake)
set(PLR_ENGINE_DIR ${CMAKE_CURRENT_SOURCE_DIR})
if(EMSCRIPTEN)
    include(PlrWebShaders)
else()
    include(PlrShaders)
endif()

if(PLR_BUILD_OPENGL AND NOT EMSCRIPTEN)
    find_package(glfw3 REQUIRED)
    find_package(GLEW REQUIRED)
    find_package(imgui REQUIRED)
    find_package(glslang REQUIRED)
    find_package(spirv-cross REQUIRED)
    # Dear ImGui backends ship as sources in the Conan package (res/bindings).
    get_target_property(_imgui_inc imgui::imgui INTERFACE_INCLUDE_DIRECTORIES)
    list(GET _imgui_inc 0 _imgui_inc)
    set(IMGUI_BINDINGS_DIR "${_imgui_inc}/../res/bindings")
    target_sources(plr PRIVATE
        ${IMGUI_BINDINGS_DIR}/imgui_impl_glfw.cpp
        ${IMGUI_BINDINGS_DIR}/imgui_impl_opengl3.cpp
        src/ui/Gui.cpp
        src/ui/FileDialog.cpp
        src/ui/TextField.cpp
        src/shader/ShaderCompiler.cpp
        src/rhi/opengl/GLDevice.cpp
        src/platform/glfw/GlfwPlatform.cpp)
    target_link_libraries(plr PUBLIC glfw GLEW::GLEW imgui::imgui)
    target_include_directories(plr PRIVATE ${IMGUI_BINDINGS_DIR})
    target_link_libraries(plr PRIVATE
        glslang::glslang glslang::SPIRV glslang::glslang-default-resource-limits
        spirv-cross::spirv-cross)
endif()

if(EMSCRIPTEN)
    # WebGPU via Dawn's emdawnwebgpu port with WebGL 2 as the fallback, window/input via emscripten's GLFW port.
    find_package(imgui REQUIRED)
    get_target_property(_imgui_inc imgui::imgui INTERFACE_INCLUDE_DIRECTORIES)
    list(GET _imgui_inc 0 _imgui_inc)
    set(IMGUI_BINDINGS_DIR "${_imgui_inc}/../res/bindings")
    target_sources(plr PRIVATE
        ${IMGUI_BINDINGS_DIR}/imgui_impl_glfw.cpp
        ${IMGUI_BINDINGS_DIR}/imgui_impl_wgpu.cpp
        ${IMGUI_BINDINGS_DIR}/imgui_impl_opengl3.cpp # for WebGL 2
        src/ui/Gui.cpp
        src/ui/FileDialog.cpp
        src/ui/TextField.cpp
        src/rhi/webgpu/WebGPUDevice.cpp
        src/rhi/webgl/WebGL2Device.cpp
        src/platform/web/WebPlatform.cpp)
    target_include_directories(plr PRIVATE ${IMGUI_BINDINGS_DIR})
    target_link_libraries(plr PUBLIC imgui::imgui)
    # WebGPU clip space has depth 0..1, unlike OpenGL's -1..1
    target_compile_definitions(plr PUBLIC GLM_FORCE_DEPTH_ZERO_TO_ONE IMGUI_IMPL_WEBGPU_BACKEND_DAWN)
    target_compile_definitions(plr PRIVATE IMGUI_IMPL_OPENGL_ES3)
    target_compile_options(plr PUBLIC --use-port=emdawnwebgpu --use-port=contrib.glfw3)
    target_link_options(plr PUBLIC --use-port=emdawnwebgpu --use-port=contrib.glfw3
        -sMIN_WEBGL_VERSION=2 -sMAX_WEBGL_VERSION=2 -sALLOW_MEMORY_GROWTH=1 -sSTACK_SIZE=1MB)
endif()

if(EMSCRIPTEN OR PLR_BUILD_OPENGL)
    # ImGuizmo (transform gizmos for plr::ui). Not taken from Conan: ConanCenter's package is old
    # and pins an older imgui. Only ImGuizmo.cpp is compiled, against the Conan imgui.
    include(FetchContent)
    FetchContent_Declare(imguizmo
        GIT_REPOSITORY https://github.com/CedricGuillemet/ImGuizmo.git
        GIT_TAG 105e4fde45e4e74aae8973d98750820ef7aca7e2
        SOURCE_SUBDIR _no_cmake) # skip its CMakeLists (it builds extras and an example)
    FetchContent_MakeAvailable(imguizmo)
    target_sources(plr PRIVATE ${imguizmo_SOURCE_DIR}/src/ImGuizmo.cpp)
    target_include_directories(plr PRIVATE ${imguizmo_SOURCE_DIR}/src)
    # Third-party code: don't apply the project's warning flags to it.
    set_source_files_properties(${imguizmo_SOURCE_DIR}/src/ImGuizmo.cpp PROPERTIES COMPILE_OPTIONS -w)
endif()

if(PLR_BUILD_OPENGL AND NOT EMSCRIPTEN)
    add_executable(plr-shaderc tools/shaderc/main.cpp)
    target_link_libraries(plr-shaderc PRIVATE plr::plr
        glslang::glslang glslang::SPIRV glslang::glslang-default-resource-limits)
    set_target_properties(plr-shaderc PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/tools/shaderc)
    include(PlrShaderCheck) # plr_add_shader_check(), also used by projects that embed the engine
endif()

if(PLR_BUILD_EXAMPLES AND (EMSCRIPTEN OR PLR_BUILD_OPENGL))
    add_subdirectory(examples)
endif()

if(PLR_BUILD_TESTS OR PLR_BUILD_TESTING_SUPPORT)
    add_subdirectory(testing)
    include(PlrRenderTest) # plr_add_render_test(), also used by projects that embed the engine
endif()

if(PLR_BUILD_TESTS AND EMSCRIPTEN)
    # The web build's tests are one wasm page for the WebGPU backend, run in a browser
    # (tests/web/run.mjs); the native test binaries need a desktop build.
    add_subdirectory(tests/web)
elseif(PLR_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

include(GNUInstallDirs)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(TARGETS plr EXPORT plrTargets ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
