#!/bin/sh
set -eu
project_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
gikey_build_dir="$project_dir/build"
cmake -S "$project_dir" -B "$gikey_build_dir" -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build "$gikey_build_dir" --parallel 2
# Pin a real signing identity across rebuilds. An ad-hoc designated requirement
# contains the binary hash and cannot preserve macOS privacy grants after edits.
gikey_pin="$project_dir/local/macos-signing-identity"
gikey_identities=$(security find-identity -v -p codesigning | awk '/"Developer ID Application: / {print $2}')
gikey_identity=${GIKEY_SIGN_IDENTITY:-}
gikey_expected_team=
# A clean build directory must not silently switch an installed app's team.
gikey_runtime_app="$HOME/Library/Caches/gikey/local-run/gikey.app"
if [ -d "$gikey_runtime_app" ]; then
    gikey_runtime_signature=$(codesign -dv --verbose=2 "$gikey_runtime_app" 2>&1) || exit 1
    gikey_expected_team=$(printf '%s\n' "$gikey_runtime_signature" | sed -n 's/^TeamIdentifier=//p')
    if [ "$gikey_expected_team" = 'not set' ]; then gikey_expected_team=; fi
fi
if [ -f "$gikey_pin" ]; then
    gikey_pinned_identity=$(sed -n '1p' "$gikey_pin")
    gikey_pinned_team=$(sed -n '2p' "$gikey_pin")
    if [ -n "$gikey_expected_team" ] && [ "$gikey_expected_team" != "$gikey_pinned_team" ]; then
        echo 'The installed app team differs from the pinned team; the running app has been left intact.' >&2
        exit 1
    fi
    gikey_expected_team=$gikey_pinned_team
    if [ -n "$gikey_identity" ] && [ "$gikey_identity" != "$gikey_pinned_identity" ]; then
        echo 'GIKEY_SIGN_IDENTITY differs from the pinned identity; explicitly update local/macos-signing-identity to change it.' >&2
        exit 1
    fi
    gikey_identity=$gikey_pinned_identity
elif [ -z "$gikey_identity" ]; then
    if [ "$(printf '%s\n' "$gikey_identities" | awk 'NF {n++} END {print n+0}')" != 1 ]; then
        echo 'A unique valid Developer ID Application certificate is required. Set GIKEY_SIGN_IDENTITY to its SHA-1 fingerprint.' >&2
        exit 1
    fi
    gikey_identity=$gikey_identities
fi
if ! printf '%s\n' "$gikey_identities" | grep -Fxq "$gikey_identity"; then
    echo 'The pinned Developer ID certificate is not available. The running app has been left intact.' >&2
    exit 1
fi
qt_library_dir=$(qtpaths --query QT_INSTALL_LIBS)
macdeployqt "$gikey_build_dir/gikey.app" -always-overwrite -no-strip "-libpath=$qt_library_dir" "-codesign=$gikey_identity"
codesign --verify --deep --strict "$gikey_build_dir/gikey.app"
gikey_signature=$(codesign -dv --verbose=2 "$gikey_build_dir/gikey.app" 2>&1)
gikey_team=$(printf '%s\n' "$gikey_signature" | sed -n 's/^TeamIdentifier=//p')
gikey_identifier=$(printf '%s\n' "$gikey_signature" | sed -n 's/^Identifier=//p')
if [ "$gikey_identifier" != org.gikey.App ] || [ -z "$gikey_team" ] || [ "$gikey_team" = 'not set' ] || { [ -n "$gikey_expected_team" ] && [ "$gikey_team" != "$gikey_expected_team" ]; }; then
    echo 'Signed bundle identity does not match Gikey. The running app has been left intact.' >&2
    exit 1
fi
mkdir -p "$(dirname "$gikey_pin")"
printf '%s\n%s\n' "$gikey_identity" "$gikey_team" > "$gikey_pin.tmp"
mv "$gikey_pin.tmp" "$gikey_pin"
if [ "${1:-}" = "--build-only" ]; then exit 0; fi
for option in "$@"; do
    case "$option" in
        --quit-running|--doctor|--check-config|--probe|--fixture|--demo|--render-demo|--render-settings|--help|-h)
            exec "$gikey_build_dir/gikey.app/Contents/MacOS/gikey" "$@" ;;
    esac
done
"$gikey_build_dir/gikey.app/Contents/MacOS/gikey" --check-config --config "$project_dir/config.toml" "$@"
# Replace the stable runtime bundle only after a successful build/deploy and a
# graceful exit, preserving the bundle path used for macOS privacy permissions.
gikey_previous_pid=
gikey_lock="$HOME/Library/Caches/gikey/application.lock"
if [ -f "$gikey_lock" ]; then
    gikey_lock_pid=$(sed -n '1p' "$gikey_lock")
    case "$gikey_lock_pid" in
        ''|*[!0-9]*) ;;
        *) if [ "$(ps -p "$gikey_lock_pid" -o comm= 2>/dev/null || true)" = "$gikey_runtime_app/Contents/MacOS/gikey" ]; then gikey_previous_pid=$gikey_lock_pid; fi ;;
    esac
fi
"$gikey_build_dir/gikey.app/Contents/MacOS/gikey" --quit-running
# The IPC acknowledgment/lock release precedes QApplication/LaunchServices exit.
# Replacing the bundle during that interval can make open silently lose the launch.
if [ -n "$gikey_previous_pid" ]; then
    gikey_wait_count=0
    while kill -0 "$gikey_previous_pid" 2>/dev/null; do
        gikey_wait_count=$((gikey_wait_count + 1))
        if [ "$gikey_wait_count" -ge 100 ]; then echo 'The previous Gikey process has not exited; its bundle was not replaced.' >&2; exit 1; fi
        sleep 0.1
    done
fi
gikey_runtime_dir="$HOME/Library/Caches/gikey/local-run"
mkdir -p "$gikey_runtime_dir"
if [ -d "$gikey_runtime_dir/gikey.app" ]; then rm -rf "$gikey_runtime_dir/gikey.app"; fi
ditto "$gikey_build_dir/gikey.app" "$gikey_runtime_dir/gikey.app"
/System/Library/Frameworks/CoreServices.framework/Frameworks/LaunchServices.framework/Support/lsregister -f "$gikey_runtime_dir/gikey.app"
# Launch as an app, rather than making Terminal the responsible process for TCC.
env -i HOME="$HOME" USER="$USER" LOGNAME="$LOGNAME" SHELL="${SHELL:-/bin/zsh}" TMPDIR="${TMPDIR:-/tmp}" PATH=/usr/bin:/bin:/usr/sbin:/sbin \
    open -n -g "$gikey_runtime_dir/gikey.app" --args --replace --config "$project_dir/config.toml" "$@"

# Confirm that LaunchServices actually started the replacement process.
gikey_launch_count=0
while [ "$gikey_launch_count" -lt 100 ]; do
    gikey_launch_count=$((gikey_launch_count + 1))
    gikey_started_pid=$(sed -n '1p' "$gikey_lock" 2>/dev/null || true)
    case "$gikey_started_pid" in
        ''|*[!0-9]*) ;;
        *) if kill -0 "$gikey_started_pid" 2>/dev/null && [ "$(ps -p "$gikey_started_pid" -o comm= 2>/dev/null || true)" = "$gikey_runtime_app/Contents/MacOS/gikey" ]; then
               echo "Gikey relaunched successfully (PID $gikey_started_pid)."
               exit 0
           fi ;;
    esac
    sleep 0.1
done
echo 'The signed bundle was installed, but Gikey did not start. Inspect the latest app log.' >&2
exit 1
