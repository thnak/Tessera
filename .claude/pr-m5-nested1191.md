Refs #1191. Closes #1180.

#1180 (conditional slot content beside conditional/list Slot siblings) was already implemented by the callee's `slot_index_`/`slot_count_` walk (#1195); this corrects the stale router-shim-v1 sentence that still said the Slot must have only static siblings.

#1191 (list in the slot of a per-item instance) needs per-item list tables, two-level NodeId strides and recursive instance lifecycle loops; not built. The plan-walk diagnostic now names #1191 and the workaround, and compiler-node-state.md section 6.1 records the design.

Verification: scripts/gates.py 15/15, clang-format 22.1.3 clean. Message-only code change; no build tree was configured.

🤖 Generated with [Claude Code](https://claude.com/claude-code)
