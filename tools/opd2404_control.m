#import <Cocoa/Cocoa.h>
#include <sys/sysctl.h>
#include <mach/mach.h>
#include <mach/mach_host.h>
#include <math.h>
#include <string.h>
#include <stdlib.h>

static NSString *readSysctlString(const char *name) {
    size_t len = 0;
    if (sysctlbyname(name, NULL, &len, NULL, 0) != 0 || len == 0 || len > 16384) return @"";
    char *buf = (char *)calloc(1, len + 1);
    if (!buf) return @"";
    if (sysctlbyname(name, buf, &len, NULL, 0) != 0) {
        free(buf);
        return @"";
    }
    NSString *s = [NSString stringWithUTF8String:buf];
    free(buf);
    return s ?: @"";
}

static int readSysctlInt(const char *name, int fallback) {
    int val = fallback;
    size_t len = sizeof(val);
    if (sysctlbyname(name, &val, &len, NULL, 0) != 0) return fallback;
    return val;
}

static void runSudoCommand(NSArray<NSString *> *args, dispatch_block_t done) {
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        NSTask *task = [[NSTask alloc] init];
        task.launchPath = @"/usr/bin/sudo";
        task.arguments = args;
        task.standardOutput = [NSPipe pipe];
        task.standardError = [NSPipe pipe];
        @try {
            [task launch];
            [task waitUntilExit];
        } @catch (NSException *e) {
            (void)e;
        }
        if (done) {
            dispatch_async(dispatch_get_main_queue(), done);
        }
    });
}

static double extractDoubleAfter(NSString *text, NSString *prefix, double fallback) {
    NSRange r = [text rangeOfString:prefix];
    if (r.location == NSNotFound) return fallback;
    const char *p = [[text substringFromIndex:NSMaxRange(r)] UTF8String];
    if (!p) return fallback;
    char *end = NULL;
    double v = strtod(p, &end);
    return (end != p) ? v : fallback;
}

static int extractIntAfter(NSString *text, NSString *prefix, int fallback) {
    NSRange r = [text rangeOfString:prefix];
    if (r.location == NSNotFound) return fallback;
    const char *p = [[text substringFromIndex:NSMaxRange(r)] UTF8String];
    if (!p) return fallback;
    char *end = NULL;
    long v = strtol(p, &end, 10);
    return (end != p) ? (int)v : fallback;
}

static void readMemoryGiB(double *wiredGiB, double *availGiB) {
    *wiredGiB = 0.0;
    *availGiB = 0.0;
    mach_port_t host = mach_host_self();
    vm_size_t pageSize = 16384;
    host_page_size(host, &pageSize);
    vm_statistics64_data_t vm;
    mach_msg_type_number_t count = HOST_VM_INFO64_COUNT;
    if (host_statistics64(host, HOST_VM_INFO64, (host_info64_t)&vm, &count) == KERN_SUCCESS) {
        double ps = (double)pageSize;
        *wiredGiB = ((double)vm.wire_count * ps) / (1024.0 * 1024.0 * 1024.0);
        uint64_t availPages = (uint64_t)vm.free_count + (uint64_t)vm.inactive_count + (uint64_t)vm.speculative_count;
        *availGiB = ((double)availPages * ps) / (1024.0 * 1024.0 * 1024.0);
    }
}

@interface OPD2404Controller : NSObject <NSApplicationDelegate, NSMenuDelegate>
@property (strong) NSStatusItem *statusItem;
@property (strong) NSMenu *menu;
@property (strong) NSMenuItem *itemTemp;
@property (strong) NSMenuItem *itemFreq;
@property (strong) NSMenuItem *itemMem;
@property (strong) NSMenuItem *itemBatt;
@property (strong) NSMenuItem *itemAcc;
@property (strong) NSMenuItem *itemModeEco;
@property (strong) NSMenuItem *itemModeBal;
@property (strong) NSMenuItem *itemModeTurbo;
@property (strong) NSMenuItem *itemBypassOff;
@property (strong) NSMenuItem *itemBypassForce;
@property (strong) NSMenuItem *itemBypass80;
@property (strong) NSMenuItem *itemBypass60;
@property (strong) NSMenuItem *itemTorch;
@property (strong) NSMenuItem *itemFastChg;
@property (strong) NSMenuItem *itemHall;
@property (strong) NSMenuItem *itemAwake;
@property (strong) NSTimer *timer;
@property (assign) BOOL menuOpen;
@end

