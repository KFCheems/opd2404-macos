# opd2404-macos

OnePlus Pad Pro (`OPD2404` / `caihong`, Qualcomm SM8650, Adreno 750v2 `0x43051401`, 16 GB RAM / 512 GB UFS 4.0) 原生 **macOS 27.3 (`26C5035r`, 16 KiB 原生页, Route 3 零 Vulkan `NativeAdrenoMetal`)** 独立 B 槽冷启动与无损 Android 16 双系统实战归档。

本项目基于上游 `UniXNU-caihong`（基线提交 `d6e55af`）完成真机部署、Adreno 750v2 渲染修复、NT36532 触控启用、WCN7850 蓝牙与 Wi-Fi 6（1200.9 Mbps）完整打通、纯 C UEFI 物理按键救砖逃生舱以及 Slot B 独立冷启动验证。

> **安全声明与版权边界**
> 本仓库仅包含自研纯 C UEFI 工具源码、配置文件、补丁与完整实战文档，**不包含**任何苹果专有系统镜像（IPSW / `kernel.macho` / `addon.bin`）或从设备 `/odm` 提取的闭源二进制固件。

---

## 硬件与系统基线

- **设备**：OnePlus Pad Pro (`OPD2404` / `caihong`)
- **SoC / GPU**：Qualcomm SM8650 / Adreno 750v2 (`0x43051401`)
- **内存与存储**：16 GB LPDDR5X（macOS 可用 14.33 GiB）/ 512 GB UFS 4.0
- **双系统拓扑**：
  - **Slot A (`boot_a`)**：原厂 Android 16（`sda1..sda14` 200 GiB `userdata` 完整保留，零改动）
  - **Slot B (`boot_b`)**：UniXNU UEFI 引导器（v4 `boot.img`），通电独立冷启动进入 UniXNU 菜单并默认引导 macOS 27.3，无需 PC 连接

---

## 严格防砖红线（OPD2404 必读）

1. **OPD2404 不支持开机物理组合键直接进 Fastboot**：一旦把活动槽位的 `boot` 刷坏且无法进入 UEFI 菜单，只能使用 9008 EDL 工程线配合救砖工具恢复。
2. **绝对禁止触碰 Slot A 分区**：严禁刷写 `boot_a`、`dtbo_a`、`vendor_boot_a`、`init_boot_a`、`vbmeta_a`，严禁改动 `sda1..sda14`。
3. **先验证 UEFI 物理按键逃生舱，再切换活跃槽位**：务必先通过 `fastboot boot` 临时引导验证 `SpmiButtons.efi` + `SlotSwitch.efi` 能够用音量键+电源键稳定进入 Fastboot，再执行 `fastboot --set-active=b`。
4. **严禁在同一轮 Fastboot 会话中混用 `flash unixnu-boot` 与 `--set-active=*`**：连续执行会触发 ABL 卡死/看门狗复位；如需刷分区并切槽，务必拆成两轮独立 Fastboot 会话。同时重打包 `unixnu-boot.simg` 时应从干净镜像解包，确保 sparse 体积严格低于 ABL `max-download-size`（`<= 297,442 KB`）。

---

## 目录结构

```text
opd2404-macos/
├── config/
│   └── unixnu.toml                 # 部署在 sda15:/EFI/UniXNU/unixnu.toml 的引导配置
├── efi-tools/
│   ├── spmi_buttons.c              # 纯 C ARM64 PE32+ EFI 驱动：SPMI 物理音量/电源键轮询
│   ├── slot_switch.c               # 纯 C ARM64 PE32+ EFI 应用：一键进 Fastboot（安全模式）
│   └── build.sh                    # clang + lld-link 无依赖交叉编译脚本
└── patches/
    └── air-to-nir-a750-cl256.patch # Adreno 750v2 VS/FS constlen 256+256 上限修复
```

---

## 关键工程修复与实现细节

### 1. Adreno 750v2 Route 3 Metal 渲染修复（`air-to-nir` v39 `cl256`）

