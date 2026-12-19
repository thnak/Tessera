// SPDX-License-Identifier: MIT

// The project's embedded image bundle (`<module>_images.hpp`, issue #1299 slice 1): every
// PNG/JPEG/WebP file under `assets.images` of `tessera.json`, embedded exactly like the vector
// bundle so the sink's `ImagePaintConfig::bundle` paints an `Image` node's literal `src`.
//
// This mirrors `emit_vector_assets_header` (src/compiler/codegen/src/media/emit_vector.cpp): one sorted
// `AssetEntry` table plus one contiguous byte blob and an inline `images::bundle()` accessor. It
// differs only in where the bytes come from (files on disk, not synthesized documents) and in the
// header probe that rejects a file outside the documented limits before it is embedded.

#pragma once

#include "regenerate.hpp"
#include "regenerate_assets.hpp"
#include "tessera/compiler/codegen/codegen.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace tessera::compiler::codegen::cli::internal {

// One embedded image: the normalized asset name (the project-relative POSIX path), the file's MIME
// type and its encoded bytes (not the decoded raster; the runtime decodes once by content hash).
struct ImageAsset {
    std::string name;
    std::string mime;
    std::vector<std::uint8_t> bytes;
};

// Collects the images of every `assets.images` root of the project, in sorted-by-name order (the
// bundle's lookup invariant). A directory is walked recursively; a file is embedded directly. The
// PNG/JPEG/WebP signature, the per-file byte cap and the declared dimensions are checked here from
// the file header, so a malformed or oversized asset fails the build with the same TESSERA_JSX
// image codes the intrinsic documents. Returns false after reporting on a failure.
[[nodiscard]] bool collect_project_images(const ProjectIdentity& identity,
                                          std::vector<ImageAsset>& images, Outcome& outcome);

// Emits `<module>_images.hpp` for the collected images, or an empty string when there are none (so
// a project that references no image emits no file and every existing golden stays byte-identical).
[[nodiscard]] std::string emit_project_images_header(std::string_view module_name,
                                                     const std::vector<ImageAsset>& images);

// Collects the project images and, when there are any, appends `<module>_images.hpp` to `files`.
// Returns false after reporting when a root cannot be read or a file is out of limits.
[[nodiscard]] bool add_image_file(std::string_view module_name, const ProjectIdentity& identity,
                                  std::vector<tessera::compiler::codegen::GeneratedFile>& files,
                                  Outcome& outcome);

} // namespace tessera::compiler::codegen::cli::internal
