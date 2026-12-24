// OPD2404 Lid & Display Standby Power Manager v2 (pure C, <0.05% CPU)
// - Keeps hw.opd2404_dpu_deep_sleep=0 to avoid SM8650 MDSS GDSC collapse / cold-bringup reboots
//   (LCD backlight & DCS Sleep-In still turn off completely without risking SError/WDT resets).
// - Never touches hw.opd2404_dpu_mdp_khz during sleep/wake transitions.
// - On lid close or display sleep: enables GPU IFPC, drops GPU min=0/max=1, CPU/L3/DDR perf_mode=0,
//   and macOS lowpowermode=1. Restores exact awake profile on wake.
// - Debounced (2s) anti-false-wake guard while Hall sensor reports closed=1.
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/sysctl.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static volatile sig_atomic_t g_stop = 0;

static void on_signal(int sig) {
    (void)sig;
    g_stop = 1;
}

static int read_sysctl_int(const char *name, int fallback) {
    int val = fallback;
    size_t sz = sizeof(val);
    if (sysctlbyname(name, &val, &sz, NULL, 0) != 0) {
        return fallback;
    }
    return val;
}

static void write_sysctl_int(const char *name, int val) {
    (void)sysctlbyname(name, NULL, NULL, &val, sizeof(val));
}

static int read_hall_closed(void) {
    char buf[1024];
    size_t sz = sizeof(buf) - 1;
    if (sysctlbyname("hw.opd2404_sensors_status", buf, &sz, NULL, 0) != 0) {
        return 0;
    }
    buf[sz] = '\0';
    const char *p = strstr(buf, "closed=");
    if (!p) return 0;
    return (p[7] == '1') ? 1 : 0;
}

static void set_lowpowermode(int on) {
    pid_t pid = fork();
    if (pid == 0) {
        int fd = open("/dev/null", O_RDWR);
        if (fd >= 0) {
            dup2(fd, 1);
            dup2(fd, 2);
            if (fd > 2) close(fd);
        }
        execl("/usr/bin/pmset", "pmset", "-a", "lowpowermode", on ? "1" : "0", (char *)NULL);
        _exit(127);
    } else if (pid > 0) {
        int status = 0;
        (void)waitpid(pid, &status, 0);
    }
}

static void log_event(const char *msg) {
    FILE *f = fopen("/var/log/opd2404-lid-powerd.log", "a");
    if (!f) return;
    time_t now = time(NULL);
    struct tm tm_now;
    localtime_r(&now, &tm_now);
    char ts[32];
    strftime(ts, sizeof(ts), "%Y-%m-%d %H:%M:%S", &tm_now);
    fprintf(f, "[%s] %s\n", ts, msg);
    fclose(f);
}

typedef struct {
    int ifpc_pause;
    int gpu_min;
    int gpu_max;
    int perf_mode;
    bool valid;
} AwakeProfile;

static void enter_standby(AwakeProfile *saved, int hall_closed, int disp_sleep) {
    if (!saved->valid) {
        saved->ifpc_pause = read_sysctl_int("hw.opd2404_gpu_ifpc_pause", 1);
        saved->gpu_min    = read_sysctl_int("hw.opd2404_gpu_min_level", 3);
        saved->gpu_max    = read_sysctl_int("hw.opd2404_gpu_max_level", 0);
        saved->perf_mode  = read_sysctl_int("hw.opd2404_perf_mode", 1);
        saved->valid = true;
    }

    // Keep DPU GDSC collapse disabled to prevent SError/watchdog reboot on sleep/wake.
    write_sysctl_int("hw.opd2404_dpu_deep_sleep", 0);
    // Drop GPU to IFPC-enabled + OPP 1 cap, CPU/L3/DDR to Eco (0)
    write_sysctl_int("hw.opd2404_gpu_ifpc_pause", 0);
    write_sysctl_int("hw.opd2404_gpu_min_level", 0);
    write_sysctl_int("hw.opd2404_gpu_max_level", 1);
    write_sysctl_int("hw.opd2404_perf_mode", 0);
    set_lowpowermode(1);

    char msg[192];
    snprintf(msg, sizeof(msg),
        "ENTER standby (hall=%d disp_sleep=%d) saved[ifpc=%d gmin=%d gmax=%d perf=%d]",
        hall_closed, disp_sleep,
        saved->ifpc_pause, saved->gpu_min, saved->gpu_max, saved->perf_mode);
    log_event(msg);
}

static void exit_standby(AwakeProfile *saved) {
    if (!saved->valid) return;

    write_sysctl_int("hw.opd2404_perf_mode", saved->perf_mode);
    write_sysctl_int("hw.opd2404_gpu_max_level", saved->gpu_max);
    write_sysctl_int("hw.opd2404_gpu_min_level", saved->gpu_min);
    write_sysctl_int("hw.opd2404_gpu_ifpc_pause", saved->ifpc_pause);
    set_lowpowermode(saved->perf_mode == 0 ? 1 : 0);

    char msg[192];
    snprintf(msg, sizeof(msg),
        "EXIT standby -> restored[ifpc=%d gmin=%d gmax=%d perf=%d]",
        saved->ifpc_pause, saved->gpu_min, saved->gpu_max, saved->perf_mode);
    log_event(msg);
    saved->valid = false;
}

int main(void) {
    signal(SIGTERM, on_signal);
    signal(SIGINT, on_signal);

    // Disable MDSS GDSC deep collapse immediately on startup to prevent lid-close/wake reboots.
    write_sysctl_int("hw.opd2404_dpu_deep_sleep", 0);

    FILE *chk = fopen("/var/log/opd2404-lid-powerd.log", "r");
    if (chk) {
        fseek(chk, 0, SEEK_END);
        long sz = ftell(chk);
        fclose(chk);
        if (sz > 65536) {
            FILE *tr = fopen("/var/log/opd2404-lid-powerd.log", "w");
            if (tr) fclose(tr);
        }
    }
    log_event("opd2404-lid-powerd v2 started (dpu_deep_sleep=0)");

    AwakeProfile saved = {0};
    bool in_standby = false;
    unsigned re_sleep_count = 0;
    unsigned closed_awake_ticks = 0;

    while (!g_stop) {
        int hall_closed = read_hall_closed();
        int disp_sleep = read_sysctl_int("hw.opd2404_display_sleep", 0);

        // Debounced anti-false-wake guard: only force display back to sleep if lid stays
        // physically closed while display is awake for >= 2 consecutive seconds.
        if (hall_closed == 1 && disp_sleep == 0) {
            closed_awake_ticks++;
            if (closed_awake_ticks >= 2) {
                write_sysctl_int("hw.opd2404_display_sleep", 1);
                disp_sleep = 1;
                closed_awake_ticks = 0;
                re_sleep_count++;
                char msg[128];
                snprintf(msg, sizeof(msg), "GUARD: prevented lid-closed screen wake (count=%u)", re_sleep_count);
                log_event(msg);
            }
        } else {
            closed_awake_ticks = 0;
        }

        bool want_standby = (hall_closed == 1 || disp_sleep == 1);
        if (want_standby && !in_standby) {
            enter_standby(&saved, hall_closed, disp_sleep);
            in_standby = true;
        } else if (!want_standby && in_standby) {
            exit_standby(&saved);
            in_standby = false;
        }

        sleep(1);
    }

    if (in_standby) {
        exit_standby(&saved);
    }
    log_event("opd2404-lid-powerd v2 stopped");
    return 0;
}
