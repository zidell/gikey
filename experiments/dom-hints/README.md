# DOM hint latency experiment

Display-only Manifest V3 extension. This tests whether browser-local collection
and drawing can meet a 500ms first-hint budget. It does not replace the native
Gikey hotkey, click validation, settings or tray app. Pressing a hint key does
not activate a target in this prototype.

## Run

```sh
cd experiments/dom-hints
npm ci
npx playwright install chromium
npm test
node tests/benchmark.mjs --live
```

Tests use a temporary browser profile, remove it in `finally`, close their
browser/server, and never restart the native tray app. No CI workflow is added.
`results/benchmark.json` records per-run measurements; generated output is ignored.
The optional live check deliberately fails if Etoland serves an access-denied
page rather than the requested article. A fast empty/error page is not a pass.

For a manual check, load `extension/` unpacked in Chrome, open the article, and
press Alt+Shift+G. Yellow labels appear; the green footer reports browser-side
FIRST/DOM/ALL milliseconds. Escape, scrolling, resizing or hiding the page removes
the overlays in all injected frames. Remove the extension after the experiment.
The prototype requests only activeTab/scripting and explicit Etoland/loopback
origins; it does not request universal host access or change site permissions.

## Collection and lifetime

- Query native and ARIA controls plus explicit click-handler attributes. Perform
  DOM/style/geometry reads before inserting the overlay, with per-request caches.
- Validate visibility, disabled/inert ancestry, clipping and point hits. Ordinary
  wrappers do not clip positioned children merely because their own box is small.
- Discover open shadow roots. Draw within each frame so the browser handles frame
  coordinates. Top-frame hints paint before child-frame collection finishes.
- Reserve a separate frame code namespace, preventing cross-frame code collisions.
- Bound candidates to 4000 and collection to 250ms; report truncation. The tests
  reject incomplete scans. Bound frame painting waits and cancel their rAF/timer.
- Idle state has no observers, polling, native connections or periodic work.
  Event handlers exist only while hints are visible and use AbortController cleanup.

## What the measurement means

`messageToFirstMs` starts before an extension-page runtime message and ends at
the top document's second requestAnimationFrame after inserting labels. This
includes service-worker dispatch, script injection, collection and a paint
opportunity. The first iteration requests worker shutdown; `workerRestart` records
whether its close event was actually observed. Other iterations reuse the worker.
`firstMs` in the manual footer starts inside the service worker.

These are **not** native double-Ctrl-to-screen timings: Gikey IPC and physical
display/compositor presentation are not measured. Headless Chromium also differs
from the user's normal Chrome profile. Page loading time is excluded.

Tests cover the 10-target discovery fixture, all 48 six-level buttons, a 25,206-node
layout with 24-level controls, partial overflow clipping, fixed descendants,
transparent/inert/covered/disabled exclusions, open Shadow DOM, same-origin and
cross-origin frames, unique codes and cancellation in every frame.

Closed shadow roots, browser-internal pages/native controls, handler-only controls
without discoverable DOM semantics, rotated clipping and parent-page occlusion of
cross-origin frames still need production handling or accessibility fallback.
Production work must also add native hotkey transport, selection routing, fresh
click validation and cancellation on navigation; this experiment does not claim
full accessibility feature parity.

References: [Chrome scripting API](https://developer.chrome.com/docs/extensions/reference/api/scripting),
[Playwright extension testing](https://playwright.dev/docs/chrome-extensions).