- **问题**：Metal 会独立编译 VS 和 FS `MTLFunction`，而 Adreno 750（Gen7）的 VS+FS 共享总共 512 vec4 的常量寄存器文件（`max_const_pipeline = 512`），导致 QuartzCore 等复杂着色器组合超限。
- **修复**（`patches/air-to-nir-a750-cl256.patch`）：在 `air_to_nir_cabi.cpp` 中为 Gen7 限制单阶段 `max_const_geom = 256`、`max_const_frag = 256`（`256 + 256 = 512`，保持 `max_const_compute = 512` 不变），重编 `NativeAdrenoMetal` 后打包 `addon.bin` 与 `owner-trust.bundle` 推入 `sda15:/EFI/UniXNU/Payloads/`，实现 0 kernel panic 稳定进入 macOS 桌面。
- **注意**：`unixnu.toml` 的 `args` 中必须保留 `opd2404-boot-trace=1`。

### 2. NT36532 屏幕触控启用

- 从原厂安卓提取 `/odm/firmware/tp/23926/FW_NT36532_HUAXING_FAE.img`（249,856 B，SHA-256：`44ab4753f5470eec8ee9d9032c20dd5cc7c93a92cd63bbc0deae6b122a775135`）。
- 在 `sda15:/EFI/UniXNU/Payloads/kernel.macho.adt` 中注入：
  - `/defaults/opd2404-touch-transport = u32(1)`
  - `/chosen/opd2404-nt36532-fw`（上述触控固件二进制）
- 配合 `unixnu.toml` 启动参数 `opd2404-touch-transport=1`，实测屏幕触控生效。

### 3. WCN7850 原生蓝牙（UART HCI）启用

- **问题**：固件阶段已正常加载（`stage=6 error=0`，1152 段），但 macOS `bluetoothd` 处于 `mode=0` 未启用。
- **修复**：在 `kernel.macho.adt` 中将 `/device-tree/arm-io/bluetooth/transport-encoding` 修改为 `u32(3)`（macOS 27.3 原生 UART HCI 选择器，而非 `1`），并确保 `/chosen/opd2404-bt-rampatch` 与 `/chosen/opd2404-bt-nvm` 完整注入。实测原生蓝牙开关、扫描与配对正常。

### 4. WCN7850 Wi-Fi 6 (`ath12k`) 完整打通（BDF + `unixnu-absentd`）

打通原生 macOS Wi-Fi（系统设置开关、周边扫描、5 GHz 802.11ax 1200.9 Mbps）需要同时解决两层问题：

1. **QMI 加载板级数据超时（`qmi failed to load board data file:-110` / `ee=3` RDDM 复位）**：
   - 旧 `addon.bin` 内置的 88,792 B `board.bin` 与真机不匹配，导致 WCN7850 在 QMI 下载 BDF 阶段固件崩溃复位。
   - **修复**：从 `caihong-platform` 的 `board-2.bin` 中提取与真机匹配的条目（`bus=pci,vendor=17cb,device=1107,subsystem-vendor=17cb,subsystem-device=1107,qmi-chip-id=2,qmi-board-id=255`），得到真机 `board.bin`（88,872 B，SHA-256 `0ef5f6f3...`）和 `regdb.bin`（24,310 B，SHA-256 `ada3f31b...`），重新打包进 `kernel.macho.gpuaddon`（`NGPUADD2` 格式）后 WCN7850 一次进入 Mission Mode（`ee=2`），5 GHz Wi-Fi 6 稳定握手 1080–1200.9 Mbps，0 报错。
