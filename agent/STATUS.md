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
| QNX 8.0 target runtime (QEMU / RPi4) | **FAIL / BLOCKED (2026-12-13)** | Not executed on QNX 8.0 guest yet. Attempted on 2026-12-13T15:09Z from a remote Ubuntu 24.04 Linux VM (`devbox`), which cannot access local Windows paths (`C:\Users\z143d\Projects\qnx-vehicle-supervisor` or `C:\Users\z143d\qnx800`), lacks the untracked `supervisor-qnx` binary, lacks `qemu-system-x86_64`, and lacks QNX SDP 8.0 / QNX 8.0 QEMU target images (obtaining QNX SDP 8.0 or QNX Quick Start images requires myQNX sign-in and license acceptance — stopped per instructions). `README.md` claims left unchanged; `QNX_QEMU_RUN_LOG.txt` not created. |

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

## 4. QNX 8.0 QEMU Run Attempt Log (2026-12-13) — **FAIL / BLOCKED**

- **Timestamp (UTC):** `2026-12-13T15:09Z`
- **Result:** **FAIL / BLOCKED** (no QNX 8.0 QEMU guest booted; `QNX_QEMU_RUN_LOG.txt` not written; `README.md` untouched)
- **Execution Environment:** Remote Ubuntu 24.04 Linux VM (`Linux devbox 6.18.65 x86_64`), workspace `/home/antigravity/z143dk/qnx-vehicle-supervisor`
- **Exact Failure / Blockers:**
  1. **Host Environment Mismatch:** This agent runs in an isolated remote Linux cloud VM, not on Daniel's local Windows workstation. It has no access to `C:\Users\z143d\Projects\qnx-vehicle-supervisor` (including the `.gitignore`-excluded `supervisor-qnx` binary built on Dec 12) or the installed QNX SDP 8.0 at `C:\Users\z143d\qnx800`.
  2. **Missing QNX SDP 8.0, QNX 8.0 Boot Image, and QEMU in Remote VM:** `which qemu-system-x86_64 qcc mkifs` returned empty, and no QNX SDP 8.0 installation or QNX 8.0 x86_64 IFS/QEMU disk image exists in the VM.
  3. **myQNX Sign-In & License Acceptance Gate (Daniel's Tap):** Installing QNX SDP 8.0 or downloading the QNX 8.0 x86_64 Quick Start QEMU target image inside this VM requires authenticating to myQNX / QNX Software Center and accepting QNX license terms. Per instructions, stopped immediately and recorded the block rather than bypassing or fabricating results.
- **How to Unblock (Local Windows Host):**
  - Run the QEMU boot step directly in a local session on Daniel's Windows machine in `C:\Users\z143d\Projects\qnx-vehicle-supervisor` using `C:\Users\z143d\qnx800`, with QEMU for Windows (`qemu-system-x86_64.exe`) and either:
    - a QNX 8.0 Quick Start x86_64 QEMU image (installed via QNX Software Center with Daniel's myQNX login), or
    - an x86_64 IFS image built locally via `mkifs` from `C:\Users\z143d\qnx800`.

---

## 5. Blockers & Next Steps Before Submission (Target: Dec 14; Hard Close: Dec 15, 2026 2:00 PM ET)

1. **QNX 8.0 QEMU Target Run (Blocked in Remote VM — Must Run on Local Windows Host):**
   - **Done (2026-12-12):** `supervisor.c` compiled cleanly without modification on a Windows host with QNX SDP 8.0 for both `gcc_ntox86_64` (`supervisor-qnx`, 22,600 bytes) and `gcc_ntoaarch64le` (`supervisor-qnx-aarch64`, 22,936 bytes). Full transcript captured in `QNX_BUILD_LOG.txt`.
   - **Blocked (2026-12-13):** Remote Linux agent cannot reach `C:\Users\z143d\qnx800` or the local `supervisor-qnx` binary, and downloading QNX 8.0 assets requires myQNX sign-in/license acceptance.
   - **Next (on Daniel's local Windows PC):** Boot a QNX 8.0 x86_64 QEMU target VM, transfer `supervisor-qnx`, run:
     ```bash
     ./supervisor-qnx --self-test
     ./supervisor-qnx --samples 5 --interval-ms 200 --inject-at 3 --log /tmp/anomalies.log --no-ansi
     ```
     capture verbatim guest output + exact commands + `qemu-system-x86_64 --version` + timestamp into `QNX_QEMU_RUN_LOG.txt`, and only then update the `README.md` status note.
   - Telemetry remains simulated (`sim_next_sample()` + CLI fault injection); no physical CAN bus or vehicle ECU is connected.

2. **Devpost Submission (Manual Step — Intentionally Not Performed):**
   - Submission to Devpost is intentionally left to the human participant before the Dec 14 target / Dec 15, 2026 2:00 PM ET hard close.
   - If QNX 8.0 target execution is verified before submission, consider appending a screenshot or terminal capture of `supervisor-qnx` running on QNX 8.0 to the README and Devpost entry.
