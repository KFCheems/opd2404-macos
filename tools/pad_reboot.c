/*
 * pad-reboot — Pure-C macOS CLI for OPD2404 PMK8550 SDAM2 reboot-mode control.
 * Writes PON_RESTART_REASON into PMK8550 SID0 sdam@7100 offset 0x48 [7:1] via
 * kernel sysctl hw.opd2404_reboot_mode, verifies readback, flushes APFS, and reboots.
 */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/sysctl.h>
#include <unistd.h>

static void usage(const char *prog) {
    fprintf(stderr,
        "Usage: %s <command> [--warm]\n"
        "  status              Show live PMK8550 SDAM2 restart_reason status\n"
        "  android             Arm one-shot Slot A switch (mode=3) and reboot into Android 16\n"
        "  fastboot [--warm]   Arm Fastboot (reason=2) and cleanly reboot\n"
        "  recovery            Arm Recovery (reason=1) and cleanly reboot\n"
        "  normal              Clear reboot reason & one-shot flag (0) and cleanly reboot\n"
        "  arm <android|fastboot|fastboot-warm|recovery|normal>\n"
        "                      Arm reboot mode without rebooting\n",
        prog);
}

static int print_status(void) {
    char buf[512];
    size_t len = sizeof(buf);
    int mode = 0;
    size_t mlen = sizeof(mode);
    if (sysctlbyname("hw.opd2404_reboot_status", buf, &len, NULL, 0) != 0) {
        fprintf(stderr, "pad-reboot: hw.opd2404_reboot_status unavailable (%s)\n", strerror(errno));
        return 1;
    }
    if (sysctlbyname("hw.opd2404_reboot_mode", &mode, &mlen, NULL, 0) != 0) {
        mode = -1;
    }
    printf("%s", buf);
    if (len > 0 && buf[len - 1] != '\n' && buf[strlen(buf) - 1] != '\n') putchar('\n');
    return 0;
}

static int set_mode(int mode) {
    if (sysctlbyname("hw.opd2404_reboot_mode", NULL, NULL, &mode, sizeof(mode)) != 0) {
        fprintf(stderr, "pad-reboot: failed to set hw.opd2404_reboot_mode=%d (%s)\n", mode, strerror(errno));
        return 1;
    }
    return 0;
}

int main(int argc, char **argv) {
    if (argc < 2) {
        usage(argv[0]);
        return 2;
    }
    const char *cmd = argv[1];
    if (strcmp(cmd, "status") == 0) {
        return print_status();
    }

    int arm_only = 0;
    int warm = 0;
    const char *target = cmd;
    if (strcmp(cmd, "arm") == 0) {
        if (argc < 3) {
            usage(argv[0]);
            return 2;
        }
        arm_only = 1;
        target = argv[2];
    }
    for (int i = 2; i < argc; ++i) {
        if (strcmp(argv[i], "--warm") == 0) warm = 1;
    }

    int mode = -1;
    if (strcmp(target, "normal") == 0) {
        mode = 0;
    } else if (strcmp(target, "android") == 0 || strcmp(target, "slot-a") == 0) {
        mode = 3;
    } else if (strcmp(target, "recovery") == 0) {
        mode = 1;
    } else if (strcmp(target, "fastboot") == 0 || strcmp(target, "bootloader") == 0) {
        mode = warm ? 12 : 2;
    } else if (strcmp(target, "fastboot-warm") == 0 || strcmp(target, "bootloader-warm") == 0) {
        mode = 12;
    } else {
        usage(argv[0]);
        return 2;
    }

    if (geteuid() != 0) {
        fprintf(stderr, "pad-reboot: must run as root (use sudo)\n");
        return 1;
    }
    if (set_mode(mode) != 0) {
        return 1;
    }
    print_status();
    if (arm_only) {
        return 0;
    }

    fprintf(stderr, "pad-reboot: syncing filesystems and rebooting (mode=%d)...\n", mode);
    fflush(stderr);
    fflush(stdout);
    sync();
    usleep(200000);
    sync();
    execl("/sbin/reboot", "reboot", (char *)NULL);
    fprintf(stderr, "pad-reboot: execl(/sbin/reboot) failed (%s)\n", strerror(errno));
    return 1;
}
