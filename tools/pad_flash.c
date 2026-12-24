/*
 * pad-flash — Pure-C zero-touch macOS <-> Fastboot deployment tool for OPD2404.
 * Safety invariants enforced in code:
 *   - Hardcoded target serial: aa11af9d
 *   - Verifies Android sparse magic (0xED26FF3A)
 *   - Verifies fastboot getvar current-slot == b before flashing
 *   - ONLY flashes unixnu-boot (NEVER touches *_a, NEVER runs --set-active)
 */
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define PAD_SERIAL "aa11af9d"
#define PAD_SSH    "kfcheems@100.100.51.83"

static double now_sec(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

static int run_capture(const char *cmd, char *out, size_t out_sz) {
    if (out && out_sz) out[0] = '\0';
    FILE *fp = popen(cmd, "r");
    if (!fp) return -1;
    size_t used = 0;
    while (out && used + 1 < out_sz) {
        size_t n = fread(out + used, 1, out_sz - 1 - used, fp);
        if (n == 0) break;
        used += n;
    }
    if (out && out_sz) out[used] = '\0';
    int st = pclose(fp);
    return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static int is_in_fastboot(void) {
    char buf[1024];
    if (run_capture("fastboot devices 2>/dev/null", buf, sizeof(buf)) != 0) return 0;
    return strstr(buf, PAD_SERIAL) != NULL && strstr(buf, "fastboot") != NULL;
}

static int is_ssh_online(void) {
    char buf[256];
    int rc = run_capture("ssh -o BatchMode=yes -o ConnectTimeout=5 -o ServerAliveInterval=2 -o ServerAliveCountMax=2 " PAD_SSH " 'echo OK' 2>/dev/null", buf, sizeof(buf));
    return rc == 0 && strstr(buf, "OK") != NULL;
}

static int verify_simg(const char *path) {
    struct stat st;
    if (stat(path, &st) != 0 || !S_ISREG(st.st_mode)) {
        fprintf(stderr, "[ERROR] File not found: %s\n", path);
        return 1;
    }
    int fd = open(path, O_RDONLY);
    if (fd < 0) {
        fprintf(stderr, "[ERROR] Cannot open %s: %s\n", path, strerror(errno));
        return 1;
    }
    uint32_t magic = 0;
    ssize_t n = read(fd, &magic, sizeof(magic));
    close(fd);
    if (n != 4 || magic != 0xed26ff3au) {
        fprintf(stderr, "[ERROR] Not an Android sparse image (magic=0x%08x, expected 0xed26ff3a)\n", magic);
        return 1;
    }
    printf("[preflight] %s (%.1f MiB, sparse magic OK)\n", path, (double)st.st_size / (1024.0 * 1024.0));
    char cmd[1024], sha[512];
    snprintf(cmd, sizeof(cmd), "sha256sum '%s'", path);
    if (run_capture(cmd, sha, sizeof(sha)) == 0) {
        printf("[preflight] sha256: %s", sha);
    }
    return 0;
}

static int enter_fastboot(int warm, int timeout_s) {
    if (is_in_fastboot()) {
        printf("[fastboot] %s already in Fastboot mode.\n", PAD_SERIAL);
        return 0;
    }
    printf("[fastboot] Requesting macOS (%s) -> Fastboot%s...\n", PAD_SSH, warm ? " (warm)" : "");
    char cmd[512], out[1024];
    snprintf(cmd, sizeof(cmd),
        "ssh -o BatchMode=yes -o ConnectTimeout=5 -o ServerAliveInterval=2 -o ServerAliveCountMax=2 " PAD_SSH
        " \"sudo /usr/local/bin/pad-reboot arm %s && sync && nohup sh -c 'sleep 0.3; sudo /sbin/reboot' </dev/null >/dev/null 2>&1 &\" 2>&1",
        warm ? "fastboot-warm" : "fastboot");
    int rc = run_capture(cmd, out, sizeof(out));
    if (out[0]) printf("%s", out);
    if (rc != 0 && strstr(out, "closed by remote host") == NULL && strstr(out, "syncing filesystems") == NULL) {
        fprintf(stderr, "[ERROR] Failed to trigger pad-reboot (rc=%d).\n", rc);
        return 1;
    }

    double t0 = now_sec();
    printf("[fastboot] Waiting for USB fastboot device %s (timeout %ds)...\n", PAD_SERIAL, timeout_s);
    fflush(stdout);
    while (now_sec() - t0 < (double)timeout_s) {
        if (is_in_fastboot()) {
            printf("[fastboot] %s enumerated in Fastboot in %.1fs!\n", PAD_SERIAL, now_sec() - t0);
            return 0;
        }
        usleep(500000);
    }
    fprintf(stderr, "[ERROR] Timed out after %ds waiting for %s in Fastboot.\n", timeout_s, PAD_SERIAL);
    return 1;
}

static int verify_slot_b(void) {
    char buf[512];
    int rc = run_capture("fastboot -s " PAD_SERIAL " getvar current-slot 2>&1", buf, sizeof(buf));
    if (rc != 0) {
        fprintf(stderr, "[ERROR] fastboot getvar current-slot failed:\n%s\n", buf);
        return 1;
    }
    if (strstr(buf, "current-slot: b") == NULL) {
        fprintf(stderr, "[ABORT] Safety lock: active slot is NOT b!\n%s\nRefusing to flash.\n", buf);
        return 1;
    }
    printf("[safety] Verified current-slot: b (Slot A untouched)\n");
    return 0;
}

static int wait_for_macos_and_verify(int timeout_s) {
    double t0 = now_sec();
    printf("[boot] Waiting for macOS SSH (%s) up to %ds...\n", PAD_SSH, timeout_s);
    fflush(stdout);
    while (now_sec() - t0 < (double)timeout_s) {
        if (is_ssh_online()) {
            printf("[boot] macOS online in %.1fs!\n", now_sec() - t0);
            char out[4096];
            run_capture(
                "ssh -o BatchMode=yes -o ConnectTimeout=5 " PAD_SSH
                " 'uname -v; pgrep -x WindowServer >/dev/null && echo WindowServer=OK || echo WindowServer=DOWN; "
                "sysctl -n hw.opd2404_reboot_status hw.opd2404_charger_status 2>/dev/null' 2>&1",
                out, sizeof(out));
            printf("=== Live Health Check ===\n%s", out);
            return 0;
        }
        sleep(2);
    }
    fprintf(stderr, "[WARN] Timed out after %ds waiting for macOS SSH.\n", timeout_s);
    return 1;
}

static int cmd_status(void) {
    int fb = is_in_fastboot();
    int ssh = is_ssh_online();
    printf("device: %s | fastboot=%s | macos_ssh=%s\n",
        PAD_SERIAL, fb ? "ONLINE" : "offline", ssh ? "ONLINE" : "offline");
    if (ssh) {
        char out[2048];
        run_capture("ssh -o BatchMode=yes -o ConnectTimeout=5 -o ServerAliveInterval=2 -o ServerAliveCountMax=2 " PAD_SSH
                    " 'sysctl hw.opd2404_reboot_status hw.opd2404_reboot_mode 2>/dev/null' 2>&1",
                    out, sizeof(out));
        printf("%s", out);
    }
    return 0;
}

static void usage(const char *prog) {
    fprintf(stderr,
        "Usage: %s <command>\n"
        "  status                    Check Fastboot USB & macOS SSH status\n"
        "  fastboot [--warm]         Reboot macOS directly into Fastboot\n"
        "  flash <file.simg> [--warm] Auto-enter Fastboot -> verify slot b -> flash unixnu-boot -> reboot -> health check\n",
        prog);
}

int main(int argc, char **argv) {
    if (argc < 2) { usage(argv[0]); return 2; }
    if (strcmp(argv[1], "status") == 0) return cmd_status();

    int warm = 0;
    for (int i = 2; i < argc; ++i) {
        if (strcmp(argv[i], "--warm") == 0) warm = 1;
    }

    if (strcmp(argv[1], "fastboot") == 0) {
        return enter_fastboot(warm, 45);
    }
    if (strcmp(argv[1], "flash") == 0) {
        if (argc < 3) { usage(argv[0]); return 2; }
        const char *simg = argv[2];
        if (verify_simg(simg) != 0) return 1;
        if (enter_fastboot(warm, 45) != 0) return 1;
        if (verify_slot_b() != 0) return 1;

        char cmd[1024];
        snprintf(cmd, sizeof(cmd), "fastboot -s " PAD_SERIAL " -S 256M flash unixnu-boot '%s'", simg);
        printf("[flash] %s\n", cmd);
        fflush(stdout);
        int rc = system(cmd);
        if (!WIFEXITED(rc) || WEXITSTATUS(rc) != 0) {
            fprintf(stderr, "[ERROR] fastboot flash failed!\n");
            return 1;
        }
        printf("[flash] Flash complete. Rebooting into macOS...\n");
        fflush(stdout);
        rc = system("fastboot -s " PAD_SERIAL " reboot");
        if (!WIFEXITED(rc) || WEXITSTATUS(rc) != 0) {
            fprintf(stderr, "[ERROR] fastboot reboot failed!\n");
            return 1;
        }
        return wait_for_macos_and_verify(90);
    }
    usage(argv[0]);
    return 2;
}