@implementation OPD2404Controller

- (void)applicationDidFinishLaunching:(NSNotification *)note {
    (void)note;
    self.statusItem = [[NSStatusBar systemStatusBar] statusItemWithLength:NSVariableStatusItemLength];
    self.statusItem.button.font = [NSFont monospacedDigitSystemFontOfSize:12.0 weight:NSFontWeightMedium];
    self.statusItem.button.title = @"OPD";

    self.menu = [[NSMenu alloc] init];
    self.menu.delegate = self;

    self.itemTemp = [[NSMenuItem alloc] initWithTitle:@"温度: --" action:nil keyEquivalent:@""];
    self.itemFreq = [[NSMenuItem alloc] initWithTitle:@"频率: --" action:nil keyEquivalent:@""];
    self.itemMem  = [[NSMenuItem alloc] initWithTitle:@"内存: --" action:nil keyEquivalent:@""];
    self.itemBatt = [[NSMenuItem alloc] initWithTitle:@"电池: --" action:nil keyEquivalent:@""];
    self.itemAcc  = [[NSMenuItem alloc] initWithTitle:@"配件: --" action:nil keyEquivalent:@""];
    self.itemTemp.enabled = NO;
    self.itemFreq.enabled = NO;
    self.itemMem.enabled  = NO;
    self.itemBatt.enabled = NO;
    self.itemAcc.enabled  = NO;

    [self.menu addItem:self.itemTemp];
    [self.menu addItem:self.itemFreq];
    [self.menu addItem:self.itemMem];
    [self.menu addItem:self.itemBatt];
    [self.menu addItem:self.itemAcc];
    [self.menu addItem:[NSMenuItem separatorItem]];

    NSMenuItem *hdrMode = [[NSMenuItem alloc] initWithTitle:@"性能档位 (自动持久化)" action:nil keyEquivalent:@""];
    hdrMode.enabled = NO;
    [self.menu addItem:hdrMode];

    self.itemModeEco = [[NSMenuItem alloc] initWithTitle:@"  续航静音 (低温省电)" action:@selector(selectEcoMode:) keyEquivalent:@""];
    self.itemModeEco.target = self;
    [self.menu addItem:self.itemModeEco];

    self.itemModeBal = [[NSMenuItem alloc] initWithTitle:@"  日常丝滑 (120Hz 推荐)" action:@selector(selectBalancedMode:) keyEquivalent:@""];
    self.itemModeBal.target = self;
    [self.menu addItem:self.itemModeBal];

    self.itemModeTurbo = [[NSMenuItem alloc] initWithTitle:@"  满血竞技 (高帧无上限)" action:@selector(selectTurboMode:) keyEquivalent:@""];
    self.itemModeTurbo.target = self;
    [self.menu addItem:self.itemModeTurbo];

    [self.menu addItem:[NSMenuItem separatorItem]];

    NSMenuItem *hdrBypass = [[NSMenuItem alloc] initWithTitle:@"旁路供电 (充电分离 · 持久化)" action:nil keyEquivalent:@""];
    hdrBypass.enabled = NO;
    [self.menu addItem:hdrBypass];

    self.itemBypassOff = [[NSMenuItem alloc] initWithTitle:@"  关闭 (正常快充)" action:@selector(selectBypassOff:) keyEquivalent:@""];
    self.itemBypassOff.target = self;
    [self.menu addItem:self.itemBypassOff];

    self.itemBypassForce = [[NSMenuItem alloc] initWithTitle:@"  立即旁路 (锁当前电量)" action:@selector(selectBypassForce:) keyEquivalent:@""];
    self.itemBypassForce.target = self;
    [self.menu addItem:self.itemBypassForce];

    self.itemBypass80 = [[NSMenuItem alloc] initWithTitle:@"  智能限充 80% (75%~80%)" action:@selector(selectBypass80:) keyEquivalent:@""];
    self.itemBypass80.target = self;
    [self.menu addItem:self.itemBypass80];

    self.itemBypass60 = [[NSMenuItem alloc] initWithTitle:@"  智能限充 60% (55%~60%)" action:@selector(selectBypass60:) keyEquivalent:@""];
    self.itemBypass60.target = self;
    [self.menu addItem:self.itemBypass60];

    [self.menu addItem:[NSMenuItem separatorItem]];

    self.itemTorch = [[NSMenuItem alloc] initWithTitle:@"手电筒: 关" action:@selector(toggleTorch:) keyEquivalent:@""];
    self.itemTorch.target = self;
    [self.menu addItem:self.itemTorch];

    self.itemFastChg = [[NSMenuItem alloc] initWithTitle:@"快充协议 (PD/PPS)" action:@selector(toggleFastChg:) keyEquivalent:@""];
    self.itemFastChg.target = self;
    [self.menu addItem:self.itemFastChg];

    self.itemHall = [[NSMenuItem alloc] initWithTitle:@"合盖自动休眠 (Hall)" action:@selector(toggleHall:) keyEquivalent:@""];
    self.itemHall.target = self;
    [self.menu addItem:self.itemHall];

    self.itemAwake = [[NSMenuItem alloc] initWithTitle:@"防休眠常亮" action:@selector(toggleAwake:) keyEquivalent:@""];
    self.itemAwake.target = self;
    [self.menu addItem:self.itemAwake];

    [self.menu addItem:[NSMenuItem separatorItem]];

    NSMenuItem *itemPurge = [[NSMenuItem alloc] initWithTitle:@"释放内存缓存 (Purge)" action:@selector(purgeMemory:) keyEquivalent:@""];
    itemPurge.target = self;
    [self.menu addItem:itemPurge];

    NSMenuItem *itemHaptics = [[NSMenuItem alloc] initWithTitle:@"测试线性马达震动" action:@selector(pulseHaptics:) keyEquivalent:@""];
    itemHaptics.target = self;
    [self.menu addItem:itemHaptics];

    [self.menu addItem:[NSMenuItem separatorItem]];

    NSMenuItem *itemAndroid = [[NSMenuItem alloc] initWithTitle:@"重启并切换到 Android 16..." action:@selector(rebootToAndroid:) keyEquivalent:@""];
    itemAndroid.target = self;
    [self.menu addItem:itemAndroid];

    NSMenuItem *itemFastboot = [[NSMenuItem alloc] initWithTitle:@"重启进入 Fastboot..." action:@selector(rebootToFastboot:) keyEquivalent:@""];
    itemFastboot.target = self;
    [self.menu addItem:itemFastboot];

    NSMenuItem *itemQuit = [[NSMenuItem alloc] initWithTitle:@"退出 OPD2404 面板" action:@selector(terminate:) keyEquivalent:@"q"];
    itemQuit.target = NSApp;
    [self.menu addItem:itemQuit];

    self.statusItem.menu = self.menu;

    [self refreshBadgeAsync];
    self.timer = [NSTimer scheduledTimerWithTimeInterval:6.0 target:self selector:@selector(refreshBadgeAsync) userInfo:nil repeats:YES];
    self.timer.tolerance = 2.0;
}

