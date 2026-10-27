#!/bin/sh
set -eu
project_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
gikey_build_dir="$project_dir/build"
cmake -S "$project_dir" -B "$gikey_build_dir" -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build "$gikey_build_dir" --parallel 2
if [ "${1:-}" = "--build-only" ]; then exit 0; fi
for option in "$@"; do
    case "$option" in
        --quit-running|--doctor|--check-config|--probe|--fixture|--demo|--render-demo|--render-settings|--help|-h)
            exec "$gikey_build_dir/gikey.app/Contents/MacOS/gikey" "$@" ;;
    esac
done
macdeployqt "$gikey_build_dir/gikey.app" -always-overwrite -no-strip
codesign --force --deep --sign - "$gikey_build_dir/gikey.app"
"$gikey_build_dir/gikey.app/Contents/MacOS/gikey" --check-config --config "$project_dir/config.toml" "$@"
# Replace the stable runtime bundle only after a successful build/deploy and a
# graceful exit, preserving the bundle path used for macOS privacy permissions.
"$gikey_build_dir/gikey.app/Contents/MacOS/gikey" --quit-running
gikey_runtime_dir="$HOME/Library/Caches/gikey/local-run"
mkdir -p "$gikey_runtime_dir"
if [ -d "$gikey_runtime_dir/gikey.app" ]; then rm -rf "$gikey_runtime_dir/gikey.app"; fi
ditto "$gikey_build_dir/gikey.app" "$gikey_runtime_dir/gikey.app"
exec "$gikey_runtime_dir/gikey.app/Contents/MacOS/gikey" --replace --config "$project_dir/config.toml" "$@"
