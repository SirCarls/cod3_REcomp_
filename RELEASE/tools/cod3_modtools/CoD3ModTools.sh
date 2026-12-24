#!/usr/bin/env bash
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
TOOLS_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
PYTHONPATH="$TOOLS_DIR${PYTHONPATH:+:$PYTHONPATH}" exec python3 -m cod3_modtools "$@"
