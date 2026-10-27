#!/bin/sh
set -eu
project_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
gikey_build_dir="$project_dir/build"
cmake -S "$project_dir" -B "$gikey_build_dir" -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build "$gikey_build_dir" --parallel 2
if command -v macdeployqt >/dev/null 2>&1; then
    macdeployqt "$gikey_build_dir/gikey.app" -always-overwrite -no-strip
fi
codesign --force --deep --sign - "$gikey_build_dir/gikey.app"
printf '%s\n' "Built: $gikey_build_dir/gikey.app"
