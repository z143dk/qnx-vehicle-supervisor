# Project Status — QNX 8.0 Vehicle-Health Supervisor (Plan B)

- **Hackathon:** QNX Global Hackathon (Devpost, Automotive & Mobility)
- **Deadlines:** Submit target Dec 14, 2026; Hard close Dec 15, 2026 2:00 PM ET
- **Repository:** `https://github.com/z143dk/qnx-vehicle-supervisor` (public)
- **Last Verified:** 2026-12-12 UTC
- **Build Host:** Ubuntu 24.04 Linux x86_64 (`gcc 13.3.0`, `clang`, GNU `make`)

---

## 1. What Builds

| Target / Check | Status | Details |
| --- | --- | --- |
| `make gcc` | **PASS** | Compiled `supervisor.c` -> `supervisor` with `gcc -std=c11 -O2 -Wall -Wextra -Wpedantic -Werror` (0 warnings, 0 errors). |
| `clang` strict syntax check | **PASS** | `clang -std=c11 -O2 -Wall -Wextra -Wpedantic -Werror -fsyntax-only supervisor.c` exited `0` (0 warnings, 0 errors). |
| `make qcc` (`qcc -Vgcc_ntox86_64`) | **NOT RUN (BLOCKED — NO QNX SDP ON HOST)** | `Makefile` target implemented and verified to detect missing `qcc` cleanly with instructions to source `qnxsdp-env.sh`. Cannot execute `qcc` on this VM because QNX SDP 8.0 is not installed. |
| `make qcc-aarch64` (`qcc -Vgcc_ntoaarch64le`) | **NOT RUN (BLOCKED — NO QNX SDP ON HOST)** | Same as `make qcc` above. |

---

## 2. What Runs

| Check | Status | Details |
| --- | --- | --- |
| `make test` (`./supervisor --self-test`) | **PASS** | `SELF-TEST PASS: all 4 threshold/DTC/logging checks succeeded (Linux POSIX Host (gcc/clang)).` |
| `./demo.sh` -> `DEMO_OUTPUT.txt` | **PASS** | Executed 5 supervision cycles at 200 ms period (`mono=0ms, 200ms, 400ms, 600ms, 800ms`; `deadline_overruns=0`). Injected out-of-range sample at cycle #3 (`speed=172.5 km/h`, `coolant=121.4 C`, `batt=10.60 V`, `DTC=0x0003` -> `P0217, P0562`). Supervisor flagged `[ CRITICAL ANOMALY ]`, displayed `[CRIT]` on all 4 rows, and appended the timestamped log entry to `demo_anomalies.log`. Full transcript captured in `DEMO_OUTPUT.txt`. |
| QNX 8.0 target runtime (QEMU / RPi4) | **NOT RUN** | Requires QNX SDP 8.0 + QNX 8.0 target image (not present in this build environment). |

---

## 3. Exact Commands Verified

```bash
# Clean and compile with gcc (strict C11 + Werror)
make clean && make gcc

# Run built-in threshold / DTC / logger unit tests
make test

# Cross-compiler portability check with clang
clang -std=c11 -O2 -Wall -Wextra -Wpedantic -Werror -fsyntax-only supervisor.c

# Run reproducible out-of-range injection demo and capture output
./demo.sh | tee DEMO_OUTPUT.txt

# Verify graceful diagnostic when qcc is unavailable
make qcc
```

---

## 4. Blockers & Next Steps Before Submission (Target: Dec 14)

1. **QNX SDP 8.0 (`qcc`) compilation & target run (External Environment Blocker):**
   - `qcc` is not installed in this Linux devbox, and downloading QNX SDP 8.0 requires a QNX account and license acceptance (explicitly out of scope for this automated run).
   - **Action needed by owner on a machine with QNX SDP 8.0:**
     ```bash
     source ~/qnx800/qnxsdp-env.sh
     make qcc                 # or: make qcc-aarch64
     # Copy supervisor_qnx to QNX 8.0 QEMU VM or Raspberry Pi 4 and run:
     ./supervisor_qnx --samples 5 --interval-ms 200 --inject-at 3 --log /tmp/anomalies.log --no-ansi
     ```
   - Code portability has been guarded to minimize any `qcc` friction: strict ISO C11 (`_POSIX_C_SOURCE 200809L`), standard POSIX clocks/signals (`clock_gettime`, `nanosleep`, `gmtime_r`, `sigaction`), no Linux-specific headers, no GNU extensions, and no `-lm` dependency.

2. **Devpost Submission (Manual Step — Intentionally Not Performed):**
   - Submission to Devpost is intentionally left to the human participant before the Dec 14 target / Dec 15, 2026 2:00 PM ET hard close.
   - If QNX 8.0 target execution is verified before submission, consider appending a screenshot or terminal capture of `supervisor_qnx` running on QNX 8.0 to the README and Devpost entry.
