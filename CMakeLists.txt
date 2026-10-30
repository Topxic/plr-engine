cmake_minimum_required(VERSION 3.24)
project(darling-engine VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(DARLING_BUILD_TESTS "Build unit tests" ON)
option(DARLING_BUILD_EXAMPLES "Build examples" ON)
option(DARLING_BUILD_OPENGL "Build the OpenGL backend and GLFW platform (desktop only)" ON)

if(EMSCRIPTEN)
    set(DARLING_PLATFORM web)
else()
    set(DARLING_PLATFORM desktop)
endif()

find_package(glm REQUIRED)
find_package(nlohmann_json REQUIRED)

add_library(darling
    src/shader/Reflection.cpp
    src/shader/FileWatcher.cpp
    src/shader/ReloadableShader.cpp
    src/shader/ReloadablePipeline.cpp
    src/rhi/Types.cpp
    src/platform/Input.cpp
    src/core/Camera.cpp
    src/core/Controls.cpp
    src/core/PropertySystem.cpp)
target_link_libraries(darling PUBLIC glm::glm PRIVATE nlohmann_json::nlohmann_json)
add_library(darling::darling ALIAS darling)
target_include_directories(darling PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>)
target_compile_features(darling PUBLIC cxx_std_20)
if(MSVC)
    target_compile_options(darling PRIVATE /W4)
else()
    target_compile_options(darling PRIVATE -Wall -Wextra -Wpedantic)
endif()

list(APPEND CMAKE_MODULE_PATH ${CMAKE_CURRENT_SOURCE_DIR}/cmake)
set(DARLING_ENGINE_DIR ${CMAKE_CURRENT_SOURCE_DIR})
if(EMSCRIPTEN)
    include(DarlingWebShaders)
else()
    include(DarlingShaders)
endif()

if(DARLING_BUILD_OPENGL AND NOT EMSCRIPTEN)
    find_package(glfw3 REQUIRED)
    find_package(GLEW REQUIRED)
    find_package(imgui REQUIRED)
    find_package(glslang REQUIRED)
    find_package(spirv-cross REQUIRED)
    # Dear ImGui backends ship as sources in the Conan package (res/bindings).
    get_target_property(_imgui_inc imgui::imgui INTERFACE_INCLUDE_DIRECTORIES)
    list(GET _imgui_inc 0 _imgui_inc)
    set(IMGUI_BINDINGS_DIR "${_imgui_inc}/../res/bindings")
    target_sources(darling PRIVATE
        ${IMGUI_BINDINGS_DIR}/imgui_impl_glfw.cpp
        ${IMGUI_BINDINGS_DIR}/imgui_impl_opengl3.cpp
        src/ui/Gui.cpp
        src/shader/ShaderCompiler.cpp
        src/rhi/opengl/GLDevice.cpp
        src/platform/glfw/GlfwPlatform.cpp)
    target_link_libraries(darling PUBLIC glfw GLEW::GLEW imgui::imgui)
    target_include_directories(darling PRIVATE ${IMGUI_BINDINGS_DIR})
    target_link_libraries(darling PRIVATE
        glslang::glslang glslang::SPIRV glslang::glslang-default-resource-limits
        spirv-cross::spirv-cross)
endif()

if(EMSCRIPTEN)
    # WebGPU via Dawn's emdawnwebgpu port, window/input via emscripten's GLFW port.
    find_package(imgui REQUIRED)
    get_target_property(_imgui_inc imgui::imgui INTERFACE_INCLUDE_DIRECTORIES)
    list(GET _imgui_inc 0 _imgui_inc)
    set(IMGUI_BINDINGS_DIR "${_imgui_inc}/../res/bindings")
    target_sources(darling PRIVATE
        ${IMGUI_BINDINGS_DIR}/imgui_impl_glfw.cpp
        ${IMGUI_BINDINGS_DIR}/imgui_impl_wgpu.cpp
        src/ui/Gui.cpp
        src/rhi/webgpu/WebGPUDevice.cpp
        src/platform/web/WebPlatform.cpp)
    target_include_directories(darling PRIVATE ${IMGUI_BINDINGS_DIR})
    target_link_libraries(darling PUBLIC imgui::imgui)
    # WebGPU clip space has depth 0..1, unlike OpenGL's -1..1
    target_compile_definitions(darling PUBLIC GLM_FORCE_DEPTH_ZERO_TO_ONE IMGUI_IMPL_WEBGPU_BACKEND_DAWN)
    target_compile_options(darling PUBLIC --use-port=emdawnwebgpu --use-port=contrib.glfw3)
    target_link_options(darling PUBLIC --use-port=emdawnwebgpu --use-port=contrib.glfw3
        -sALLOW_MEMORY_GROWTH=1 -sSTACK_SIZE=1MB)
endif()

if(DARLING_BUILD_OPENGL AND NOT EMSCRIPTEN)
    add_executable(darling-shaderc tools/shaderc/main.cpp)
    target_link_libraries(darling-shaderc PRIVATE darling::darling
        glslang::glslang glslang::SPIRV glslang::glslang-default-resource-limits)
    set_target_properties(darling-shaderc PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/tools/shaderc)
endif()

# Later phases: src/rhi/webgpu, src/platform/web

if(DARLING_BUILD_EXAMPLES AND (EMSCRIPTEN OR DARLING_BUILD_OPENGL))
    add_subdirectory(examples)
endif()

if(DARLING_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

include(GNUInstallDirs)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(TARGETS darling EXPORT darlingTargets ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
