# opd2404-macos

OnePlus Pad Pro (`OPD2404` / `caihong`, Qualcomm SM8650, Adreno 750v2 `0x43051401`, 16 GB RAM / 512 GB UFS 4.0) 原生 **macOS 27.3 (`26C5035r`, 16 KiB 原生页, Route 3 零 Vulkan `NativeAdrenoMetal`)** 独立 B 槽冷启动与无损 Android 16 双系统实战归档。

本项目基于上游 `UniXNU-caihong`（基线提交 `d6e55af`）完成真机部署、Adreno 750v2 渲染修复、NT36532 触控启用、纯 C UEFI 物理按键救砖逃生舱以及 Slot B 独立冷启动验证。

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
3. **先验证 UEFI 物理按键逃生舱，再切换活跃槽位**：务必先通过 `fastboot boot` 临时引导验证 `SpmiButtons.efi` + `SlotSwitch.efi` 能够用音量键+电源键稳定进入 Fastboot 和切回 Slot A，再执行 `fastboot --set-active=b`。

---

## 目录结构

```text
opd2404-macos/
├── config/
│   └── unixnu.toml                 # 部署在 sda15:/EFI/UniXNU/unixnu.toml 的引导配置
├── efi-tools/
│   ├── spmi_buttons.c              # 纯 C ARM64 PE32+ EFI 驱动：SPMI 物理音量/电源键轮询
│   ├── slot_switch.c               # 纯 C ARM64 PE32+ EFI 应用：一键切回 Slot A / 进 Fastboot
│   └── build.sh                    # clang + lld-link 无依赖交叉编译脚本
└── patches/
    └── air-to-nir-a750-cl256.patch # Adreno 750v2 VS/FS constlen 256+256 上限修复
```

---

## 关键工程修复与实现细节

### 1. Adreno 750v2 Route 3 Metal 渲染修复（`air-to-nir` v39 `cl256`）

- **问题**：Metal 会独立编译 VS 和 FS `MTLFunction`，而 Adreno 750（Gen7）的 VS+FS 共享总共 512 vec4 的常量寄存器文件（`max_const_pipeline = 512`），导致 QuartzCore 等复杂着色器组合超限。
- **修复**（`patches/air-to-nir-a750-cl256.patch`）：在 `air_to_nir_cabi.cpp` 中为 Gen7 限制单阶段 `max_const_geom = 256`、`max_const_frag = 256`（`256 + 256 = 512`，保持 `max_const_compute = 512` 不变），重编 `NativeAdrenoMetal` 后打包 `addon.bin` 与 `owner-trust.bundle` 推入 `sda15:/EFI/UniXNU/Payloads/`，实现 0 kernel panic 稳定进入 macOS 桌面。

### 2. NT36532 屏幕触控启用

- 从原厂安卓提取 `/odm/firmware/tp/23926/FW_NT36532_HUAXING_FAE.img`（249,856 B，SHA-256：`44ab4753f5470eec8ee9d9032c20dd5cc7c93a92cd63bbc0deae6b122a775135`）。
- 在 `sda15:/EFI/UniXNU/Payloads/kernel.macho.adt` 中注入：
  - `/defaults/opd2404-touch-transport = u32(1)`
  - `/chosen/opd2404-nt36532-fw`（上述触控固件二进制）
- 配合 `unixnu.toml` 启动参数 `opd2404-touch-transport=1`，实测屏幕触控生效。

### 3. 纯 C UEFI 物理按键救砖逃生舱（`SpmiButtons.efi` + `SlotSwitch.efi`）

`PAD_UFS_BOOT=1` 构建的 UEFI 镜像不包含 `PmicDxeLa`，导致原生 `ButtonsDxe` 无法启动、热重启 `EfiResetWarm` 会卡死直到 32 秒 Gunyah 看门狗复位并清空重启标志。通过两个零依赖纯 C ARM64 PE32+ 模块彻底解决：

- **`SpmiButtons.efi`**（部署至 `sda15:/EFI/UniXNU/Tools/SpmiButtons.efi`，由 `unixnu.toml` 的 `[[driver]]` 加载）：
  - 直接通过 SPMI PMIC Arbiter v7 Observer（`0x0c400000` / `0x0c42d000` / `0x0c440000`）以 25 ms 定时器轮询 `PPID 0x013`（电源键 bit 7、音量上 bit 6）与 `PPID 0x18d`（音量下 bit 0，低有效）。
  - Hook `gST->ConIn` 并注册带 `DevicePath + SimpleTextIn` 的 Handle，将音量上/下/电源键分别映射为 `SCAN_UP` / `SCAN_DOWN` / `CHAR_CR`，在 UniXNU 菜单中稳定移动光标并确认。
- **`SlotSwitch.efi`**（部署至 `sda15:/EFI/UniXNU/Tools/SlotSwitch.efi`）：
  - `slot-a` 模式：遍历 UEFI `BlockIo` 找到包含 `boot_a`/`boot_b` 的 LUN 4 GPT，更新主备 GPT 的 A/B 槽位属性（激活 Slot A）并重算 CRC32，随后复位直接回到 Android 16。
  - `fastboot` 模式：向 PMK8550 `sdam@7100` 偏移 `0x48`（`PPID 0x071`）写入 bootloader 重启原因 `0x04`（`2 << 1`），同时写入 `misc` 分区 `bootonce-bootloader` 兜底，最后直接发起 ARM PSCI `SYSTEM_RESET`（`smc #0`, `x0 = 0x84000009`）秒进 Fastboot。

