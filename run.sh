#!/bin/sh
set -eu
project_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
gikey_build_dir="${XDG_CACHE_HOME:-$HOME/.cache}/gikey/cpp-build"
mkdir -p "$gikey_build_dir"
if ! cmake -S "$project_dir" -B "$gikey_build_dir" -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON > "$gikey_build_dir/configure.log" 2>&1; then
    cat "$gikey_build_dir/configure.log" >&2
    exit 1
fi
if ! cmake --build "$gikey_build_dir" --parallel 2 > "$gikey_build_dir/build.log" 2>&1; then
    cat "$gikey_build_dir/build.log" >&2
    exit 1
fi
# Diagnostics/previews must never replace the user's running tray app.
for option in "$@"; do
    case "$option" in
        --quit-running|--doctor|--check-config|--probe|--fixture|--demo|--render-demo|--render-settings|--help|-h)
            exec "$gikey_build_dir/gikey" "$@" ;;
    esac
done
# Keep the tray process outside the build terminal/tool process lifetime.
# A separate transient unit also leaves diagnostic invocations independent.
if command -v systemd-run >/dev/null 2>&1 && systemctl --user show-environment >/dev/null 2>&1; then
    exec systemd-run --user --collect --quiet \
        --unit="gikey-runtime-$(date +%s)-$$" \
        --working-directory="$project_dir" \
        --property=Restart=on-failure --property=RestartSec=2 \
        "$gikey_build_dir/gikey" --replace "$@"
fi
nohup "$gikey_build_dir/gikey" --replace "$@" </dev/null >/dev/null 2>&1 &
