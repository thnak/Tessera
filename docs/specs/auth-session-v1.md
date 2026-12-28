# Auth session v1: sign-in, sign-out and token storage

Status: proposed with [ADR-159](../../decisions/ADR-159-auth-session.md); **nothing here is implemented**. It
builds on `SecretStore` ([ADR-078](../../decisions/ADR-078-secret-storage-platform-keystore.md)), the `auth`
step of [`net-middleware-v1.md`](net-middleware-v1.md), [`Result<T>`](result-v1.md) and the guards of
[`navigation-v1.md`](navigation-v1.md) section 4.

## 1. Who does what

`AuthSession` (framework) owns the state, the tokens, refresh and sign-out cleanup. The app implements how
its server signs in:

```cpp
struct Tokens { SecretBytes access; SecretBytes refresh; std::optional<std::uint32_t> expires_in_s; };

class AuthDelegate {
public:
    virtual void sign_in(SecretBytes user, SecretBytes password, CancellationToken, TokensDone) = 0;
    virtual void refresh(const SecretBytes& refresh, CancellationToken, TokensDone) = 0;
    virtual void revoke(const SecretBytes& refresh, CancellationToken, RevokeDone done) { done(); }
};
```

`TokensDone` takes a `Result<Tokens>`: `invalid` means the server refused the credentials, `failed` means it
could not be asked. These calls go to the transport, not through the `auth` step.

## 2. State

| State | Meaning |
|---|---|
| `restoring` | Startup: reading the keystore |
| `signedOut` | No session |
| `signedIn` | A session; a refresh in progress does not change this |
| `expired` | The server refused the refresh; the same user has to sign in again |

## 3. Rules

| Id | Rule |
|---|---|
| AS1 | The access token stays in memory. Only the refresh token is stored, in `SecretStore`. |
| AS2 | With no keystore (Wasm, or a Linux box with no Secret Service) or a value over its size cap, the session works but is not remembered. There is no file fallback. |
| AS3 | Tokens and passwords are never in logs, state snapshots, saved UI state or TSX state. |
| AS4 | Restoring never blocks the UI thread. A protected route waits in `restoring` and gets `login` in `signedOut`. |
| AS5 | One refresh runs at a time; waiting requests resume when it ends. A replaced refresh token is stored before they do. |
| AS6 | `invalid` from a refresh sets `expired`. `failed` (offline, server error) MUST NOT sign the user out. |
| AS7 | A response that arrives for an ended session is dropped. |

## 4. Sign-out

In order: enter `signedOut`; cancel the user's requests; erase the stored token; clear user-scoped cache,
resources, routes and pending links; clear cookies; discard grid drafts; then call `revoke`, whose failure
does not restore the session. A sign-out the user asks for first runs the unsaved-changes guard
(`has_unsaved()` of [grid editing](data-grid-editing-v1.md)).

`expired` is not a sign-out: protected screens are covered, unsaved drafts stay in memory, and they are
discarded if a different user signs in.

## 5. TSX

`AuthSession` is a built-in service, like `RouterService`:

```tsx
const auth = useService<AuthSession>();
const state = useObservable(auth.state);
const result = await auth.signIn(user, password); // Result<void>
result.match({ ok: ..., invalid: ..., conflict: ..., failed: ... });
```

`signOut()` returns nothing. TSX never sees a token.

## 6. Not covered

OAuth or OpenID browser flows (openapi-services-v1 implements none in V1), several accounts at once,
biometric unlock.

## 7. Slices

1. `AuthSession` in C++ with a fake delegate and `FakeSecretStore` (AS1 to AS7, sign-out order).
2. The `auth` middleware step over it.
3. The TSX service and the route guard. Needs `Result<T>`.

## 8. Open questions

1. Should drafts survive `expired`, as proposed, or be discarded at once?
2. Is password sign-in enough for the first release, or is an OAuth flow needed?
3. Should sign-in be remembered by default, or only when the user ticks "keep me signed in"?
