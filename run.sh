#!/bin/sh
set -eu
project_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
givim_build_dir="${XDG_CACHE_HOME:-$HOME/.cache}/givim/cpp-build"
mkdir -p "$givim_build_dir"
if ! cmake -S "$project_dir" -B "$givim_build_dir" -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON > "$givim_build_dir/configure.log" 2>&1; then
    cat "$givim_build_dir/configure.log" >&2
    exit 1
fi
if ! cmake --build "$givim_build_dir" --parallel 2 > "$givim_build_dir/build.log" 2>&1; then
    cat "$givim_build_dir/build.log" >&2
    exit 1
fi
exec "$givim_build_dir/givim" "$@"