2. **macOS 系统界面显示 `Wi-Fi Power (en0): Off (forced)` 且扫不出任何网络**：
   - **根因**：内核 `macos-droidvm-k27-parity.patch` 的默认 `deny-exec` 拦截了 `/usr/libexec/mobileactivationd,/usr/libexec/cryptexd,/usr/libexec/wifip2pd`。在缺少替身进程 `/private/var/ngpu/bin/unixnu-absentd` 时，内核直接对 `launchd` 返回 `EPERM`，导致 `airportd` 的 `xpc-intf-ctx.en0` 串行队列在同步等待 `com.apple.wifip2pd`（`WiFiP2PAWDLStateMonitor`）时永久死锁，主 RunLoop 卡死，无法发布 `State:/Network/Interface/en0/AirPort`。
   - **修复**：使用上游 `sources/UniXNU/scripts/absent-service/absentd.c` 交叉编译并 ad-hoc 签名 `arm64e` 版 `unixnu-absentd`（35,488 B），打包进 `kernel.macho.gpuaddon` 的 `bin/unixnu-absentd`，并通过 `trust-append-module.py` 将其 CDHash 追加至 `kernel.macho.trustcache`。
   - **验证结果**：重启后 `unixnu-absentd` 自动接管并立即关闭被拦截服务的 XPC 连接，`airportd` 响应时间降至 **0.5 ms**，`networksetup -getairportpower en0` 变为 **`On`**，`system_profiler SPAirPortDataType` 正常列出周边 52 个 2.4/5 GHz 网络与 40 个支持信道，5 GHz 802.11ax 实测 **1200.9 Mbps**，开启原生 SSH 后可直接在局域网免密调试。

### 5. 纯 C UEFI 物理按键救砖逃生舱（`SpmiButtons.efi` + `SlotSwitch.efi`）

`PAD_UFS_BOOT=1` 构建的 UEFI 镜像不包含 `PmicDxeLa`，导致原生 `ButtonsDxe` 无法启动、热重启 `EfiResetWarm` 会卡死直到 32 秒 Gunyah 看门狗复位并清空重启标志。通过两个零依赖纯 C ARM64 PE32+ 模块彻底解决：

- **`SpmiButtons.efi`**（部署至 `sda15:/EFI/UniXNU/Tools/SpmiButtons.efi`，由 `unixnu.toml` 的 `[[driver]]` 加载）：
  - 直接通过 SPMI PMIC Arbiter v7 Observer（`0x0c400000` / `0x0c42d000` / `0x0c440000`）以 25 ms 定时器轮询 `PPID 0x013`（电源键 bit 7、音量上 bit 6）与 `PPID 0x18d`（音量下 bit 0，低有效）。
  - Hook `gST->ConIn` 并注册带 `DevicePath + SimpleTextIn` 的 Handle，将音量上/下/电源键分别映射为 `SCAN_UP` / `SCAN_DOWN` / `CHAR_CR`，在 UniXNU 菜单中稳定移动光标并确认。
- **`SlotSwitch.efi`**（部署至 `sda15:/EFI/UniXNU/Tools/SlotSwitch.efi`）：
  - `fastboot` 模式：向 PMK8550 `sdam@7100` 偏移 `0x48`（`PPID 0x071`）写入 bootloader 重启原因 `0x04`（`2 << 1`），仅在 SDAM 写入失败时回退写 `misc`，随后直接发起 ARM PSCI `SYSTEM_RESET`（`smc #0`, `x0 = 0x84000009`）秒进 Fastboot。
  - `slot-a` 模式：为避免仅改写 LUN 4 GPT `Attributes` 而不同步互换高通 `INACTIVE_SLOT_GUID`（`77036cd4-...`）破坏槽位 TypeGUID 一致性，当前已安全改为直接重启进入 Fastboot，由标准 `fastboot --set-active=a` 切换槽位。

编译方式（Fedora / Linux，需 `clang` 与 `lld`）：

```bash
chmod +x efi-tools/build.sh
./efi-tools/build.sh
```

### 6. 7 秒直刷 `unixnu-boot` 快速迭代工作流

无需切回安卓/Linux 挂载 `sda15`，可直接在 Linux 主机用 `mtools` 修改本地 1 GiB FAT32 镜像并转为 Android sparse 镜像直刷：

```bash
# 注意：必须使用仓库标准 write_ufs_fat（4096 字节扇区 -S 4096 + 尾部 1 MiB PADBTINI），
# 且 TrustCache 工程模块应按 stage_pad_dualmode.py 合并压缩为 4 个模块（3 个 IPSW 基础模块 + 1 个排序工程模块），
# 避免 512B 扇区或过多模块导致 WindowServer Metal 初始化异常。
img2simg unixnu-boot.fat unixnu-boot.simg

# 在 UniXNU 菜单选 Reboot to Fastboot 后 7 秒刷入并重启
fastboot flash unixnu-boot unixnu-boot.simg
fastboot reboot
```

