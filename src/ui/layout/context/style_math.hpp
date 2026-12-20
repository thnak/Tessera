// SPDX-License-Identifier: MIT
//
// Arithmetic compatible with the old engine, for the formatting contexts (ADR-143). This header is
// the umbrella the contexts include: style_math_core.hpp holds the float/length/edge arithmetic,
// flex_math.hpp the flex-axis mapping. The float semantics mirror the old engine's vendored copy:
// NaN is "undefined", min/max skip an undefined side, and style lengths resolve the way the old
// engine's `StyleLength`/`Style` methods do, with the physical edges already collapsed from logical
// inline-start/end by style_resolve.cpp.

#pragma once

#include "context/flex_math.hpp"
#include "context/style_math_core.hpp"
