/*
 * supervisor.c - QNX 8.0 Vehicle-Health Supervisor (Portable C11 / POSIX)
 *
 * Monitors simulated automotive telemetry (vehicle speed, coolant temperature,
 * 12V bus battery voltage, and OBD-II/DTC fault codes) on a deterministic
 * periodic loop using CLOCK_MONOTONIC, checks safety thresholds in real time,
 * flags anomalies, appends timestamped anomaly records to a log file, and
 * renders a live console health dashboard.
 *
 * Designed for QNX Neutrino RTOS 8.0 (qcc) and standard POSIX hosts (gcc/clang)
 * without requiring QNX-only headers for core supervision logic.
 *
 * Copyright (c) 2026 Daniel A Austin Jr (z143dk)
 * SPDX-License-Identifier: MIT
 */

#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <inttypes.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

/* ------------------------------------------------------------------------- */
/* Target identification                                                     */
/* ------------------------------------------------------------------------- */

#if defined(__QNX__) || defined(__QNXNTO__)
#define TARGET_PLATFORM_STR "QNX Neutrino RTOS (qcc)"
#elif defined(__linux__)
#define TARGET_PLATFORM_STR "Linux POSIX Host (gcc/clang)"
#else
#define TARGET_PLATFORM_STR "Portable POSIX Host"
#endif

/* ------------------------------------------------------------------------- */
/* Domain types, DTC fault flags, and safety thresholds                      */
/* ------------------------------------------------------------------------- */

typedef enum {
    SEV_OK   = 0,
    SEV_WARN = 1,
    SEV_CRIT = 2
} Severity;

/* Simulated automotive Diagnostic Trouble Codes (DTC bitmask) */
enum {
    FAULT_NONE                  = 0u,
    FAULT_P0217_COOLANT_OVER    = (1u << 0), /* Engine coolant over-temperature */
    FAULT_P0562_BATTERY_LOW     = (1u << 1), /* System voltage low              */
    FAULT_P0500_VSS_MALFUNCTION = (1u << 2), /* Vehicle speed sensor fault      */
    FAULT_U0100_CAN_ECU_TIMEOUT = (1u << 3), /* Lost comm with ECM/PCM          */
    FAULT_C0035_WHEEL_SPEED_ERR = (1u << 4)  /* Left front wheel speed sensor   */
};

/* Triggered anomaly bitmask */
enum {
    ANOM_NONE              = 0u,
    ANOM_SPEED_SENSOR_LOW  = (1u << 0),
    ANOM_SPEED_WARN        = (1u << 1),
    ANOM_SPEED_CRIT        = (1u << 2),
    ANOM_COOLANT_LOW       = (1u << 3),
    ANOM_COOLANT_WARN      = (1u << 4),
    ANOM_COOLANT_CRIT      = (1u << 5),
    ANOM_BATTERY_LOW_WARN  = (1u << 6),
    ANOM_BATTERY_LOW_CRIT  = (1u << 7),
    ANOM_BATTERY_HIGH_WARN = (1u << 8),
    ANOM_BATTERY_HIGH_CRIT = (1u << 9),
    ANOM_FAULT_CODE_ACTIVE = (1u << 10)
};

typedef struct {
    double speed_min_kmh;
    double speed_warn_kmh;
    double speed_crit_kmh;

    double coolant_min_c;
    double coolant_warn_c;
    double coolant_crit_c;

    double battery_crit_low_v;
    double battery_warn_low_v;
    double battery_warn_high_v;
    double battery_crit_high_v;
} SupervisorThresholds;

typedef struct {
    uint64_t seq;
    uint64_t mono_ms;
    double   speed_kmh;
    double   coolant_temp_c;
    double   battery_v;
    uint32_t fault_mask;
    char     source[24];
} TelemetrySample;

typedef struct {
    Severity severity;
    Severity speed_sev;
    Severity coolant_sev;
    Severity battery_sev;
    Severity fault_sev;
    uint32_t flags;
    char     reasons[256];
} AnomalyReport;

#define HISTORY_CAP 5

typedef struct {
    char entries[HISTORY_CAP][512];
    size_t count;
    size_t head;
} AnomalyRing;