### 7. Slot B (`boot_b`) 独立冷启动排障与验证

- **踩坑根因**：直接把 v4 `out/firmware-ufs-boot/boot.img` 刷入 `boot_b` 后无法启动（黑屏/跳回 Fastboot），根本原因不是 boot header 版本，而是旧 Linux 双系统遗留的 `dtbo_b` 为 0-entry 空镜像，且 `vendor_boot_b` / `init_boot_b` 与当前 Slot A Android 16 固件不匹配（`vbmeta_b` / `vbmeta_system_b` 已关闭 AVB 校验 `flags = 3`）。
- **验证通过的部署步骤**：
  1. 在安卓 root 环境下将 Slot A 的 `dtbo_a`（24 MB）、`vendor_boot_a`（192 MB）、`init_boot_a`（8 MB）原样 `dd` 镜像到 `dtbo_b`、`vendor_boot_b`、`init_boot_b` 并逐一做 SHA-256 校验（Slot A 全程只读）。
  2. 将未经重新打包的 v4 `out/firmware-ufs-boot/boot.img`（2,296 KB）刷入 `boot_b`（`sde48`）。
  3. 执行 `fastboot --set-active=b && fastboot reboot`，拔掉数据线冷启动直接进入 UniXNU 菜单并拉起 macOS 27.3 桌面。

### 8. Slot A Android 16 无限重启根因与双系统双向验证

- **故障现象**：切回 Slot A 后 `boot_a` 在黄屏约 10 秒自动重启循环（`recovery_a` 正常）。
- **根因定位**：`/data/adb/modules/Automatic_brick_rescue` 的 `post-fs-data.sh` → `Automatic_brick_rescue.sh` 在检测到启动计数 `Frequency2 -eq 2` 时主动执行 `reboot`，而 Android 16 F2FS 挂载了 `checkpoint=disable:0`，每次 `reboot` 都会将 `Number_of_starts.log` 回滚为 `1`，形成死循环。
- **修复与验证**：移除 `Automatic_brick_rescue` 模块并恢复 `/data/adb/service.d/` 脚本权限后，保留其余 10 个 KernelSU 模块全部启用，Slot A Android 16 31 秒稳定进入系统（`sys.boot_completed=1`）；随后执行 `adb reboot bootloader` → `fastboot --set-active=b && fastboot reboot`，16 秒切回 Slot B macOS 27.3，双系统双向切换完全打通。

### 9. 磁吸键盘触控板验证与系统简体中文化

- **触控板链路**：磁吸有线模式下 `PadPogoTrackpadHid`（`0x05ac:0x0002`）正常匹配原生 `AppleMultitouchTrackpadHIDEventDriver` → `AppleMultitouchDevice` → `WindowServer`（`CaihongMTLeashed = Yes`），支持通过 `hw.opd2404_pogo_pad_inject` 做内核级包注入验证。
- **简体中文化**：通过 SSH 对控制台用户与全局偏好写入 `AppleLanguages = ("zh-Hans-CN", "en-US")`、`AppleLocale = zh_CN`，并执行 `languagesetup -langspec zh-Hans` 后重启桌面 UI 进程生效。


### 10. 音频 HAL（`OPD2404Audio.driver`）、双模键盘守护进程（`unixnu-coverd`）与浏览器 Metal/硬解实测

