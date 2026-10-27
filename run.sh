#!/bin/sh
set -eu
project_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
key_hits_build_dir="${XDG_CACHE_HOME:-$HOME/.cache}/key-hits/cpp-build"
mkdir -p "$key_hits_build_dir"
if ! cmake -S "$project_dir" -B "$key_hits_build_dir" -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON > "$key_hits_build_dir/configure.log" 2>&1; then
    cat "$key_hits_build_dir/configure.log" >&2
    exit 1
fi
if ! cmake --build "$key_hits_build_dir" --parallel 2 > "$key_hits_build_dir/build.log" 2>&1; then
    cat "$key_hits_build_dir/build.log" >&2
    exit 1
fi
exec "$key_hits_build_dir/key-hits" "$@"