typedef struct {
    uint64_t max_samples;        /* 0 = run until SIGINT/SIGTERM */
    uint32_t interval_ms;        /* Loop period in milliseconds  */
    uint32_t seed;               /* Deterministic PRNG seed      */
    const char *log_path;        /* Anomaly log destination      */
    bool     no_ansi;            /* Disable ANSI screen clearing */
    bool     self_test;          /* Run built-in unit checks     */

    /* Optional deterministic out-of-range sample injection */
    uint64_t inject_at;          /* 1-based sample seq; 0 = off  */
    double   inject_speed;
    double   inject_coolant;
    double   inject_battery;
    uint32_t inject_faults;
} SupervisorConfig;

/* ------------------------------------------------------------------------- */
/* Signal handling                                                           */
/* ------------------------------------------------------------------------- */

static volatile sig_atomic_t g_stop_requested = 0;

static void handle_signal(int sig) {
    (void)sig;
    g_stop_requested = 1;
}

static void install_signal_handlers(void) {
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = handle_signal;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;
    (void)sigaction(SIGINT, &sa, NULL);
    (void)sigaction(SIGTERM, &sa, NULL);
}

/* ------------------------------------------------------------------------- */
/* Time helpers (POSIX CLOCK_MONOTONIC / CLOCK_REALTIME)                     */
/* ------------------------------------------------------------------------- */

static uint64_t timespec_to_ms(const struct timespec *ts) {
    return (uint64_t)ts->tv_sec * 1000ULL + (uint64_t)(ts->tv_nsec / 1000000L);
}

static struct timespec timespec_add_ms(struct timespec ts, uint32_t ms) {
    ts.tv_sec += (time_t)(ms / 1000u);
    ts.tv_nsec += (long)(ms % 1000u) * 1000000L;
    if (ts.tv_nsec >= 1000000000L) {
        ts.tv_sec += 1;
        ts.tv_nsec -= 1000000000L;
    }
    return ts;
}

/* Returns >0 if a > b, <0 if a < b, 0 if equal. */
static int timespec_cmp(const struct timespec *a, const struct timespec *b) {
    if (a->tv_sec != b->tv_sec) {
        return (a->tv_sec > b->tv_sec) ? 1 : -1;
    }
    if (a->tv_nsec != b->tv_nsec) {
        return (a->tv_nsec > b->tv_nsec) ? 1 : -1;
    }
    return 0;
}

static struct timespec timespec_diff(const struct timespec *end, const struct timespec *start) {
    struct timespec d;
    d.tv_sec = end->tv_sec - start->tv_sec;
    d.tv_nsec = end->tv_nsec - start->tv_nsec;
    if (d.tv_nsec < 0) {
        d.tv_sec -= 1;
        d.tv_nsec += 1000000000L;
    }
    return d;
}

static void format_utc_timestamp(char *buf, size_t buf_len) {
    struct timespec ts;
    if (clock_gettime(CLOCK_REALTIME, &ts) != 0) {
        snprintf(buf, buf_len, "1970-01-01T00:00:00.000Z");
        return;
    }
    struct tm tm_utc;
    if (gmtime_r(&ts.tv_sec, &tm_utc) == NULL) {
        snprintf(buf, buf_len, "1970-01-01T00:00:00.000Z");
        return;
    }
    char date_part[32];
    if (strftime(date_part, sizeof(date_part), "%Y-%m-%dT%H:%M:%S", &tm_utc) == 0) {
        snprintf(buf, buf_len, "1970-01-01T00:00:00.000Z");
        return;
    }
    long raw_ms = ts.tv_nsec / 1000000L;
    unsigned int ms = (raw_ms >= 0 && raw_ms < 1000L) ? (unsigned int)raw_ms : 0u;
    snprintf(buf, buf_len, "%s.%03uZ", date_part, ms);
}

/* ------------------------------------------------------------------------- */
/* Formatting helpers                                                        */
/* ------------------------------------------------------------------------- */

static const char *severity_str(Severity s) {
    switch (s) {
        case SEV_OK:   return "OK";
        case SEV_WARN: return "WARN";
        case SEV_CRIT: return "CRIT";
        default:       return "UNKNOWN";
    }
}

static void append_token(char *buf, size_t buf_len, const char *sep, const char *tok) {
    size_t cur = strlen(buf);
    if (cur >= buf_len - 1) {
        return;
    }
    if (cur > 0) {
        (void)snprintf(buf + cur, buf_len - cur, "%s%s", sep, tok);
    } else {
        (void)snprintf(buf, buf_len, "%s", tok);
    }
}

