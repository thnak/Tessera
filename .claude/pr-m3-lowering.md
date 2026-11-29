## Summary
- NavLink className now accepts the idiomatic destructured state: `({ isActive }) => ...` and `({ isActive: on }) => ...` (parser: one destructured arrow parameter, accepted only as a JSX attribute value; shim substitution rewrites the bound names to the compile-time active expression).
- Another member (`isPending`) or a destructured className on a plain `Link` is `TESSERA_SHIM_FORM`; elsewhere a destructured parameter stays a parse error.
- aria-current split to #1125 (needs a closed-set V1 aria name with an accessibility effect first).

Refs #1119, #1125

## Verification
- Linux (GCC 15 -Werror): shim_router, jsx_parser, jsx_expression, jsx_adversarial, jsx_rules, lowering_links_labels, lowering_golden, shim_store, shim_i18n, jsx_react_core pass.
- Windows vs2026 Release: shim_router_tests pass. gates.py --quiet 15/15, clang-format 22.1.3 clean.

🤖 Generated with [Claude Code](https://claude.com/claude-code)