- **CoreAudio HAL 音频驱动**：在 `scripts/build_pad_audio_hal.py` 中补充 `-Wno-fuse-ld-path` 修复高版本 clang `-Werror` 编译报错，交叉编译并签名 `arm64e` 版 `OPD2404Audio.driver`（52,400 B），写入 `kernel.macho.gpuaddon` 并合并 CDHash 至 `kernel.macho.trustcache`。重启后 `coreaudiod` 自动加载，系统识别内置 `Speaker`（`UniXNU`、48 kHz、2ch 输出/输入），`afplay` 扬声器外放实测正常。
- **双模磁吸/蓝牙守护进程（`unixnu-coverd`）**：同步编译并部署 `bin/unixnu-coverd`（143,840 B）与 `Library/LaunchDaemons/org.unixnu.coverd.plist`，实机 `org.unixnu.coverd` 常驻运行（`coverd_bt: state=5`），正常发现官方 `OnePlus Pad Pro Keyboard`，支持有线 Pogo ↔ 无线 BLE 自动切换。
- **前后双摄 UVC 识别**：`system_profiler SPCameraDataType` 已同时识别 `OnePlus Pad Pro Front Camera`（`VendorID_8921 ProductID_10096`）与 `OnePlus Pad Pro Rear Camera`（`ProductID_10097`）。
- **Safari 沙盒限制与视频硬件加速建议**：当前内核开启 `gpu-bundle-system=1` 会触发 IOGPU 校验失败并回退槽位，需保持关闭；而 Safari 的 `com.apple.WebKit.GPU` / `WebContent` 沙盒会拦截 `/Library/GPUBundles/NativeAdrenoMetal.bundle` 映射，导致网页视频与动画回退 CPU 软渲染。改用 **Google Chrome / Edge** 或 **IINA** 可绕过 WebKit 沙盒直接启用 Adreno 750 Metal 渲染与 Iris33 VideoToolbox 硬解。
---

### 2026-12-21 晚间更新：AppleKeyStore、企业 WPA/TKIP Wi-Fi 与 `SlotSwitch.efi` GPT 规则校准

- **AppleKeyStore & Apple 账户登录打通**：在 `config/unixnu.toml` 中移除 `opd2404-desktop-window-seconds=360`（保留关键的 `opd2404-a750-smmu-observe=1` 与 `memory-outside=0`，总长度 1006 B ≤ 1023 B），新增 `offline-key-events=1 aks=1 aks-sls=3`。实机 `hw.opd2404_aks_status` 正常计数、`secd` 零 `-26275` 报错，清理失效本地代理后 Apple 账户登录与 iCloud / App Store 守护进程均正常运行。
- **Wi-Fi WPA/WPA2-Mixed + TKIP 兼容修复**（`patches/opd2404-wifi-tkip-wpa-caps.patch`）：在 `WifiNet.cpp` 的 `kCardCaps` 补齐 `APPLE80211_CAP_TKIP`（bit 1）、`TKIPMIC`（bit 12）、`WPA1`（bit 13）与 `WPA`（bit 15），解决 macOS `airportd` 对 `wpa2-personal-mixed`（`mcast=tkip`）企业 AP 提前报 `-3903` 拒绝关联的问题，实机连接正常。
- **`SlotSwitch.efi` SM8650 GPT 槽位规则校准**（`efi-tools/slot_switch.c`）：修正 `INACTIVE_SLOT_GUID` 为真机验证值 `77036cd4-03d5-42bb-8ed1-37e5a88baa34`（以及 LUN 0 `vbmeta_system/vbmeta_vendor` 的 `fe3ab853-5b66-4d4a-bf85-8d90af1c2c4a`），同步跨 LUN 0 / 3 / 4 更新高 16 位属性位（Slot A `0x107f` / `0x100f` / `0x1004`，Slot B `0x0002` / `0x0040` / `0x0000`），通过 `efi-tools/build.sh` 零警告编过。

---

## UFS 存储分区布局（LUN 0 / `sda`）

| 分区 | 名称 | 用途 | macOS 可见性 |
| :--- | :--- | :--- | :--- |
| `sda1..sda14` | Android 16 + `userdata` (200 GiB) | 原厂安卓系统与数据 | **严格隔离不可见** |
| `sda15` | `unixnu-boot` (1 GiB FAT32) | UniXNU EFI 引导、内核、ADT、addon、trustcache | 当前不可见（支持 7 秒 Fastboot 直刷） |
| `sda16` | `unixnu-root` | macOS 系统根卷 | 可见 |
| `sda17` | `unixnu-data` | macOS APFS 数据卷（`diskutil list` 显示 `+257.5 GB`） | 可见 |

---

## 当前硬件与固件适配状态矩阵

