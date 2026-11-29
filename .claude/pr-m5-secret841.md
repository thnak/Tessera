# SecretStore: Linux Secret Service back end, Windows availability probe (#841)

Refs #841 (narrowed; follow-ups #1155, #1156). ADR-078 stays Proposed.

- `SecretServiceBackend` (`org.freedesktop.secrets` over `tessera::dbus`, no libsecret): plain session, SearchItems/CreateItem(replace)/GetSecret/Delete, unlock prompts (dismissed is AccessDenied), no bus or no service is Unavailable, bounded poll waits with no clock.
- `WinCredSecretBackend::available()` is now a non-prompting probe so a logon with no vault reports Unavailable; wincred test adds a blob at the 2560-byte cap.
- ADR-078 evidence section updated; wrapped-key form needs an AEAD dependency decision (#1155); real keyring CI, service-account run and the #403 gate are #1156.

Verification: appfw_secret, appfw_secret_service, appfw_secret_wincred pass on Windows (vs2026 Release); on the Linux box (GCC, -Werror) appfw_secret, appfw_secret_service and appfw_secret_service_bus (real dbus-daemon via dbus-run-session) pass; gates.py 15/15; clang-format 22.1.3.

🤖 Generated with [Claude Code](https://claude.com/claude-code)