static void format_fault_codes(uint32_t mask, char *buf, size_t buf_len) {
    buf[0] = '\0';
    if (mask == FAULT_NONE) {
        snprintf(buf, buf_len, "NONE");
        return;
    }
    if (mask & FAULT_P0217_COOLANT_OVER)    append_token(buf, buf_len, ",", "P0217(COOLANT_OVERTEMP)");
    if (mask & FAULT_P0562_BATTERY_LOW)     append_token(buf, buf_len, ",", "P0562(BATTERY_LOW)");
    if (mask & FAULT_P0500_VSS_MALFUNCTION) append_token(buf, buf_len, ",", "P0500(VSS_FAULT)");
    if (mask & FAULT_U0100_CAN_ECU_TIMEOUT) append_token(buf, buf_len, ",", "U0100(ECU_CAN_TIMEOUT)");
    if (mask & FAULT_C0035_WHEEL_SPEED_ERR) append_token(buf, buf_len, ",", "C0035(WHEEL_SPEED_ERR)");

    uint32_t known = FAULT_P0217_COOLANT_OVER | FAULT_P0562_BATTERY_LOW |
                     FAULT_P0500_VSS_MALFUNCTION | FAULT_U0100_CAN_ECU_TIMEOUT |
                     FAULT_C0035_WHEEL_SPEED_ERR;
    uint32_t unknown = mask & ~known;
    if (unknown != 0u) {
        char extra[32];
        snprintf(extra, sizeof(extra), "DTC_RAW(0x%02" PRIX32 ")", unknown);
        append_token(buf, buf_len, ",", extra);
    }
}

static void ring_push(AnomalyRing *ring, const char *line) {
    snprintf(ring->entries[ring->head], sizeof(ring->entries[0]), "%s", line);
    ring->head = (ring->head + 1) % HISTORY_CAP;
    if (ring->count < HISTORY_CAP) {
        ring->count++;
    }
}

/* ------------------------------------------------------------------------- */
/* Default thresholds & real-time threshold evaluator                        */
/* ------------------------------------------------------------------------- */

static SupervisorThresholds default_thresholds(void) {
    SupervisorThresholds t;
    t.speed_min_kmh       = 0.0;
    t.speed_warn_kmh      = 130.0;
    t.speed_crit_kmh      = 160.0;
    t.coolant_min_c       = -40.0;
    t.coolant_warn_c      = 105.0;
    t.coolant_crit_c      = 115.0;
    t.battery_crit_low_v  = 11.0;
    t.battery_warn_low_v  = 11.8;
    t.battery_warn_high_v = 14.8;
    t.battery_crit_high_v = 15.5;
    return t;
}

static Severity max_sev(Severity a, Severity b) {
    return (a >= b) ? a : b;
}

