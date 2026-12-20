# Project instructions

## Commit, push and deploy after every change

After local verification, **immediately commit your own changes, push to `main` and complete deployment without waiting for another request or confirmation**. This repository rule overrides the global push-on-request default.
If the remote is ahead, run `git pull --rebase` and retry. Never force push.
Verify the remote commit and follow the applicable CI and deployment workflows through completion.
Verify the published GitHub Release includes the Windows ZIP, macOS DMG, Linux source archive and SHA256SUMS.

## Local development and CI

- Keep local development builds, tests and restarts independent of CI. On every main push, GitHub Actions builds and tests Windows, macOS and Linux, then publishes the tested tip to GitHub Releases. Pull requests only run CI.
- Default local build scripts must build successfully before gracefully stopping and restarting the app. A failed build must leave the running app intact.
- Build-only and diagnostic/preview invocations must not restart the running tray/menu-bar app.
- Preserve OS permission boundaries and the user's login-startup preference. Do not enable login startup automatically when it was not already enabled.
- After a local build, launch the standalone app through the OS desktop manager, outside the agent/terminal process group and cgroup: Linux user systemd service (`./run.sh`), macOS LaunchServices (`open`), Windows Explorer shortcut. Do not use a direct agent exec, `nohup`, `setsid`, or a detached child as a substitute. Verify the replacement survives its caller exiting. Diagnostic commands remain attached; Linux `./run.sh --build-only` does not restart the app.

- Scroll policy is shared across OSes: a short press completes exactly the configured scroll amount, crediting motion already delivered; a hold scrolls smoothly from the first validated frame at a speed proportional to that amount, and stops on release. Keep this policy in shared code, not per-OS variants.
- Web navigation behavior (web D/F scrolling, hint scrolling, pointer visibility while Gikey scrolls, web shortcuts) is shared across OSes. Put the policy in shared code (`src/platform/*.h` headers usable by the KWin plugin too) and keep native adapters to OS primitives; change macOS, Windows and Linux together.
