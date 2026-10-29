# Project instructions

- Build and test on each local OS. Do not add, register, enable, or run GitHub Actions workflows for this repository.
- Default local build scripts must build successfully before gracefully stopping and restarting the app. A failed build must leave the running app intact.
- Build-only and diagnostic/preview invocations must not restart the running tray/menu-bar app.
- Preserve OS permission boundaries and the user's login-startup preference. Do not enable login startup automatically when it was not already enabled.

- Scroll policy is shared across OSes: a short press completes exactly the configured scroll amount, crediting motion already delivered; a hold scrolls smoothly from the first validated frame at a speed proportional to that amount, and stops on release. Keep this policy in shared code, not per-OS variants.