| 模块 / 固件 | 当前状态 | 实测遥测与说明 |
| :--- | :--- | :--- |
| CPU (6P+2E) & 调频 | **已生效** | 8 核 + 4 域 EPSS + L3 DVFS（`cpufreq: mode=4 stage=3`） |
| 内存 (14.33 GiB) | **已生效** | 原生 16 KiB 页 |
| Adreno 750v2 Metal GPU / GMU / ZAP | **已生效** | Route 3 零 Vulkan + `cl256` 补丁，120 Hz 双 DSI，`refused=0` |
| IRIS33 视频硬解/硬编 | **已生效** | `video-firmware.3.4` 加载成功，`phase=2 stage=6 err=0`，`vtpv` 就绪 |
| Wi-Fi 6 (WCN7850 `ath12k`) | **已生效** | 真机 BDF（`board.bin` 88,872 B）+ `unixnu-absentd`，5 GHz 802.11ax **1200.9 Mbps** |
| 蓝牙 (WCN7850 UART HCI) | **已生效** | `stage=6 err=0`，1152 段 patch（`43fb`），`transport-encoding=3`，原生开关与配对正常 |
| NT36532 屏幕触控 | **已生效** | 注入原厂固件（`fw=1e`、`stage=3`、`hid=3`）+ `opd2404-touch-transport=1` |
| Pogo 键盘 + 触控板 + `unixnu-coverd` | **已生效** | 有线 Pogo 多点触控板 + `org.unixnu.coverd`（`coverd_bt: state=5`）双模无线 BLE 守护进程均在线 |
| 原生背光与屏幕刷新率 | **已生效** | `backlight-svc: stage=4 rc=0`，面板 144 Hz / DPU 120 Hz 双层合成正常 |
| 电池 / 充电 / SMC / 温控 / 霍尔 / 马达 | **已生效** | PMIC 快充（`online=1 fastchg=1`）、SMC、温控、霍尔盖板休眠、PM8550B 线性马达均在线 |
| UFS 4.0 / USB 3 | **已生效** | UFS `G5/5 L2/2 zerocopy=1`，USB `stage=12 ss=1` |
| UEFI 物理键逃生舱 & 双系统 | **已生效** | 音量上/下 + 电源键秒进 Fastboot，Slot A Android 16 ↔ Slot B macOS 27.3 双向无损切换 |
| 音频 (ADSP AudioReach) | **已生效** | `OPD2404Audio.driver` + `coreaudiod` 加载内置 `Speaker`（48 kHz，2ch Out/In），`afplay` 扬声器外放已实测通过 |
| 前后双摄 (UVC) + 对焦 + 闪光灯 | **已识别** | `SPCameraDataType` 已识别前后双路 UVC 摄像头（`8921:10096` / `8921:10097`） |
| 磁吸手写笔 (CPS8601) | **底层已通** | `stage=4 present=1 id=0x8601 fw=0x0118`，待实测吸附充电与书写 |
| USB-C DP 副屏输出 | **待验证** | 当前 `dp: stage=1 ctrl=0 hw=0`，待插外接显示器实测 |
| 硬件 SEP / FileVault / 部分 ADSP 传感器 | **暂不支持** | 高通无苹果硬件 SEP，当前使用软件 `acm_fastsim=1` |

---

## 下一步计划（Roadmap）

1. 在 `ShengUfs` 驱动中仅额外安全暴露 `sda15`（`unixnu-boot` EFI 分区）给 macOS（保持 `sda1..sda14` 与启动 LUN 严格隔离），配合 Wi-Fi + SSH 实现 **macOS 原地热更新内核、ADT 与 `unixnu.toml`**。
2. 完成剩余外设上层实机验收：6 扬声器 AudioReach 外放与麦克风、前后双摄调用、USB-C DP 副屏输出、磁吸手写笔，以及键盘拆离后的蓝牙分离模式触控板支持。

---

## 2026-12-23 ~ 2026-12-24 稳定性、电源与自动化升级

### 新增补丁 (`patches/`)

