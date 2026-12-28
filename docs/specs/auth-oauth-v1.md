# OAuth sign-in and its fallbacks v1

Status: accepted direction of [ADR-159](../../decisions/ADR-159-auth-session.md) (owner, 2026-12-28);
**nothing here is implemented**. Part of [`auth-session-v1.md`](auth-session-v1.md).

The app is a public client: it uses the authorization code flow with PKCE (RFC 7636) in the system browser
(RFC 8252), never an embedded web view, and ships no client secret.

## 1. Three ways to finish

| Way | When | What the user does |
|---|---|---|
| Browser | First choice | Signs in; the browser returns to the app on a loopback address |
| QR and code | The provider has a device authorization endpoint (RFC 8628) | Scans the QR with a phone, or types the short code at the shown address on any device |
| Link as text | Always | Copies the sign-in link into a browser **on this computer** |

A QR of the ordinary sign-in link would not work: the phone could not return to an app on the computer. So the
QR is offered only with the device flow.

## 2. Rules

| Id | Rule |
|---|---|
| OA1 | The panel MUST show the other ways when opening the browser fails, **and** offer them while waiting ("Browser did not open?"), because a system can report success and show nothing. |
| OA2 | Switching ways MUST NOT restart the app or lose the screen the user came from. |
| OA3 | The first way that finishes wins; the others are cancelled and their late answers dropped. |
| OA4 | Every shown link and code has a copy button and is readable text. The QR is never the only form. |
| OA5 | The device flow polls on the `TimerQueue` at the server's interval (5 s if none), slows down on `slow_down`, and stops on denial, expiry or cancel. |
| OA6 | An expired code offers a new one. |
| OA7 | The device flow starts only on a user action, and the panel names the app and provider: a code sent by someone else is a phishing route (RFC 8628 section 5.4). |
| OA8 | The loopback listener binds to the loopback address only, checks `state`, takes one answer and closes. |
| OA9 | If no way is possible, the user gets an error that says why, not a spinner. |

## 3. API

The app gives an `OAuthConfig`: client id, authorization and token endpoints, scopes, and optionally the device
authorization endpoint. `AuthSession` observes as one record for the panel:

```text
stage (opening | waiting | failed), link, userCode, verificationUri, qrText, secondsLeft, message
```

`auth.signInWithProvider(remember)` answers `Result<void>`; `auth.cancelSignIn()` ends the attempt. A library
`SignInPanel` draws the record; an app may draw its own.

## 4. What has to be built

| Piece | Today |
|---|---|
| Opening the browser | `ShellService::submit_open_url` exists |
| Copy buttons | [`use-clipboard-v1.md`](use-clipboard-v1.md) is specified |
| Loopback listener | None: the net module is a client only |
| QR encoder and `QRCode` component | Listed for library stage 3; needs a license-checked encoder and its dependency entries |

## 5. Open

Mobile redirects (app links) and the Wasm preview are not designed here.
