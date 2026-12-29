#!/usr/bin/env bash
set -euo pipefail

# Thin POSIX entrypoint for CyberTerm vimer.top deployment script.
# Delegates all validation, backup, copy, verification, and auto-rollback to deploy-vimer.mjs.
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
exec node "${SCRIPT_DIR}/deploy-vimer.mjs" "$@"
