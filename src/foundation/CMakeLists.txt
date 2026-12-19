# SPDX-License-Identifier: MIT

# Foundation layer: the small, stable, hot types and tables every other layer is built from. It
# depends on nothing but the standard library (scripts/check_foundation_layering.py). See
# docs/architecture/foundation-value.md.
add_subdirectory(value)
