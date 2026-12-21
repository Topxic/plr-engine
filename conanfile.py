from conan import ConanFile
from conan.tools.cmake import CMake, cmake_layout, CMakeToolchain


class PlrEngine(ConanFile):
    name = "plr-engine"
    version = "0.1.0"
    settings = "os", "compiler", "build_type", "arch"
    exports_sources = "CMakeLists.txt", "include/*", "src/*", "tests/*"
    generators = "CMakeDeps"

    def requirements(self):
        # Exact versions and recipe revisions are pinned in conan.lock; see "Updating dependencies"
        # in the README to change them.
        self.requires("glm/1.0.1")
        self.requires("nlohmann_json/3.11.3")
        self.requires("imgui/1.92.7-docking")
        if self.settings.os != "Emscripten":
            self.requires("glfw/3.4")
            self.requires("glew/2.2.0")
            self.requires("glslang/1.4.350.0")
            self.requires("spirv-cross/1.4.350.0")

    def build_requirements(self):
        self.test_requires("doctest/2.4.12")
        self.test_requires("stb/cci.20240531")  # plr::testing reads and writes PNGs
        if self.settings.os != "Emscripten":
            # glslangValidator compiles the examples' and tests' shaders at build time
            # (cmake/PlrShaders.cmake); as a tool requirement it lands on CMAKE_PROGRAM_PATH.
            self.tool_requires("glslang/<host_version>")

    def layout(self):
        cmake_layout(self)

    def generate(self):
        tc = CMakeToolchain(self)
        tc.generate()

    def build(self):
        cmake = CMake(self)
        cmake.configure()
        cmake.build()

    def package(self):
        CMake(self).install()

    def package_info(self):
        self.cpp_info.libs = ["plr"]