static void evaluate_sample(const TelemetrySample *s,
                            const SupervisorThresholds *th,
                            AnomalyReport *out) {
    memset(out, 0, sizeof(*out));
    out->severity    = SEV_OK;
    out->speed_sev   = SEV_OK;
    out->coolant_sev = SEV_OK;
    out->battery_sev = SEV_OK;
    out->fault_sev   = SEV_OK;
    out->flags       = ANOM_NONE;
    out->reasons[0]  = '\0';

    /* 1. Vehicle speed check */
    if (s->speed_kmh < th->speed_min_kmh) {
        out->speed_sev = SEV_CRIT;
        out->flags |= ANOM_SPEED_SENSOR_LOW;
        append_token(out->reasons, sizeof(out->reasons), "; ", "SPEED_SENSOR_NEGATIVE");
    } else if (s->speed_kmh >= th->speed_crit_kmh) {
        out->speed_sev = SEV_CRIT;
        out->flags |= ANOM_SPEED_CRIT;
        append_token(out->reasons, sizeof(out->reasons), "; ", "OVERSPEED_CRIT");
    } else if (s->speed_kmh >= th->speed_warn_kmh) {
        out->speed_sev = SEV_WARN;
        out->flags |= ANOM_SPEED_WARN;
        append_token(out->reasons, sizeof(out->reasons), "; ", "OVERSPEED_WARN");
    }

    /* 2. Engine coolant temperature check */
    if (s->coolant_temp_c < th->coolant_min_c) {
        out->coolant_sev = SEV_CRIT;
        out->flags |= ANOM_COOLANT_LOW;
        append_token(out->reasons, sizeof(out->reasons), "; ", "COOLANT_SENSOR_LOW");
    } else if (s->coolant_temp_c >= th->coolant_crit_c) {
        out->coolant_sev = SEV_CRIT;
        out->flags |= ANOM_COOLANT_CRIT;
        append_token(out->reasons, sizeof(out->reasons), "; ", "COOLANT_OVERTEMP_CRIT");
    } else if (s->coolant_temp_c >= th->coolant_warn_c) {
        out->coolant_sev = SEV_WARN;
        out->flags |= ANOM_COOLANT_WARN;
        append_token(out->reasons, sizeof(out->reasons), "; ", "COOLANT_OVERTEMP_WARN");
    }

    /* 3. 12V battery / charging bus voltage check */
    if (s->battery_v <= th->battery_crit_low_v) {
        out->battery_sev = SEV_CRIT;
        out->flags |= ANOM_BATTERY_LOW_CRIT;
        append_token(out->reasons, sizeof(out->reasons), "; ", "BATTERY_UNDERVOLT_CRIT");
    } else if (s->battery_v < th->battery_warn_low_v) {
        out->battery_sev = SEV_WARN;
        out->flags |= ANOM_BATTERY_LOW_WARN;
        append_token(out->reasons, sizeof(out->reasons), "; ", "BATTERY_UNDERVOLT_WARN");
    } else if (s->battery_v >= th->battery_crit_high_v) {
        out->battery_sev = SEV_CRIT;
        out->flags |= ANOM_BATTERY_HIGH_CRIT;
        append_token(out->reasons, sizeof(out->reasons), "; ", "BATTERY_OVERVOLT_CRIT");
    } else if (s->battery_v > th->battery_warn_high_v) {
        out->battery_sev = SEV_WARN;
        out->flags |= ANOM_BATTERY_HIGH_WARN;
        append_token(out->reasons, sizeof(out->reasons), "; ", "BATTERY_OVERVOLT_WARN");
    }

    /* 4. Active ECU / OBD-II DTC fault codes */
    if (s->fault_mask != FAULT_NONE) {
        out->flags |= ANOM_FAULT_CODE_ACTIVE;
        /* CAN timeout or coolant overtemp DTC escalates to CRITICAL */
        if (s->fault_mask & (FAULT_P0217_COOLANT_OVER | FAULT_U0100_CAN_ECU_TIMEOUT)) {
            out->fault_sev = SEV_CRIT;
        } else {
            out->fault_sev = SEV_WARN;
        }
        append_token(out->reasons, sizeof(out->reasons), "; ", "ACTIVE_DTC_FAULT");
    }

    out->severity = max_sev(max_sev(out->speed_sev, out->coolant_sev),
                            max_sev(out->battery_sev, out->fault_sev));
    if (out->severity == SEV_OK) {
        snprintf(out->reasons, sizeof(out->reasons), "NONE");
    }
}

/* ------------------------------------------------------------------------- */
/* Built-in deterministic simulated telemetry generator                      */
/* ------------------------------------------------------------------------- */

typedef struct {
    uint32_t rng_state;
    double   speed_kmh;
    double   coolant_temp_c;
    double   battery_v;
} SimGenerator;

static uint32_t xorshift32(uint32_t *state) {
    uint32_t x = *state;
    if (x == 0u) {
        x = 0x9E3779B9u;
    }
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *state = x;
    return x;
}

/* Uniform pseudo-random value in [-1.0, +1.0] */
static double rng_unit_signed(uint32_t *state) {
    uint32_t r = xorshift32(state) & 0xFFFFu;
    return ((double)r / 32767.5) - 1.0;
}

static void sim_init(SimGenerator *gen, uint32_t seed) {
    gen->rng_state      = (seed == 0u) ? 42u : seed;
    gen->speed_kmh      = 42.0;
    gen->coolant_temp_c = 84.0;
    gen->battery_v      = 13.85;
}

