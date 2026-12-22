# ADR-149 (issue #1893): the gallery from the data-driven generator, to compare its goldens and build
# time with the default output. Off by default; the generated bodies are the `.g.cpp` files.
option(TESSERA_GALLERY_DATA_DRIVEN "Generate the gallery with --data-driven-template (ADR-149)" OFF)
set(_gallery_codegen_flags)
if (TESSERA_GALLERY_DATA_DRIVEN)
    set(_gallery_codegen_flags --data-driven-template)
    set(_gallery_bodies ${_gallery_outputs})
    list(FILTER _gallery_bodies INCLUDE REGEX "\\.g\\.hpp$")
    list(TRANSFORM _gallery_bodies REPLACE "\\.hpp$" ".cpp")
    list(APPEND _gallery_outputs ${_gallery_bodies})
endif ()