- (void)menuWillOpen:(NSMenu *)menu {
    (void)menu;
    self.menuOpen = YES;
    [self refreshFullMenu];
}

- (void)menuDidClose:(NSMenu *)menu {
    (void)menu;
    self.menuOpen = NO;
}

- (void)refreshBadgeAsync {
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
        NSString *therm = readSysctlString("hw.opd2404_thermal_status");
        double d2 = extractDoubleAfter(therm, @"d2=", 0.0);
        double d3 = extractDoubleAfter(therm, @"d3=", 0.0);
        double hotT = fmax(d2, d3);

        NSString *smc = readSysctlString("hw.opd2404_smc_status");
        int fc = extractIntAfter(smc, @"b0fc=", 1);
        int rm = extractIntAfter(smc, @"b0rm=", 0);
        int chce = extractIntAfter(smc, @"chce=", 0);
        int pct = (fc > 0) ? (int)lround((double)rm * 100.0 / (double)fc) : 0;
        if (pct > 100) pct = 100;
        int bypassAct = readSysctlInt("hw.opd2404_bypass_active", 0);
        NSString *icon = bypassAct ? @"🔌" : (chce ? @"⚡" : @"");
        NSString *title = [NSString stringWithFormat:@"%.0f°C %@%d%%", hotT, icon, pct];

        dispatch_async(dispatch_get_main_queue(), ^{
            self.statusItem.button.title = title;
        });
    });
}

