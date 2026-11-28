## Summary
- Generated controlled TextInput/TextArea now applies `readOnly` to its `EditController` (literal once at wiring, expressions on every `apply_state()`).
- Event-slot budget: codegen rejects a controlled field whose extra events exceed the free binding slots (8 minus 6 editor minus 1 onChange), and rejects `onSubmit` (it bound EditText, which the editor consumes), instead of silently dropping bindings.
- #1091: a string callback payload is a spec/IR change; documented the proposed rule (`std::function<void(std::string_view)>`, valid for the call) in component-model-v1.md and left it open for an owner decision.
- Remaining from #1090 (placeholder paint, Enter-submit event) split to #1101; #1090 can be closed once that is accepted.

Refs #1090 #1091 #1101

## Test plan
- codegen_dynamic (new text-input wiring cases), codegen_runtime, forms_codegen, forms_codegen_runtime on Linux GCC 15 -Werror: pass.
- `python -B scripts/gates.py --quiet`: 15/15.

🤖 Generated with [Claude Code](https://claude.com/claude-code)
