# Project Status — QNX 8.0 Vehicle-Health Supervisor (Plan B)

- **Hackathon:** QNX Global Hackathon (Devpost, Automotive & Mobility)
- **Deadlines:** Submit target Dec 14, 2026; Hard close Dec 15, 2026 2:00 PM ET
- **Repository:** `https://github.com/z143dk/qnx-vehicle-supervisor` (public)
- **Last Verified:** 2026-12-12 UTC
- **Build Hosts:**
  - Windows x86_64 host with **QNX SDP 8.0** (`qcc` 12.2.0: `gcc_ntox86_64`, `gcc_ntoaarch64le`) — verified **2026-12-12**
  - Ubuntu 24.04 Linux x86_64 (`gcc 13.3.0`, `clang`, GNU `make`) — verified **2026-12-12**
- **Honesty Note:** Telemetry is simulated in-process (`sim_next_sample()` + CLI fault injection; no live CAN/ECU hardware). QNX SDP 8.0 `qcc` cross-compilation is verified for both `x86_64` and `aarch64le`; live execution inside a QNX 8.0 QEMU VM is the next step.

---

## 1. What Builds

| Target / Check | Status | Details |
| --- | --- | --- |
| `make gcc` | **PASS** | Compiled `supervisor.c` -> `supervisor` with `gcc -std=c11 -O2 -Wall -Wextra -Wpedantic -Werror` (0 warnings, 0 errors). |
| `clang` strict syntax check | **PASS** | `clang -std=c11 -O2 -Wall -Wextra -Wpedantic -Werror -fsyntax-only supervisor.c` exited `0` (0 warnings, 0 errors). |
| `qcc -Vgcc_ntox86_64` (`supervisor-qnx`) | **PASS (2026-12-12)** | Verified on Windows host with QNX SDP 8.0 (`qcc` 12.2.0): `qcc -Vgcc_ntox86_64 -std=c11 -O2 -Wall -Wextra -o supervisor-qnx supervisor.c` exited `0` (0 warnings, 0 errors). Produced 22,600-byte ELF64 x86_64 PIE binary. Full log in `QNX_BUILD_LOG.txt`. |
| `qcc -Vgcc_ntoaarch64le` (`supervisor-qnx-aarch64`) | **PASS (2026-12-12)** | Verified on Windows host with QNX SDP 8.0 (`qcc` 12.2.0): `qcc -Vgcc_ntoaarch64le -std=c11 -O2 -Wall -Wextra -o supervisor-qnx-aarch64 supervisor.c` exited `0` (0 warnings, 0 errors). Produced 22,936-byte ELF64 AArch64 PIE binary. Full log in `QNX_BUILD_LOG.txt`. |

---

## 2. What Runs

| Check | Status | Details |
| --- | --- | --- |
| `make test` (`./supervisor --self-test`) | **PASS** | `SELF-TEST PASS: all 4 threshold/DTC/logging checks succeeded (Linux POSIX Host (gcc/clang)).` |
| `./demo.sh` -> `DEMO_OUTPUT.txt` | **PASS** | Executed 5 supervision cycles at 200 ms period (`mono=0ms, 200ms, 400ms, 600ms, 800ms`; `deadline_overruns=0`). Injected out-of-range sample at cycle #3 (`speed=172.5 km/h`, `coolant=121.4 C`, `batt=10.60 V`, `DTC=0x0003` -> `P0217, P0562`). Supervisor flagged `[ CRITICAL ANOMALY ]`, displayed `[CRIT]` on all 4 rows, and appended the timestamped log entry to `demo_anomalies.log`. Full transcript captured in `DEMO_OUTPUT.txt`. |
| QNX 8.0 target runtime (QEMU / RPi4) | **NOT RUN (NEXT STEP)** | Real QNX 8.0 ELF64 binaries (`supervisor-qnx` and `supervisor-qnx-aarch64`) are built and verified; booting a QNX 8.0 QEMU image and running `supervisor-qnx` is next. |

---

## 3. Exact Commands Verified

```bash
# Windows host with QNX SDP 8.0 (verified 2026-12-12; full log in QNX_BUILD_LOG.txt):
call C:\Users\z143d\qnx800\qnxsdp-env.bat
qcc -V
qcc -Vgcc_ntox86_64 -std=c11 -O2 -Wall -Wextra -o supervisor-qnx supervisor.c
qcc -Vgcc_ntoaarch64le -std=c11 -O2 -Wall -Wextra -o supervisor-qnx-aarch64 supervisor.c

# Linux host: clean and compile with gcc (strict C11 + Werror)
make clean && make gcc

# Run built-in threshold / DTC / logger unit tests
make test

# Cross-compiler portability check with clang
clang -std=c11 -O2 -Wall -Wextra -Wpedantic -Werror -fsyntax-only supervisor.c

# Run reproducible out-of-range injection demo and capture output
./demo.sh | tee DEMO_OUTPUT.txt
```

---

## 4. Blockers & Next Steps Before Submission (Target: Dec 14)

1. **QNX 8.0 QEMU Target Run (Next Step — `qcc` Compilation Now Complete):**
   - **Done (2026-12-12):** `supervisor.c` compiled cleanly without modification on a Windows host with QNX SDP 8.0 for both `gcc_ntox86_64` (`supervisor-qnx`, 22,600 bytes) and `gcc_ntoaarch64le` (`supervisor-qnx-aarch64`, 22,936 bytes). Full transcript captured in `QNX_BUILD_LOG.txt`.
   - **Next:** Boot a QNX 8.0 x86_64 QEMU target VM (or Raspberry Pi 4 for `aarch64le`), transfer the compiled binary, and run:
     ```bash
     ./supervisor-qnx --self-test
     ./supervisor-qnx --samples 5 --interval-ms 200 --inject-at 3 --log /tmp/anomalies.log --no-ansi
     ```
   - Telemetry remains simulated (`sim_next_sample()` + CLI fault injection); no physical CAN bus or vehicle ECU is connected.

2. **Devpost Submission (Manual Step — Intentionally Not Performed):**
   - Submission to Devpost is intentionally left to the human participant before the Dec 14 target / Dec 15, 2026 2:00 PM ET hard close.
   - If QNX 8.0 target execution is verified before submission, consider appending a screenshot or terminal capture of `supervisor_qnx` running on QNX 8.0 to the README and Devpost entry.