- (void)refreshFullMenu {
    NSString *therm = readSysctlString("hw.opd2404_thermal_status");
    double d2 = extractDoubleAfter(therm, @"d2=", 0.0);
    double d3 = extractDoubleAfter(therm, @"d3=", 0.0);
    double gpuT = extractDoubleAfter(therm, @"gpu=", 0.0);
    double hotT = fmax(d2, d3);

    NSString *freq = readSysctlString("hw.opd2404_cpufreq_status");
    int x4Mhz = 0, a720Mhz = 0;
    NSRange rD2 = [freq rangeOfString:@"d2(cpus=1):"];
    if (rD2.location != NSNotFound) x4Mhz = extractIntAfter([freq substringFromIndex:rD2.location], @"state=", 0);
    NSRange rD3 = [freq rangeOfString:@"d3(cpus=3):"];
    if (rD3.location != NSNotFound) a720Mhz = extractIntAfter([freq substringFromIndex:rD3.location], @"state=", 0);
    int dpuKhz = readSysctlInt("hw.opd2404_dpu_mdp_khz", 0);

    double wiredGiB = 0.0, availGiB = 0.0;
    readMemoryGiB(&wiredGiB, &availGiB);

    NSString *smc = readSysctlString("hw.opd2404_smc_status");
    int mv = extractIntAfter(smc, @"b0av=", 0);
    int ma = extractIntAfter(smc, @"b0ac=", 0);
    int fc = extractIntAfter(smc, @"b0fc=", 1);
    int rm = extractIntAfter(smc, @"b0rm=", 0);
    int chce = extractIntAfter(smc, @"chce=", 0);
    double bt = extractDoubleAfter(smc, @"tb0t=", 0.0);
    int pct = (fc > 0) ? (int)lround((double)rm * 100.0 / (double)fc) : 0;
    if (pct > 100) pct = 100;
    double watts = fabs((double)mv * (double)ma) / 1000000.0;

    NSString *inp = readSysctlString("hw.opd2404_input_status");
    int pogoAttach = extractIntAfter(inp, @"attach=", 0);
    int pogoBatt = extractIntAfter(inp, @"batt=1:", -1);

    NSString *pen = readSysctlString("hw.opd2404_pencil_status");
    int penPresent = extractIntAfter(pen, @"pen=", 0);
    int penSoc = extractIntAfter(pen, @"soc=", -1);

    int bypassMode = readSysctlInt("hw.opd2404_bypass_mode", 0);
    int bypassLim  = readSysctlInt("hw.opd2404_bypass_limit", 80);
    int bypassAct  = readSysctlInt("hw.opd2404_bypass_active", 0);
    NSString *icon = bypassAct ? @"🔌" : (chce ? @"⚡" : @"");
    self.statusItem.button.title = [NSString stringWithFormat:@"%.0f°C %@%d%%", hotT, icon, pct];
    self.itemTemp.title = [NSString stringWithFormat:@"温度: X4 %.1f°C · A720 %.1f°C · GPU %.1f°C", d2, d3, gpuT];
    self.itemFreq.title = [NSString stringWithFormat:@"频率: X4 %d · A720 %d · DPU %d MHz", x4Mhz, a720Mhz, dpuKhz / 1000];
    self.itemMem.title  = [NSString stringWithFormat:@"内存: Wired %.2f GiB · 可用 %.2f GiB", wiredGiB, availGiB];
    self.itemBatt.title = [NSString stringWithFormat:@"电池: %d%%%@ (%.2fV · %dmA · %.1fW · %.1f°C)",
                           pct, bypassAct ? @" [旁路中]" : @"", mv / 1000.0, ma, watts, bt];

    self.itemBypassOff.state   = (bypassMode == 0) ? NSControlStateValueOn : NSControlStateValueOff;
    self.itemBypassForce.state = (bypassMode == 1) ? NSControlStateValueOn : NSControlStateValueOff;
    self.itemBypass80.state    = (bypassMode == 2 && bypassLim == 80) ? NSControlStateValueOn : NSControlStateValueOff;
    self.itemBypass60.state    = (bypassMode == 2 && bypassLim == 60) ? NSControlStateValueOn : NSControlStateValueOff;

    NSString *pogoStr = pogoAttach ? [NSString stringWithFormat:@"键盘 %d%%", pogoBatt >= 0 ? pogoBatt : 0] : @"键盘 未连接";
    NSString *penStr  = penPresent ? [NSString stringWithFormat:@"手写笔 %d%%", penSoc >= 0 ? penSoc : 0] : @"手写笔 未吸附";
    self.itemAcc.title = [NSString stringWithFormat:@"配件: %@ · %@", pogoStr, penStr];

    int perfMode = readSysctlInt("hw.opd2404_perf_mode", -1);
    int gpuMin = readSysctlInt("hw.opd2404_gpu_min_level", 0);
    int gpuMax = readSysctlInt("hw.opd2404_gpu_max_level", 0);
    int activeMode = 1;
    if (perfMode >= 0 && perfMode <= 2) {
        activeMode = perfMode;
    } else if (gpuMax > 0) {
        activeMode = 0;
    } else if (gpuMin >= 5) {
        activeMode = 2;
    }
    self.itemModeEco.state   = (activeMode == 0) ? NSControlStateValueOn : NSControlStateValueOff;
    self.itemModeBal.state   = (activeMode == 1) ? NSControlStateValueOn : NSControlStateValueOff;
    self.itemModeTurbo.state = (activeMode == 2) ? NSControlStateValueOn : NSControlStateValueOff;

    int torch = readSysctlInt("hw.opd2404_torch", 0);
    self.itemTorch.title = (torch > 0) ? [NSString stringWithFormat:@"手电筒: 开 (%d%%)", torch] : @"手电筒: 关";
    self.itemTorch.state = (torch > 0) ? NSControlStateValueOn : NSControlStateValueOff;

    int fastChg = readSysctlInt("hw.opd2404_fastchg_enable", 1);
    self.itemFastChg.state = (fastChg != 0) ? NSControlStateValueOn : NSControlStateValueOff;

    int hall = readSysctlInt("hw.opd2404_hall_sleep", 1);
    self.itemHall.state = (hall != 0) ? NSControlStateValueOn : NSControlStateValueOff;

    int awake = readSysctlInt("hw.opd2404_keepawake", 0);
    self.itemAwake.state = (awake != 0) ? NSControlStateValueOn : NSControlStateValueOff;
}

