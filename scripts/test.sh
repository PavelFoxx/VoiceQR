#!/bin/bash
set -eu
cd "$(dirname "$0")/.."
export PYTHONPATH="$PWD/scripts"
source .work/venv/bin/activate
python tests/unit/test_core.py
python tests/integration/print_test.py
if [ "${1:-}" = --full ]; then
 python tests/benchmarks/run.py
 python tests/benchmarks/run.py --sweep
 python tests/benchmarks/experiments.py
fi
