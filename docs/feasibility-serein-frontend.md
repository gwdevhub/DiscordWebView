# Feasibility: a React/Tailwind Discord front-end using Serein's logic

Status: superseded. The Rust options below were dropped: the protocol logic is being rewritten in C++ under `core/` instead, and the
build follows gwlauncher's bootstrap (no Docker). The findings about Serein's code and Discord's terms still stand. Serein was read
from `ViceVerse-cz/Serein` on `main` (2026-12-08), not cloned.

## Verdict

- **Feasible, with one correction to the premise.** Serein is not a web app. Its UI is egui/wgpu (native Rust), so none of its UI code can be reused in React. What *is* reusable is its Rust protocol layer: model, REST, Gateway and the client-core logic. A React/Tailwind front-end would sit on top of that layer.
- **Memory win is plausible but unmeasured.** Discord's web bundle is the cost today. Our own React bundle would be far smaller, but any webview still carries an engine baseline (WebKitGTK or WebView2). Expect a real reduction, not Serein's native footprint. Measure before committing.
- **The main risk is not technical.** Serein's own README says automating normal accounts outside the official API violates Discord's Terms of Service. The current app runs Discord's official web client, which is a different position from running a third-party client against the account. This needs a decision from you before any build (see Risks).

## What Serein is

- Apache-2.0 / MIT dual-licensed (`MIT OR Apache-2.0`), so reuse is permitted with notices kept.
- Workspace split: `crates/ui` (egui, ~5.2 MB source), `apps/desktop` (~2.1 MB), and the protocol stack below.
- Talks to Discord's public Gateway and REST endpoints directly with the user's account. No bot API, no web bundle.

## What can be reused

Checked the `Cargo.toml` of each crate. None of the protocol crates depends on egui, eframe or `ui`.

| Crate | Source size | Role | Depends on UI? |
|---|---|---|---|
| `model` | 345 KB | shared data types | no (serde, zeroize) |
| `discord-protocol` | 571 KB | DTOs / payload shapes, decoding | no |
| `discord-api` | 570 KB | REST calls | no (uses client-core, wreq) |
| `discord-gateway` | 407 KB | WebSocket Gateway session | no (uses client-core, tokio) |
| `client-core` | 1.5 MB | business logic: channels, messages, reactions, permissions, read state, threads, search, invites | no |
| `session-cache`, `local-store` | ~220 KB | cache and SQLite storage | no |

Roughly 3.5 MB of Rust source sits in the reusable layer, and parts of it (tests, examples) would be dropped. The voice crates (`discord-voice`, `deepfilternet`, ~1.6 MB) are out of scope for the first version.

Not reusable: everything under `crates/ui`, `apps/desktop`, the egui vendor copy, and the extension (wasm) host.

Parts that need a decision before reuse:
- `client_core::fingerprint` and `discord-api` transport: built to make requests match Discord's desktop client (browser TLS and HTTP/2 fingerprint via `wreq`, plus super-properties). See Risks.
- `wreq`, `wreq-util` and `btls` are pinned to **git revisions**, not crates.io releases. Any port inherits that pin.

## Architecture options

**A. Tauri 2 (recommended).** Rust backend uses the reusable crates. Commands and events cross an IPC bridge. React + Tailwind run in the system webview (WebKitGTK on Linux, WebView2 on Windows). Serein already ships on the same two engines through `wry`, so the platform behaviour is known.

**B. `wry` + `tao` directly.** Same shape as A without Tauri's app framework. Less to learn, more glue code to write ourselves (IPC, asset serving, packaging).

**C. Keep the C++ WebViewWindow host and add a Rust sidecar.** Lowest rewrite of the current host, but two processes and an IPC protocol to maintain. Not recommended.

Recommendation: **A**. The current host (`src/*.cpp`, C++ on WebViewWindow) would be replaced, not extended. That is the largest single cost. The sibling `WebViewWindow` checkout is not needed for A.

## Scope for a first version (MVP)

In: login, guild and channel list, message timeline with loading and history, send, reply, edit and delete, reactions, typing indicator, DMs, unread state, desktop notifications, settings.

Out: voice, video, screen share, camera, extensions, game activity, Spotify, emoji upload.

Porting the MVP means exposing roughly 15 to 25 Tauri commands (one per user action) and a few event streams (Gateway dispatches, read state, presence). The Rust side reuses `client-core` so the React side never sees raw Discord payloads.

## Memory expectations

Not measured. What we know:
- The current app pays for Discord's full web client (large JS heap and DOM).
- A React UI with a virtualised message list and no Discord bundle should use noticeably less JS memory.
- Each webview process still has a baseline. Expect the total to fall, not to reach native-egui levels.

Measurement step (cheap, do first): run the current app for a fixed time on a fixed account, record RSS of all WebKit/WebView2 processes, and compare against a throwaway React page in the same host. That gives a real number before any protocol work.

## Risks

1. **Terms of Service (highest).** Serein's README warns that automating normal accounts outside the official OAuth2/bot API violates Discord's Terms and can get the account terminated. A React client that logs in with the user's account is the same category. The current app avoids this by running Discord's own client. Please decide whether you accept this risk for your account.
2. **Transport identity spoofing.** Serein sends browser and Electron fingerprints so its requests look like the official desktop client, and documents it as "unofficial". That is the part most likely to draw enforcement, and its purpose is to look like something it is not. **I would not port it.** If we go ahead, we should decide what identity we honestly send, knowing it may get rejected.
3. **Token capture.** Serein's login reads the `Authorization` header from a temporary Discord login webview. Porting that means handling a live credential in our own process. Storage should use the OS keyring (Serein uses `keyring`), not plain files.
4. **Maintenance.** The protocol is reverse-engineered. Serein's own docs show ongoing churn (build numbers, badge routes, startup behaviour). We would inherit that churn and need to track upstream.
5. **Licensing.** Keep Serein's copyright and licence notices (`THIRD_PARTY_NOTICES.md`) and the `LICENSE-*` files if we copy code.
6. **Pinned git dependencies.** Using Serein's `wreq`/`btls` revisions brings unreleased code into the build. Check whether plain crates.io versions suffice for the reused crates.

## Open questions for you

1. Accept the Terms of Service risk of a third-party client, or keep the official web client and only reduce its memory another way (for example, closing it when idle, or a lighter wrapper around the same site)?
2. If we go ahead, which host do you want: Tauri (A) or the raw `wry` route (B)?
3. Should the first milestone be the memory measurement only, before any code?

## Suggested first step

1. Measure the current app's memory (RSS of all WebKit/WebView2 processes) over a fixed session.
2. Build a throwaway Tauri + React + Tailwind page with a fixed message list, in the same host, and measure again.
3. Only then decide on the protocol port, after question 1 is answered.