- (void)applyPerfMode:(int)mode {
    int ifpcPause = (mode == 0) ? 0 : 1;
    int gpuMin    = (mode == 0) ? 0 : ((mode == 1) ? 3 : 6);
    int gpuMax    = (mode == 0) ? 3 : 0;
    int dpuKhz    = (mode == 0) ? 300000 : 514000;
    int lpm       = (mode == 0) ? 1 : 0;

    NSString *cmd = [NSString stringWithFormat:
        @"sysctl -w hw.opd2404_gpu_ifpc_pause=%d hw.opd2404_gpu_min_level=%d hw.opd2404_gpu_max_level=%d hw.opd2404_dpu_mdp_khz=%d >/dev/null 2>&1; "
        @"sysctl -w hw.opd2404_perf_mode=%d >/dev/null 2>&1 || true; "
        @"pmset -a lowpowermode %d >/dev/null 2>&1 || true; "
        @"cat <<'EOF' > /Library/LaunchDaemons/com.kfcheems.opd2404-perf.plist\n"
        @"<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        @"<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
        @"<plist version=\"1.0\">\n"
        @"<dict>\n"
        @"    <key>Label</key>\n"
        @"    <string>com.kfcheems.opd2404-perf</string>\n"
        @"    <key>ProgramArguments</key>\n"
        @"    <array>\n"
        @"        <string>/bin/sh</string>\n"
        @"        <string>-c</string>\n"
        @"        <string>sysctl -w hw.opd2404_gpu_ifpc_pause=%d hw.opd2404_gpu_min_level=%d hw.opd2404_gpu_max_level=%d hw.opd2404_dpu_mdp_khz=%d kern.ipc.somaxconn=2048 kern.maxfiles=131072 kern.maxfilesperproc=65536 net.inet.tcp.sendspace=1048576 net.inet.tcp.recvspace=1048576 net.inet.tcp.autorcvbufmax=8388608 net.inet.tcp.autosndbufmax=8388608; sysctl -w hw.opd2404_perf_mode=%d 2&gt;/dev/null || true; sleep 8; p=$(pgrep -x WindowServer | head -n 1); [ -n \"$p\" ] &amp;&amp; renice -n -15 -p \"$p\" || true</string>\n"
        @"    </array>\n"
        @"    <key>RunAtLoad</key>\n"
        @"    <true/>\n"
        @"</dict>\n"
        @"</plist>\n"
        @"EOF\n"
        @"chmod 644 /Library/LaunchDaemons/com.kfcheems.opd2404-perf.plist",
        ifpcPause, gpuMin, gpuMax, dpuKhz, mode, lpm,
        ifpcPause, gpuMin, gpuMax, dpuKhz, mode];

    runSudoCommand(@[@"/bin/sh", @"-c", cmd], ^{
        [self refreshBadgeAsync];
    });
}