| 补丁文件 | 作用 |
| --- | --- |
| `opd2404-a750-slab-2g.patch` | 将 Adreno 750v2 默认 GPU Slab Pool 提升至 **2048 MiB**（`kDefaultSlabs = 1024`） |
| `opd2404-perf-input-boost.patch` | 新增 `hw.opd2404_perf_mode`（`0=eco / 1=balanced / 2=turbo`）、触控与 Pogo 无锁输入升频与平滑温控曲线 |
| `opd2404-sdam2-fastboot-reboot.patch` | PMK8550 SDAM2（`sdam@7100`, `restart@48`）重启原因驱动，支持 `hw.opd2404_reboot_mode`（`0=normal, 1=recovery, 2=fastboot, 12=fastboot_warm`） |
| `opd2404-charging-svooc-bypass-sysctls.patch` | 双 SC8547A SuperVOOC v2 握手（95% SOC / 4.42V / 5°C–45°C 保护）与旁路充电控制（`hw.opd2404_bypass_mode` / `limit` / `active`，5% 滞回保护、20% 安全底线、`FCC=0` 保留 `ICL`） |
| `opd2404-pogo-sleep-keepalive.patch` | 修复 `PadPogoUart.inc` 息屏 3 秒看门狗断电循环：`coverLcdAsleep` 期间保活 `lastFrame`、`sleepDetachHigh >= 3` 物理拆离防抖、亮屏重发 `pogoWakeCover` |
| `opd2404-bt-hci-0x200c-shim.patch` | `PadBluetoothHciShim.inc` 跟踪 `leScanState`/`leScanDup`（`0x0c03 HCI_Reset` 复位），拦截重复 `0x200C LE_Set_Scan_Enable` 并本地回包 `0x00`，消除 WCN7850 `STATUS 1205` 重启 |
| `opd2404-coverd-ble-xpc-stability.patch` | `unixnu-coverd` 零 XPC 快路径、30s 配对缓存、禁重复 `connectPeripheral:`、去冗余扫描，以及无线→有线 3 次防抖与 60s 巡检间隔 |

### 纯 C / ObjC 配套工具源码 (`tools/`)

- `tools/pad_reboot.c`：macOS 端无感进 Fastboot / Recovery CLI（配合 PMK8550 SDAM2）。
- `tools/pad_flash.c`：Linux 主机端安全直刷工具（校验 `aa11af9d`、sparse 魔数与 `current-slot: b`，仅刷写 `unixnu-boot` 并执行开机健康检查）。
- `tools/opd2404_lid_powerd.c`：纯 C 盒盖休眠守护进程 v2（保持 `hw.opd2404_dpu_deep_sleep=0` 规避 MDSS GDSC 崩塌，关背光并降频省电）。
- `tools/opd2404_control.m`：原生菜单栏控制应用 `OPD2404Control.app` v2.1（旁路充电开关/智能限充、性能档位、Fastboot 重启）。
- `tools/gemini_sni_bridge.c`：轻量纯 C SNI 代理桥接工具。

### 当前真机验证基线

- **镜像**：`unixnu-boot-aks3-tkip-slotswitch-v2-slab2g-turbo-svooc-v2-fastboot-bypass-pogo-btfix-2026-12-24.simg`（`895.4 MiB`, SHA-256 `ca3e732ad48eb690a738fa9298874030f4d717127c6e2a5bf08c3f0749bf1c29`）
- **内核**：`kernel.macho`（SHA-256 `16225b4207ff72f5f010c21370214cf27e47dae76f417eca0e46eee32b472615`, 16 KiB `mapping_complete=True`）
- **`unixnu-coverd`**：CDHash `7aade5ae23337543e2b2605f38898cf758664f5c`（SHA-256 `84a78b92b65c94628eb337093fb9aecc8fa61182d122db534f9aed7912d287ac`）
- **Qualcomm A/B 注意事项**：macOS 不调用 Android `bootctl mark-boot-successful`，每次从 Slot B 启动会使 `slot-retry-count:b` 递减；归零回落 Slot A 后只需在独立 Fastboot 会话执行 `fastboot --set-active=b && fastboot reboot` 即可重置为 `7`。
