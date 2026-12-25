#!/usr/bin/env bash
set -euo pipefail

repo_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
export XDG_CONFIG_HOME="$repo_dir/build/profile/config"
export XDG_CACHE_HOME="$repo_dir/build/profile/cache"
export XDG_DATA_HOME="$repo_dir/build/profile/data"
export XDG_STATE_HOME="$repo_dir/build/profile/state"
mkdir -p -- "$XDG_CONFIG_HOME" "$XDG_CACHE_HOME" "$XDG_DATA_HOME" "$XDG_STATE_HOME"
exec "$repo_dir/build/run/bin/xournalpp" "$@"