static void sim_next_sample(SimGenerator *gen,
                            uint64_t seq,
                            uint64_t mono_ms,
                            const SupervisorConfig *cfg,
                            TelemetrySample *out) {
    out->seq     = seq;
    out->mono_ms = mono_ms;

    if (cfg->inject_at > 0 && seq == cfg->inject_at) {
        out->speed_kmh      = cfg->inject_speed;
        out->coolant_temp_c = cfg->inject_coolant;
        out->battery_v      = cfg->inject_battery;
        out->fault_mask     = cfg->inject_faults;
        snprintf(out->source, sizeof(out->source), "SIM_INJECTED");
        return;
    }

    /* Smooth nominal highway/urban driving envelope */
    double phase = (double)(seq % 20ULL);
    double target_speed = (phase < 10.0) ? (55.0 + phase * 4.5) : (100.0 - (phase - 10.0) * 4.0);
    gen->speed_kmh += (target_speed - gen->speed_kmh) * 0.35 + rng_unit_signed(&gen->rng_state) * 1.8;
    if (gen->speed_kmh < 0.0) {
        gen->speed_kmh = 0.0;
    }

    double target_coolant = 89.5 + (gen->speed_kmh * 0.04);
    gen->coolant_temp_c += (target_coolant - gen->coolant_temp_c) * 0.25 + rng_unit_signed(&gen->rng_state) * 0.6;

    double target_batt = 13.90;
    gen->battery_v += (target_batt - gen->battery_v) * 0.30 + rng_unit_signed(&gen->rng_state) * 0.08;

    out->speed_kmh      = gen->speed_kmh;
    out->coolant_temp_c = gen->coolant_temp_c;
    out->battery_v      = gen->battery_v;
    out->fault_mask     = FAULT_NONE;
    snprintf(out->source, sizeof(out->source), "SIM_GEN");
}

/* ------------------------------------------------------------------------- */
/* Anomaly logger (append + immediate flush)                                 */
/* ------------------------------------------------------------------------- */

static int log_anomaly(FILE *log_fp,
                       const char *utc_ts,
                       const TelemetrySample *s,
                       const AnomalyReport *rep,
                       char *formatted_out,
                       size_t formatted_len) {
    char dtc_buf[128];
    format_fault_codes(s->fault_mask, dtc_buf, sizeof(dtc_buf));

    int n = snprintf(formatted_out, formatted_len,
                     "%s | mono_ms=%" PRIu64 " | seq=%" PRIu64 " | sev=%s | src=%s | "
                     "speed=%.1fkm/h | coolant=%.1fC | batt=%.2fV | dtc=%s | reasons=%s",
                     utc_ts,
                     s->mono_ms,
                     s->seq,
                     severity_str(rep->severity),
                     s->source,
                     s->speed_kmh,
                     s->coolant_temp_c,
                     s->battery_v,
                     dtc_buf,
                     rep->reasons);
    if (n < 0) {
        return -1;
    }

    if (log_fp != NULL) {
        if (fprintf(log_fp, "%s\n", formatted_out) < 0) {
            return -1;
        }
        if (fflush(log_fp) != 0) {
            return -1;
        }
    }
    return 0;
}

/* ------------------------------------------------------------------------- */
/* Live console dashboard renderer                                           */
/* ------------------------------------------------------------------------- */