- (void)selectEcoMode:(id)sender      { (void)sender; [self applyPerfMode:0]; }
- (void)selectBalancedMode:(id)sender { (void)sender; [self applyPerfMode:1]; }
- (void)selectTurboMode:(id)sender    { (void)sender; [self applyPerfMode:2]; }

- (void)applyBypassMode:(int)mode limit:(int)limit {
    NSString *cmd = [NSString stringWithFormat:
        @"sysctl -w hw.opd2404_bypass_limit=%d hw.opd2404_bypass_mode=%d >/dev/null 2>&1 || true; "
        @"cat <<'EOF' > /Library/LaunchDaemons/com.kfcheems.opd2404-bypass.plist\n"
        @"<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        @"<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
        @"<plist version=\"1.0\">\n"
        @"<dict>\n"
        @"    <key>Label</key>\n"
        @"    <string>com.kfcheems.opd2404-bypass</string>\n"
        @"    <key>ProgramArguments</key>\n"
        @"    <array>\n"
        @"        <string>/bin/sh</string>\n"
        @"        <string>-c</string>\n"
        @"        <string>sysctl -w hw.opd2404_bypass_limit=%d hw.opd2404_bypass_mode=%d 2&gt;/dev/null || true</string>\n"
        @"    </array>\n"
        @"    <key>RunAtLoad</key>\n"
        @"    <true/>\n"
        @"</dict>\n"
        @"</plist>\n"
        @"EOF\n"
        @"chmod 644 /Library/LaunchDaemons/com.kfcheems.opd2404-bypass.plist",
        limit, mode, limit, mode];

    runSudoCommand(@[@"/bin/sh", @"-c", cmd], ^{
        [self refreshBadgeAsync];
    });
}

