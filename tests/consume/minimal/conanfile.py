# SPDX-License-Identifier: MIT
"""Conan 2 consumer recipe for the minimal external Tessera app (issue #1846).

`conan create .` in the Tessera checkout builds the Tessera package (including the
tessera_codegen host tool); `conan install`/`conan build` here generates a CMakeToolchain whose
CMAKE_PREFIX_PATH points at that package's prefix, so `find_package(Tessera CONFIG)` loads the
package's own TesseraConfig.cmake and `tessera_add_app()` runs the packaged TSX compiler.
"""

from conan import ConanFile
from conan.tools.cmake import CMake, CMakeToolchain, cmake_layout


class ConsumeMinimalConan(ConanFile):
    name = "consume_minimal"
    version = "0.1.0"
    settings = "os", "arch", "compiler", "build_type"
    requires = "tessera/0.0.1"
    generators = ()

    def layout(self):
        cmake_layout(self)

    def generate(self):
        tc = CMakeToolchain(self)
        # Tessera ships its own package config (find_package(Tessera) + tessera_add_app()); the
        # packaged TesseraConfig.cmake is found through the package folder.
        tc.cache_variables["CMAKE_PREFIX_PATH"] = self.dependencies["tessera"].package_folder
        tc.cache_variables["CMAKE_BUILD_TYPE"] = str(self.settings.build_type)
        tc.generate()

    def build(self):
        cmake = CMake(self)
        cmake.configure()
        cmake.build()
