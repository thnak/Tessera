# Dev-only HTTP host override v1

Status: implemented (issue #1899). Redirects matching requests to a test server, attaches test
credentials and shows a banner while doing so. `include/tessera/appfw/host_override.hpp`, library
`tessera_appfw_host_override`; rules are read through [`config-v1.md`](config-v1.md).

## 1. Build gate

The library, its tests and every symbol of it exist only with the CMake option
`TESSERA_BUILD_HOST_OVERRIDE` (default `OFF`). `TESSERA_SHIPPING`, set by the `release` presets and
those inheriting them, forces it off even when it was asked for; the `ci` presets turn it on to test
it. A build of your own that ships must leave it off or set `TESSERA_SHIPPING=ON`. The library
defines `TESSERA_HOST_OVERRIDE`; guard the application's wiring with it.

## 2. Wiring

1. Declare `net.overrides` and each token key in the config allowlist.
2. Add a `TextFileConfigSource(files, path, "net.overrides")` for the rule file
   (`tessera.json` `net.overrides.file`, generated as `kHostOverridesFile`).
3. Create `HostOverrideService`, call `install()` on the `InterceptorConfig` after adding the
   application's interceptors, and set `NetClientConfig::allow_cleartext_for` to
   `cleartext_predicate()`.
4. Create a `HostOverrideBanner` on the window's `OverlayHost`.

Every request through that `InterceptedHttpService`, generated or hand-written, is then covered.

## 3. Rule file

```json
{ "rules": [ {
  "match":   { "host": "api.example.com", "port": 443, "pathPrefix": "/v1" },
  "rewrite": { "scheme": "http", "host": "localhost", "port": 8080 },
  "allowCleartext": true,
  "auth": { "header": "Authorization", "scheme": "Bearer", "token": { "env": "TEST_API_TOKEN" } }
} ] }
```

At most 32 rules and 64 KiB; unknown members are errors. `match.host` and `rewrite.host` are bare
host names; `port`, `pathPrefix` (whole path segments), `scheme` and `auth` are optional;
`rewrite.scheme` is required. An `http` rewrite requires `"allowCleartext": true`. The longest
matching `pathPrefix` wins, then a rule naming a port, then file order.

`token` is a reference and never the token: `{"env": key}`, a declared config key that is set
(normally by the environment), or `{"secret": {"service": s, "account": a}}`, a
[`SecretStore`](../../decisions/ADR-078-secret-storage-platform-keystore.md) entry.

## 4. Behaviour

- Order: the rewrite, then the application's interceptors (they see the new URL), then the matched
  rule's header again, then the single-flight 401 refresh and the transport.
- On a match the request's `Authorization`, `Cookie`, `Proxy-Authorization` and `Host` headers are
  removed before anything is attached. An application interceptor that adds a credential under
  another name, or `Authorization` when the rule's header differs, still reaches the test server:
  make it check the host.
- Cleartext is permitted for the rewritten request only. A redirect from it to another cleartext
  origin is refused. Redirects are otherwise followed as usual, with the cross-origin credential
  drop of [`networking-v1.md`](networking-v1.md), and are not rewritten again.
- The rule file reloads live. An invalid file, an unset token key or an unreadable secret keeps the
  last good table and logs a diagnostic without values. Removing the file turns the layer off.
- Secrets are read when a table is loaded and attached only on a match. While the first table's
  secrets are still being read, or if one fails, matching requests are rewritten without
  credentials rather than sent to the real host.
- `HostOverrideOptions`: `enabled` (`net.overrides.enabled`) false, or `deterministic` true, ignores
  the rules entirely.
- Not covered: traffic that does not go through the wrapped `HttpService` (WebSocket and live
  connections, network images, media sources).

## 5. Banner

From the first match, a toast-layer entry that cannot be dismissed lists, for the rest of the
session, each override that matched (at most 8): original host, target and whether auth was
attached. It never shows a token.
