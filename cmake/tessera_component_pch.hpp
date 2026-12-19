// SPDX-License-Identifier: MIT

// The include set every generated component header carries (issue #1893): the scene framework
// headers and the standard headers the generated bases use. Precompiled once per target that
// applies tessera_precompile_component_headers(), it removes the parse of this set from every
// generated translation unit.
//
// Per-target only. Unlike the standard-library PCH this header pulls project headers, which read
// project macros, so it must never be shared between targets through REUSE_FROM: the flag identity
// helper deliberately keeps only a few definitions for a std-only header.
#pragma once

#include "tessera/foundation/value/static_names.hpp"
#include "tessera/ui/scene/component_lifecycle.hpp"
#include "tessera/ui/scene/dirty_mask.hpp"
#include "tessera/ui/scene/event_payloads.hpp"
#include "tessera/ui/scene/list_diagnostics.hpp"
#include "tessera/ui/scene/list_ops.hpp"
#include "tessera/ui/scene/list_reconcile.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/node_ids.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/scene/state_snapshot.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"

#include <array>
#include <charconv>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>