static void render_dashboard(const SupervisorConfig *cfg,
                             const SupervisorThresholds *th,
                             const TelemetrySample *s,
                             const AnomalyReport *rep,
                             const char *utc_ts,
                             uint64_t total_anomalies,
                             uint64_t deadline_overruns,
                             const AnomalyRing *ring,
                             bool use_ansi) {
    char dtc_buf[128];
    format_fault_codes(s->fault_mask, dtc_buf, sizeof(dtc_buf));

    if (use_ansi) {
        fputs("\033[2J\033[H", stdout);
    }

    printf("================================================================================\n");
    printf(" QNX 8.0 VEHICLE-HEALTH SUPERVISOR  [SIMULATED TELEMETRY]\n");
    printf("================================================================================\n");
    printf(" Target   : %-34s  UTC   : %s\n", TARGET_PLATFORM_STR, utc_ts);
    printf(" Cycle    : #%-6" PRIu64 " (period=%ums, mono=%" PRIu64 "ms)  Source: %s\n",
           s->seq, cfg->interval_ms, s->mono_ms, s->source);
    printf(" Counters : anomalies=%" PRIu64 "  deadline_overruns=%" PRIu64 "  log=%s\n",
           total_anomalies, deadline_overruns, cfg->log_path);
    printf("--------------------------------------------------------------------------------\n");
    printf(" %-20s | %-14s | %-24s | %-8s\n", "TELEMETRY SIGNAL", "CURRENT", "NOMINAL RANGE", "STATUS");
    printf("----------------------+----------------+--------------------------+-------------\n");
    printf(" %-20s | %9.1f km/h | %5.1f .. %5.1f km/h      | [%-4s]\n",
           "Vehicle Speed", s->speed_kmh, th->speed_min_kmh, th->speed_warn_kmh,
           severity_str(rep->speed_sev));
    printf(" %-20s | %10.1f C   | %5.1f .. %5.1f C         | [%-4s]\n",
           "Coolant Temp", s->coolant_temp_c, th->coolant_min_c, th->coolant_warn_c,
           severity_str(rep->coolant_sev));
    printf(" %-20s | %10.2f V   | %5.2f .. %5.2f V         | [%-4s]\n",
           "Battery Voltage", s->battery_v, th->battery_warn_low_v, th->battery_warn_high_v,
           severity_str(rep->battery_sev));
    printf(" %-20s | 0x%04" PRIX32 "         | 0x0000 (NONE)            | [%-4s]\n",
           "Fault Code Mask", s->fault_mask, severity_str(rep->fault_sev));
    printf("--------------------------------------------------------------------------------\n");
    printf(" Active DTCs : %s\n", dtc_buf);

    if (rep->severity == SEV_OK) {
        printf(" Health      : [ NOMINAL ] All supervised channels within thresholds.\n");
    } else if (rep->severity == SEV_WARN) {
        printf(" Health      : [ WARNING ] ANOMALY FLAGGED -> %s\n", rep->reasons);
    } else {
        printf(" Health      : [ CRITICAL ANOMALY ] ALERT -> %s\n", rep->reasons);
    }

    printf("--------------------------------------------------------------------------------\n");
    printf(" Recent Anomaly Log Entries (last %zu of %" PRIu64 "):\n", ring->count, total_anomalies);
    if (ring->count == 0) {
        printf("   (none)\n");
    } else {
        size_t start = (ring->count == HISTORY_CAP) ? ring->head : 0;
        for (size_t i = 0; i < ring->count; ++i) {
            size_t idx = (start + i) % HISTORY_CAP;
            printf("   * %s\n", ring->entries[idx]);
        }
    }
    printf("================================================================================\n\n");
    fflush(stdout);
}

/* ------------------------------------------------------------------------- */
/* Built-in self-test                                                        */
/* ------------------------------------------------------------------------- */

static int run_self_test(void) {
    SupervisorThresholds th = default_thresholds();
    TelemetrySample s;
    AnomalyReport rep;

    /* Case 1: Nominal sample */
    memset(&s, 0, sizeof(s));
    s.seq = 1;
    s.mono_ms = 100;
    s.speed_kmh = 88.0;
    s.coolant_temp_c = 91.5;
    s.battery_v = 13.9;
    s.fault_mask = FAULT_NONE;
    snprintf(s.source, sizeof(s.source), "TEST");

    evaluate_sample(&s, &th, &rep);
    if (rep.severity != SEV_OK || rep.flags != ANOM_NONE) {
        fprintf(stderr, "SELF-TEST FAIL: nominal sample flagged (sev=%d flags=0x%x)\n",
                (int)rep.severity, rep.flags);
        return 1;
    }

    /* Case 2: Warning sample (coolant warm + mild overspeed) */
    s.speed_kmh = 135.0;
    s.coolant_temp_c = 108.0;
    s.battery_v = 13.8;
    s.fault_mask = FAULT_NONE;
    evaluate_sample(&s, &th, &rep);
    if (rep.severity != SEV_WARN ||
        !(rep.flags & ANOM_SPEED_WARN) ||
        !(rep.flags & ANOM_COOLANT_WARN)) {
        fprintf(stderr, "SELF-TEST FAIL: warning sample misclassified\n");
        return 1;
    }

    /* Case 3: Critical multi-channel anomaly + active DTCs */
    s.speed_kmh = 172.5;
    s.coolant_temp_c = 121.4;
    s.battery_v = 10.6;
    s.fault_mask = FAULT_P0217_COOLANT_OVER | FAULT_P0562_BATTERY_LOW;
    evaluate_sample(&s, &th, &rep);
    if (rep.severity != SEV_CRIT ||
        !(rep.flags & ANOM_SPEED_CRIT) ||
        !(rep.flags & ANOM_COOLANT_CRIT) ||
        !(rep.flags & ANOM_BATTERY_LOW_CRIT) ||
        !(rep.flags & ANOM_FAULT_CODE_ACTIVE)) {
        fprintf(stderr, "SELF-TEST FAIL: critical sample misclassified\n");
        return 1;
    }

    /* Case 4: Log formatting check */
    char line[512];
    if (log_anomaly(NULL, "2026-12-12T00:00:00.000Z", &s, &rep, line, sizeof(line)) != 0 ||
        strstr(line, "COOLANT_OVERTEMP_CRIT") == NULL ||
        strstr(line, "P0217") == NULL) {
        fprintf(stderr, "SELF-TEST FAIL: anomaly log formatting check failed\n");
        return 1;
    }

    printf("SELF-TEST PASS: all 4 threshold/DTC/logging checks succeeded (%s).\n",
           TARGET_PLATFORM_STR);
    return 0;
}

