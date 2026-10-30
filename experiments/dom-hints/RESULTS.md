# 2026-10-30 Linux results

## User's Chrome, requested Etoland article

`https://etoland.co.kr/b/etohumor07/view/-9541629`, same visible page,
temporary unpacked extension, Alt+Shift+G. Values read from the on-page report:

| Run | First top-frame hints | DOM collection | Top targets | All injected frames |
| --- | ---: | ---: | ---: | ---: |
| 1 | 300ms | 169ms | 105 | 617ms |
| 2 | 148ms | 98ms | 105 | 354ms |
| 3 | 162ms | 119ms | 105 | 354ms |

All three first-display observations meet the 500ms browser-side goal. The first
run's child-frame completion exceeds it. These are service-worker entry through
a paint opportunity, **not** native Gikey hotkey-to-physical-display measurements.
No native Gikey bridge has been added. The native app's existing path remains.

The isolated test profile received HTTP 403 / 접근 제한 안내 from this site.
Its zero-target timings were rejected; they are not included as article results.

## Automated isolated Chromium

Recorded full regression run, five requests per case, Chromium 153.0.8010.12:

| Fixture | First-display observations (ms) | Coverage |
| --- | --- | --- |
| Discovery | 27 / 28 / 33 / 26 / 29 | 10 expected targets including child frame |
| Six-level wrappers | 58 / 37 / 25 / 29 / 28 | All 48 buttons |
| 25,206 DOM nodes, 24-level wrappers | 332 / 232 / 169 / 146 / 147 | All 48 buttons |
| Clipping / cross-origin frame | 69 / 7 / 18 / 15 / 16 | All four required targets |

Runtime-message-to-first-frame metric includes extension dispatch and injection.
Tests reject missing targets, truncation, covered/disabled/inert/transparent
targets, frame code collisions and overlays remaining after Escape in any frame. Hidden frames and inert shadow-root descendants are also covered; hidden-frame paint waits must terminate.
No worker close event was observed after the test's CDP stop request, so these
numbers do not establish cold service-worker wake-up latency.

This establishes a useful DOM-path prototype, not production feature parity or
a universal 500ms guarantee. See README for collection/coordinate limitations
and the native transport/selection/validation work still required.