- (void)selectBypassOff:(id)sender   { (void)sender; [self applyBypassMode:0 limit:80]; }
- (void)selectBypassForce:(id)sender { (void)sender; [self applyBypassMode:1 limit:80]; }
- (void)selectBypass80:(id)sender    { (void)sender; [self applyBypassMode:2 limit:80]; }
- (void)selectBypass60:(id)sender    { (void)sender; [self applyBypassMode:2 limit:60]; }

- (void)toggleTorch:(id)sender {
    (void)sender;
    int cur = readSysctlInt("hw.opd2404_torch", 0);
    int next = (cur == 0) ? 50 : ((cur < 90) ? 100 : 0);
    runSudoCommand(@[@"/usr/sbin/sysctl", @"-w", [NSString stringWithFormat:@"hw.opd2404_torch=%d", next]], nil);
}

- (void)toggleFastChg:(id)sender {
    (void)sender;
    int cur = readSysctlInt("hw.opd2404_fastchg_enable", 1);
    runSudoCommand(@[@"/usr/sbin/sysctl", @"-w", [NSString stringWithFormat:@"hw.opd2404_fastchg_enable=%d", cur ? 0 : 1]], nil);
}

- (void)toggleHall:(id)sender {
    (void)sender;
    int cur = readSysctlInt("hw.opd2404_hall_sleep", 1);
    runSudoCommand(@[@"/usr/sbin/sysctl", @"-w", [NSString stringWithFormat:@"hw.opd2404_hall_sleep=%d", cur ? 0 : 1]], nil);
}

- (void)toggleAwake:(id)sender {
    (void)sender;
    int cur = readSysctlInt("hw.opd2404_keepawake", 0);
    runSudoCommand(@[@"/usr/sbin/sysctl", @"-w", [NSString stringWithFormat:@"hw.opd2404_keepawake=%d", cur ? 0 : 1]], nil);
}

- (void)purgeMemory:(id)sender {
    (void)sender;
    runSudoCommand(@[@"/usr/sbin/purge"], nil);
}

- (void)pulseHaptics:(id)sender {
    (void)sender;
    runSudoCommand(@[@"/usr/sbin/sysctl", @"-w", @"hw.opd2404_haptics_pulse=60"], nil);
}

- (void)rebootToAndroid:(id)sender {
    (void)sender;
    NSAlert *alert = [[NSAlert alloc] init];
    alert.messageText = @"重启并直接切换到 Android 16？";
    alert.informativeText = @"将写入一次性切换标记并立即重启，直接进入 A 槽 Android 16（无需手动选择菜单）。请确保已保存当前工作。";
    [alert addButtonWithTitle:@"切换至 Android 16"];
    [alert addButtonWithTitle:@"取消"];
    if ([alert runModal] == NSAlertFirstButtonReturn) {
        runSudoCommand(@[@"/usr/local/bin/pad-reboot", @"android"], nil);
    }
}

- (void)rebootToFastboot:(id)sender {
    (void)sender;
    NSAlert *alert = [[NSAlert alloc] init];
    alert.messageText = @"重启并直接进入 Fastboot？";
    alert.informativeText = @"将写入 PMK8550 SDAM2 启动原因并立即重启至 Fastboot 刷机模式。";
    [alert addButtonWithTitle:@"进入 Fastboot"];
    [alert addButtonWithTitle:@"取消"];
    if ([alert runModal] == NSAlertFirstButtonReturn) {
        runSudoCommand(@[@"/usr/local/bin/pad-reboot", @"fastboot"], nil);
    }
}

@end

int main(int argc, const char *argv[]) {
    (void)argc; (void)argv;
    @autoreleasepool {
        NSApplication *app = [NSApplication sharedApplication];
        [app setActivationPolicy:NSApplicationActivationPolicyAccessory];
        OPD2404Controller *ctrl = [[OPD2404Controller alloc] init];
        app.delegate = ctrl;
        [app run];
    }
    return 0;
}