/* ------------------------------------------------------------------------- */
/* CLI argument parsing                                                      */
/* ------------------------------------------------------------------------- */

static void print_usage(const char *prog) {
    printf("Usage: %s [options]\n\n"
           "QNX 8.0 Vehicle-Health Supervisor (Simulated Telemetry)\n\n"
           "Options:\n"
           "  -n, --samples <N>        Number of cycles to execute (0 = continuous, default: 0)\n"
           "  -i, --interval-ms <MS>   Supervision loop period in ms (default: 500)\n"
           "  -l, --log <PATH>         Anomaly log file path (default: anomalies.log)\n"
           "  -s, --seed <SEED>        PRNG seed for telemetry generator (default: 42)\n"
           "  --inject-at <SEQ>        Inject out-of-range sample at 1-based cycle SEQ\n"
           "  --inject <S,T,V,DTC_HEX> Override injected values: speed_kmh,coolant_c,batt_v,fault_hex\n"
           "                           (default injection: 172.5,121.4,10.6,0x03)\n"
           "  --no-ansi                Disable ANSI screen clear (clean log/pipe output)\n"
           "  --self-test              Run built-in unit checks and exit\n"
           "  -h, --help               Show this help message\n",
           prog);
}

static int parse_inject_spec(const char *spec, SupervisorConfig *cfg) {
    double spd = 0.0, cool = 0.0, batt = 0.0;
    unsigned int dtc = 0u;
    if (sscanf(spec, "%lf,%lf,%lf,%x", &spd, &cool, &batt, &dtc) != 4) {
        return -1;
    }
    cfg->inject_speed   = spd;
    cfg->inject_coolant = cool;
    cfg->inject_battery = batt;
    cfg->inject_faults  = (uint32_t)dtc;
    return 0;
}

static int parse_args(int argc, char **argv, SupervisorConfig *cfg) {
    cfg->max_samples    = 0;
    cfg->interval_ms    = 500;
    cfg->seed           = 42;
    cfg->log_path       = "anomalies.log";
    cfg->no_ansi        = false;
    cfg->self_test      = false;
    cfg->inject_at      = 0;
    cfg->inject_speed   = 172.5;
    cfg->inject_coolant = 121.4;
    cfg->inject_battery = 10.6;
    cfg->inject_faults  = FAULT_P0217_COOLANT_OVER | FAULT_P0562_BATTERY_LOW;

    bool inject_values_set = false;

    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            print_usage(argv[0]);
            return 1;
        } else if ((strcmp(argv[i], "-n") == 0 || strcmp(argv[i], "--samples") == 0) && i + 1 < argc) {
            cfg->max_samples = strtoull(argv[++i], NULL, 10);
        } else if ((strcmp(argv[i], "-i") == 0 || strcmp(argv[i], "--interval-ms") == 0) && i + 1 < argc) {
            unsigned long v = strtoul(argv[++i], NULL, 10);
            if (v == 0 || v > 60000) {
                fprintf(stderr, "Error: interval-ms must be between 1 and 60000.\n");
                return -1;
            }
            cfg->interval_ms = (uint32_t)v;
        } else if ((strcmp(argv[i], "-l") == 0 || strcmp(argv[i], "--log") == 0) && i + 1 < argc) {
            cfg->log_path = argv[++i];
        } else if ((strcmp(argv[i], "-s") == 0 || strcmp(argv[i], "--seed") == 0) && i + 1 < argc) {
            cfg->seed = (uint32_t)strtoul(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--inject-at") == 0 && i + 1 < argc) {
            cfg->inject_at = strtoull(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--inject") == 0 && i + 1 < argc) {
            if (parse_inject_spec(argv[++i], cfg) != 0) {
                fprintf(stderr, "Error: --inject expects speed,coolant,battery,fault_hex (e.g. 172.5,121.4,10.6,0x03)\n");
                return -1;
            }
            inject_values_set = true;
        } else if (strcmp(argv[i], "--no-ansi") == 0) {
            cfg->no_ansi = true;
        } else if (strcmp(argv[i], "--self-test") == 0) {
            cfg->self_test = true;
        } else {
            fprintf(stderr, "Error: unknown or incomplete option '%s'. Use --help.\n", argv[i]);
            return -1;
        }
    }

    if (inject_values_set && cfg->inject_at == 0) {
        cfg->inject_at = 4;
    }
    return 0;
}

