# SPDX-License-Identifier: MIT
"""Conan 2 recipe for Tessera (issue #1846).

Packages the static framework, public headers, bundled packages and the two build-host tools
(tessera_codegen and tessera_identity) in one prefix; consumers use the package's own
TesseraConfig.cmake (find_package(Tessera CONFIG COMPONENTS ...)) and tessera_add_app(). The TSX
compiler is installed as a host tool under bin/ and is never linked into the target.
"""

from conan import ConanFile
from conan.tools.cmake import CMake, CMakeToolchain, cmake_layout
from conan.tools.files import copy
from conan.errors import ConanInvalidConfiguration
import os


class TesseraConan(ConanFile):
    name = "tessera"
    version = "0.0.1"
    description = "Tessera: cross-platform C++ UI framework with a TSX-to-native compiler"
    license = "MIT"
    url = "https://github.com/thnak/Tessera"
    homepage = "https://github.com/thnak/Tessera"
    package_type = "static-library"
    settings = "os", "arch", "compiler", "build_type"
    options = {"shared": [False], "fPIC": [True, False]}
    default_options = {"shared": False, "fPIC": True}
    exports_sources = (
        "CMakeLists.txt",
        "cmake/*",
        "include/*",
        "src/*",
        "tools/*",
        "tests/*",
        "samples/*",
        "third_party/*",
        "packages/*",
        "scripts/*",
        "LICENSE",
        "THIRD_PARTY_NOTICES.md",
        "THIRD_PARTY_LICENSES.txt",
        "sbom.spdx.json",
        "licenses/*",
    )

    def validate(self):
        if self.options.shared:
            raise ConanInvalidConfiguration(
                "Tessera statically links into the application (ADR-012); shared=True is unsupported"
            )

    def layout(self):
        cmake_layout(self)

    def generate(self):
        tc = CMakeToolchain(self)
        # Framework-only build: consumers get the SDK packages and host tools, never the repo tests
        # or PoCs. The GPU-free subset keeps the recipe deterministic on a plain toolchain; a
        # consumer that needs Vulkan/ThorVG builds Tessera with those options from source or a
        # package built with them.
        tc.cache_variables["TESSERA_BUILD_TESTS"] = "OFF"
        tc.cache_variables["TESSERA_BUILD_POC"] = "OFF"
        tc.cache_variables["TESSERA_BUILD_TOOLS"] = "OFF"
        tc.cache_variables["TESSERA_BUILD_GALLERY"] = "OFF"
        tc.cache_variables["TESSERA_BUILD_VULKAN"] = "OFF"
        tc.cache_variables["TESSERA_BUILD_D3D12"] = "OFF"
        tc.cache_variables["TESSERA_BUILD_WEBGPU"] = "OFF"
        tc.cache_variables["TESSERA_ENABLE_THORVG"] = "OFF"
        tc.cache_variables["TESSERA_ENABLE_VIEWER3D"] = "OFF"
        tc.cache_variables["TESSERA_APPFW_SQLITE"] = "OFF"
        tc.cache_variables["TESSERA_ICU_REDUCED_DATA"] = "OFF"
        tc.cache_variables["TESSERA_USE_COMPILER_CACHE"] = "OFF"
        # The shared standard-library PCH is built per compile-option set, and the Conan toolchain
        # adds `-fpie` to executables under its `fPIC` option; a CI ccache with
        # `CCACHE_SLOPPINESS=pch_defines` can then hand a target a PCH built with different PIE
        # flags, which GCC rejects ("created and used with different settings of -fpie") under
        # -Werror. A packaging build does not need the PCH, so drop it instead of depending on
        # launcher flags nobody controls from here.
        tc.cache_variables["TESSERA_PRECOMPILE_STD_HEADERS"] = "OFF"
        tc.cache_variables["TESSERA_STATIC_RUNTIME"] = "ON"
        tc.cache_variables["TESSERA_INSTALL"] = "ON"
        tc.cache_variables["BUILD_SHARED_LIBS"] = "OFF"
        tc.generate()

    def build(self):
        cmake = CMake(self)
        cmake.configure()
        cmake.build(target="tessera_sdk_package")

    def package(self):
        cmake = CMake(self)
        cmake.install()
        # The install already carries LICENSE, notices and the SBOM under share/tessera/licenses;
        # copy the project license into the conventional licenses/ directory too for Conan's own
        # license metadata tooling.
        copy(self, "LICENSE", src=self.source_folder, dst=os.path.join(self.package_folder, "licenses"))

    def package_info(self):
        self.cpp_info.includedirs = ["include"]
        self.cpp_info.libdirs = ["lib"]
        self.cpp_info.bindirs = ["bin"]
        # The shipped TesseraConfig.cmake defines the Tessera:: targets and tessera_add_app(); do not
        # let Conan's CMakeDeps generate a competing config for the same file name.
        self.cpp_info.set_property("cmake_find_mode", "none")
        self.cpp_info.builddirs = ["lib/cmake/Tessera"]
