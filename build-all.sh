#!/usr/bin/env bash
# Builds all plugins, one after the other, by calling each plugin's build.sh.
# Stops at the first one that fails. Options are passed on to every build.sh;
# --help lists them.

set -euo pipefail

cd "$(dirname "${BASH_SOURCE[0]}")"

for script in */build.sh; do
    [[ "${script}" != shortcutextender/* ]] || continue   # deprecated
    echo "==== ${script%/build.sh} ===="
    "./${script}" "$@"
done