/* ------------------------------------------------------------------------- */
/* Main real-time supervision loop                                           */
/* ------------------------------------------------------------------------- */

int main(int argc, char **argv) {
    SupervisorConfig cfg;
    int parse_rc = parse_args(argc, argv, &cfg);
    if (parse_rc > 0) {
        return 0;
    }
    if (parse_rc < 0) {
        return 2;
    }

    if (cfg.self_test) {
        return run_self_test();
    }

    install_signal_handlers();

    FILE *log_fp = fopen(cfg.log_path, "a");
    if (log_fp == NULL) {
        fprintf(stderr, "Error: failed to open anomaly log '%s': %s\n",
                cfg.log_path, strerror(errno));
        return 1;
    }

    SupervisorThresholds thresholds = default_thresholds();
    SimGenerator gen;
    sim_init(&gen, cfg.seed);

    AnomalyRing ring;
    memset(&ring, 0, sizeof(ring));

    bool use_ansi = (!cfg.no_ansi) && (isatty(STDOUT_FILENO) == 1);

    struct timespec start_ts;
    if (clock_gettime(CLOCK_MONOTONIC, &start_ts) != 0) {
        fprintf(stderr, "Error: clock_gettime(CLOCK_MONOTONIC) failed: %s\n", strerror(errno));
        fclose(log_fp);
        return 1;
    }
    struct timespec next_deadline = start_ts;

    uint64_t seq = 0;
    uint64_t total_anomalies = 0;
    uint64_t deadline_overruns = 0;

    while (!g_stop_requested) {
        if (cfg.max_samples > 0 && seq >= cfg.max_samples) {
            break;
        }
        seq++;

        struct timespec now_ts;
        (void)clock_gettime(CLOCK_MONOTONIC, &now_ts);
        struct timespec elapsed = timespec_diff(&now_ts, &start_ts);
        uint64_t mono_ms = timespec_to_ms(&elapsed);

        TelemetrySample sample;
        sim_next_sample(&gen, seq, mono_ms, &cfg, &sample);

        AnomalyReport report;
        evaluate_sample(&sample, &thresholds, &report);

        char utc_ts[64];
        format_utc_timestamp(utc_ts, sizeof(utc_ts));

        if (report.severity != SEV_OK) {
            total_anomalies++;
            char log_line[512];
            if (log_anomaly(log_fp, utc_ts, &sample, &report, log_line, sizeof(log_line)) == 0) {
                ring_push(&ring, log_line);
            }
        }

        render_dashboard(&cfg, &thresholds, &sample, &report, utc_ts,
                         total_anomalies, deadline_overruns, &ring, use_ansi);

        if (cfg.max_samples > 0 && seq >= cfg.max_samples) {
            break;
        }

        /* Schedule next periodic cycle against monotonic clock to prevent drift */
        next_deadline = timespec_add_ms(next_deadline, cfg.interval_ms);
        struct timespec after_ts;
        (void)clock_gettime(CLOCK_MONOTONIC, &after_ts);

        if (timespec_cmp(&after_ts, &next_deadline) >= 0) {
            deadline_overruns++;
            next_deadline = after_ts;
        } else {
            struct timespec rem = timespec_diff(&next_deadline, &after_ts);
            while (nanosleep(&rem, &rem) == -1 && errno == EINTR) {
                if (g_stop_requested) {
                    break;
                }
            }
        }
    }

    fclose(log_fp);

    printf("Supervisor stopped cleanly after %" PRIu64 " cycles "
           "(anomalies=%" PRIu64 ", deadline_overruns=%" PRIu64 ", log=%s).\n",
           seq, total_anomalies, deadline_overruns, cfg.log_path);
    return 0;
}
