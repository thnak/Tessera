# ADR-159: `AuthSession` owns session state, tokens and sign-out; the app implements sign-in

- Status: Accepted
- Date: 2026-12-28
- Area: app-framework
- Issues: none
- Evidence: owner decision, 2026-12-28 (drafts survive expiry, OAuth with fallbacks, remember only on request). [secret_store.hpp](../include/tessera/appfw/secret_store.hpp) stores secrets and [http_interceptors.hpp](../include/tessera/appfw/http_interceptors.hpp) refreshes on a 401, but nothing owns a session or its cleanup.
- Related: [ADR-078](ADR-078-secret-storage-platform-keystore.md), [ADR-157](ADR-157-result-type.md), [ADR-158](ADR-158-network-middleware.md); spec [auth-session-v1](../docs/specs/auth-session-v1.md).

## Context

The owner asked for sign-in, sign-out and token storage after the middleware chain. Several specs require
logout to clear user data, and no component is responsible for doing it.

## Decision

1. A framework `AuthSession` owns the state, refresh, storage and sign-out order.
2. The app implements `AuthDelegate`: sign in, refresh, revoke.
3. Only the refresh token is stored, in the platform keystore, only when the user asks, with no file fallback.
4. A refused refresh is `expired`, not a sign-out; a network failure changes nothing.
5. TSX gets a built-in service and never sees a token.
6. OAuth uses the system browser with PKCE, and falls back to a QR and code (device flow) or a link as text
   ([auth-oauth-v1](../docs/specs/auth-oauth-v1.md)).

## Consequences

- Sign-out has one place to clear user data; each new user-scoped store must register there.
- Without a keystore the user signs in again at each start.

## Alternatives

- Leave it to each app. Rejected: the cleanup list and the token rules are easy to get wrong.
- OAuth left to each app. Rejected: the fallbacks and the security rules would be rebuilt every time.
