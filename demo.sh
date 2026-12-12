#!/usr/bin/env bash
# demo.sh - Reproducible anomaly-injection demonstration for qnx-vehicle-supervisor
# Runs 5 supervision cycles (200 ms period), injecting a multi-channel out-of-range
# sample at cycle #3, displays the live console dashboard snapshots, and prints
# the appended anomaly log line(s).

set -euo pipefail

BIN="./supervisor"
LOG_FILE="demo_anomalies.log"

if [[ ! -x "${BIN}" ]]; then
    echo "Building supervisor with gcc..."
    make gcc
fi

rm -f "${LOG_FILE}"

echo "=== QNX 8.0 Vehicle-Health Supervisor Demo ==="
echo "Command: ${BIN} --samples 5 --interval-ms 200 --seed 42 --inject-at 3 --inject 172.5,121.4,10.6,0x03 --log ${LOG_FILE} --no-ansi"
echo ""

"${BIN}" \
    --samples 5 \
    --interval-ms 200 \
    --seed 42 \
    --inject-at 3 \
    --inject 172.5,121.4,10.6,0x03 \
    --log "${LOG_FILE}" \
    --no-ansi

echo ""
echo "=== Contents of ${LOG_FILE} ==="
cat "${LOG_FILE}"