编译方式（Fedora / Linux，需 `clang` 与 `lld`）：

```bash
chmod +x efi-tools/build.sh
./efi-tools/build.sh
```

### 4. Slot B (`boot_b`) 独立冷启动排障与验证

- **踩坑根因**：直接把 v4 `out/firmware-ufs-boot/boot.img` 刷入 `boot_b` 后无法启动（黑屏/跳回 Fastboot），根本原因不是 boot header 版本，而是旧 Linux 双系统遗留的 `dtbo_b` 为 0-entry 空镜像，且 `vendor_boot_b` / `init_boot_b` 与当前 Slot A Android 16 固件不匹配（`vbmeta_b` / `vbmeta_system_b` 已关闭 AVB 校验 `flags = 3`）。
- **验证通过的部署步骤**：
  1. 在安卓 root 环境下将 Slot A 的 `dtbo_a`（24 MB）、`vendor_boot_a`（192 MB）、`init_boot_a`（8 MB）原样 `dd` 镜像到 `dtbo_b`、`vendor_boot_b`、`init_boot_b` 并逐一做 SHA-256 校验（Slot A 全程只读）。
  2. 将未经重新打包的 v4 `out/firmware-ufs-boot/boot.img`（2,296 KB）刷入 `boot_b`（`sde48`）。
  3. 执行 `fastboot --set-active=b && fastboot reboot`，拔掉数据线冷启动直接进入 UniXNU 菜单并拉起 macOS 27.3 桌面。

---

## UFS 存储分区布局（LUN 0 / `sda`）

| 分区 | 名称 | 用途 | macOS 可见性 |
| :--- | :--- | :--- | :--- |
| `sda1..sda14` | Android 16 + `userdata` (200 GiB) | 原厂安卓系统与数据 | **严格隔离不可见** |
| `sda15` | `unixnu-boot` (1 GiB FAT32) | UniXNU EFI 引导、内核、ADT、addon、末尾 1 MiB 启动日志 | 当前不可见（计划单独安全暴露） |
| `sda16` | `unixnu-root` | macOS 系统根卷 | 可见 |
| `sda17` | `unixnu-data` | macOS APFS 数据卷（`diskutil list` 显示 `+257.5 GB`） | 可见 |

---

## 当前硬件适配状态矩阵

| 模块 | 当前状态 | 说明 / 日志实测定位 |
| :--- | :--- | :--- |
| CPU (6P+2E) & 调频 | 已生效 | 8 核 + 4 域 EPSS + L3 DVFS |
| 内存 (14.33 GiB) | 已生效 | 原生 16 KiB 页 |
| Adreno 750v2 Metal GPU | 已生效 | Route 3 零 Vulkan，120 Hz 双 DSI，`refused=0` |
| IRIS33 视频硬解/硬编 | 已生效 | `iris33-video: phase=2 stage=6 err=0` |
| PMIC 电池与充电 | 已生效 | `pmic: stage=3 up=1 online=1` |
| Pogo 键盘 + 触控板 | 已生效 | `pogo: stage=4 fw=205 attach=1` |
| NT36532 屏幕触控 | 已生效 | 注入原厂固件 + `opd2404-touch-transport=1` |
| UEFI 物理键逃生舱 | 已生效 | 音量上/下 + 电源键可稳定切 Slot A / 进 Fastboot |
| **蓝牙 (WCN7850 UART)** | **待切换配置** | 固件已加载成功（`stage=6 error=0`，1152 段、`acks=41`），当前 `mode=0`，需将 ADT `/arm-io/bluetooth` 的 `transport-encoding` 改为 `3`（原生 macOS UART HCI） |
| **Wi-Fi (WCN7850 `ath12k`)** | **待修复 BDF** | PCIe 上电枚举已通过（`step=18`、`ltssm=11`、`ep=110717cb`），QMI 加载板级文件超时：`qmi failed to load board data file:-110`（`mhi=deadbeef`） |
| 6 扬声器 AudioReach / 原生亮度 / DP 副屏 / 双摄 | 仓库已适配 | 待随下一轮 ADT 更新逐项核对启用 |
| 硬件 SEP / FileVault / 部分 ADSP 传感器 | 暂不支持 | 当前使用软件 `acm_fastsim=1` |

---

## 下一步计划（Roadmap）

1. 修复 `ath12k` QMI `board-2.bin` 加载超时，启用 WCN7850 Wi-Fi 7（2.4/5 GHz）。
2. 将 ADT `/arm-io/bluetooth` 切换至 `transport-encoding = 3`，启用原生 macOS `bluetoothd`。
3. 在 `ShengUfs` 驱动中仅额外安全暴露 `sda15`（`unixnu-boot` EFI 分区）给 macOS（保持 `sda1..sda14` 与启动 LUN 严格隔离），配合 Wi-Fi + SSH 实现 **macOS 原地热更新内核、ADT 与 `unixnu.toml`**，彻底告别来回切换安卓。
