# iPhone 6 Plus 刷机教程

在 iPhone 6 Plus（A1524 / A1586 / A1589，N56 / iPhone7,2）上通过
checkm8 → PongoOS → m1n1 → Hoolock Linux 引导，让手机变成 USB 副屏。

已验证通过（2026-12-06），整条链路：

```
DFU (05ac:1227)
  → checkm8 (palera1n, "7000 11")
  → PongoOS (05ac:4141)
  → m1n1 → Hoolock Linux (4K pages)
  → FunctionFS udisp gadget (303a:2986)
  → 屏幕显示 RGB565/JPEG 帧，分辨率 1080x1920
```

> **重要：这是「栓系引导」(tethered boot)，不是持久刷入。**
> iPhone 6 Plus 的 A8 SoC 没有 NAND 驱动（Hoolock 只支持 A11 起的 NVMe 存储），
> 系统跑在 initramfs 里、全在内存中。每次断电/重启后都需要重新走一遍下面的
> checkm8 流程。手机本身不会被修改，重新开机即回到正常 iOS。

## 设备信息

| 项目 | 值 |
|---|---|
| 机型 | iPhone 6 Plus（N56，iPhone7,2）|
| SoC | Apple A8（T7000），双核 Typhoon，20nm |
| 内核页大小 | **4K**（`CONFIG_ARM64_4K_PAGES`，与 iPhone 7 的 16K 不同）|
| 设备树 | `t7000-n56.dtb` |
| 屏幕 | 1920×1080（副屏 gadget 报 `R1080x1920`）|
| USB | USB 2.0，480 Mbps |
| checkm8 标识 | `CPID:7000 CPRV:11`（palera1n 显示 "7000 11"，标为 experimental 但实测可用）|

## 与 iPhone 7 / 7 Plus 的关键差异

| 项目 | iPhone 6 Plus（本教程）| iPhone 7 / 7 Plus |
|---|---|---|
| SoC | A8（T7000）| A10（T8010）|
| 内核页大小 | 4K | 16K |
| 设备树 | `t7000-n56.dtb` | `t8010-d101.dtb` / `t8010-d11.dtb` |
| payload | `m1n1-linux-buildroot-pongo-n56.bin` | `m1n1-linux-buildroot-pongo.bin` |
| 进入 DFU | **电源键 + Home 键** | 电源键 + 音量下 |
| 分辨率 | 1080×1920 | 750×1334 |

## 前置条件

- **Linux 主机**（用于引导），直接接 USB-A 口，不要过 Hub。
- 一根能传数据的 Lightning 线。
- 已安装：`usbutils`（`lsusb`）、`libusb-1.0`（pongoterm 依赖）。
- 构建产物（见下）。

构建依赖（从源码构建时才需要）：

```bash
sudo apt install \
  build-essential git curl tar cpio rsync bc bison flex file unzip patch \
  bzip2 xz-utils python3 perl wget libncurses-dev libssl-dev \
  device-tree-compiler gcc-aarch64-linux-gnu \
  pkg-config libusb-1.0-0-dev libturbojpeg0-dev shellcheck
rustup target add aarch64-unknown-none-softfloat
```

## 准备产物

需要的四个文件都在 `artifacts/` 下：

| 文件 | 用途 |
|---|---|
| `artifacts/palera1n` | checkm8 利用器（palera1n v2.4）|
| `artifacts/Pongo.bin` | PongoOS 载荷（A7–A11 通用）|
| `artifacts/pongoterm` | PongoOS 交互终端 |
| `artifacts/m1n1-linux-buildroot-pongo-n56.bin` | N56 引导载荷 |

```bash
# 从源码构建（bootstrap 拉取内核/m1n1/PongoOS，再逐个编译）
make bootstrap
make m1n1            # 构建 m1n1.bin（需 Rust）
make kernel          # 构建 Image.gz + t7000-n56.dtb（4K config）
make rootfs          # 构建 Buildroot rootfs

# 组装 N56 payload（build-payload.sh 在本分支默认已指向 t7000-n56.dtb）
scripts/build-payload.sh
```

`build-payload.sh` 默认输出 `artifacts/m1n1-linux-buildroot-pongo.bin`；
本仓库已经为 N56 生成了带 `-n56` 后缀的版本。若要自定义输出名或启动参数：

```bash
OUT=artifacts/m1n1-linux-buildroot-pongo-n56.bin \
BOOTARGS="console=tty0 nokaslr fbcon=nodefer consoleblank=0" \
  scripts/build-payload.sh
```

## 刷机步骤

### 1. 进入 DFU 模式

iPhone 6 Plus 用 **电源键 + Home 键**（不是 iPhone 7 的音量下）：

1. 同时按住 **电源键 + Home 键** 8 秒。
2. 松开电源键，继续按住 **Home 键** 5 秒。
3. 屏幕保持**黑屏**（亮着是恢复模式 Recovery，不是 DFU）。

确认 DFU：

```bash
lsusb | grep 05ac
# Bus 003 Device 036: ID 05ac:1227 Apple, Inc. Mobile Device (DFU Mode)
```

### 2. 打 checkm8 进入 PongoOS

#### 2a. 主机准备（关键，AMD 主机必看）

本项目在一台 **AMD Ryzen 9 5950X** 上验证。这台机器有个反直觉的坑：

- checkra1n/palera1n 需要 `apple_mfi_fastcharge` **保持加载**才能检测 DFU 设备。
  卸载它会卡在 "Waiting for DFU mode devices" 永远进不去。
- `fwupd` 守护进程会抢着访问 DFU 设备、干扰 checkm8 的 UaF race，**必须先停掉**。

```bash
# 1) 确保 mfi_fastcharge 加载（不要运行 fix-usb-driver.sh，那个是黑名单卸载它）
sudo modprobe apple_mfi_fastcharge

# 2) 停掉 fwupd，消除竞争
sudo systemctl stop fwupd fwupd-refresh.timer

# 3) 确认没有残留的 palera1n/checkra1n 进程（竞争进程会导致 ret -110 卡死）
ps aux | grep -iE 'palera1n|checkra1n' | grep -v grep
```

> 注：`scripts/fix-usb-driver.sh` 会把 `apple_mfi_fastcharge` 写进 modprobe 黑名单并卸载。
> 这在本 AMD 主机上是**反效果**；它适用于那些 checkra1n 需要卸载该模块的 Intel 主机。
> 若你在别的机器上卡在 DFU 检测，再考虑用它。

#### 2b. 运行 palera1n

```bash
sudo artifacts/palera1n -p -k artifacts/Pongo.bin
```

`-p` 进入 PongoOS，`-k` 指定 Pongo 镜像。设备会反复断开/重连、dmesg 里刷出
`USBDEVFS_CONTROL ... ret -110` —— 这是 checkm8 UaF race 的正常重试，不是错误。

成功后设备以 PongoOS 枚举：

```bash
lsusb | grep 05ac
# Bus 003 Device 046: ID 05ac:4141 Apple, Inc. PongoOS USB Device
```

### 3. 发送 payload 并引导

```bash
printf '/send artifacts/m1n1-linux-buildroot-pongo-n56.bin\nbootm\n' \
  | sudo timeout 180 ./artifacts/pongoterm
```

预期输出：

```
pongoOS 2.6.3
Running on: Apple A8 (T7000)
Uploaded 10047282 bytes
USB error: LIBUSB_ERROR_IO        ← 正常，m1n1 接管了 USB
```

`LIBUSB_ERROR_IO` 不是错误——`bootm` 之后 m1n1 接管 USB 控制器，pongoterm 自然断连。

### 4. 验证

等设备枚举为副屏 gadget：

```bash
lsusb | grep 303a
# Bus 003 Device 048: ID 303a:2986 xfz1986 iphoneudisp0_R1080x1920_Ejpg4_Fps30_Bl4000
```

product string 里的 `R1080x1920` 是 6 Plus 原生分辨率（由 `S99usbdisp` 自动检测），
`Fps30` 是目标帧率。手机屏幕此时显示 udisp 日志，最后一行是 `udisp bound to ...`。

## 副屏使用

### Linux 主机（DRM 驱动）

```bash
make -C host/linux-driver
sudo insmod host/linux-driver/xfz1986_udisp.ko
ls -l /dev/dri
```

随后用任意 Wayland/X compositor 把 `303a:2986` 对应的 DRM 卡作为输出。

### 测试帧（不需要驱动）

```bash
make -C host udisp-send
sudo ./host/udisp-send                # RGB565 1080x1920 色条
sudo ./host/udisp-send -n 1           # 只发一次
sudo ./host/udisp-send frame.jpg      # 发送 JPEG
```

若报 `claim interface 0: LIBUSB_ERROR_BUSY`，说明内核 `xfz1986_udisp` 模块还绑在
interface 0 上，先解绑：

```bash
echo "3-1:1.0" | sudo tee /sys/bus/usb/drivers/xfz1986_udisp/unbind
```

## 获取 shell（调试）

默认副屏模式没有网络/shell。要登录手机，用带 `udisp=debug` 的启动参数重新打包 payload：

```bash
BOOTARGS="console=tty0 nokaslr fbcon=nodefer consoleblank=0 udisp=debug" \
OUT=artifacts/m1n1-linux-buildroot-pongo-n56.bin \
  scripts/build-payload.sh
```

重新引导后设备枚举为 `05ac:4142` 的 NCM debug gadget，主机会多一张网卡：

```bash
sudo dhclient usb0        # 或手动 ip 172.16.42.2/24
telnet 172.16.42.1        # root shell（/bin/sh）
```

`udisp=composite` 则保留显示并额外挂 NCM（telnet 同一个地址）。

## 故障排查

| 症状 | 原因 / 处理 |
|---|---|
| palera1n 卡在 "Waiting for DFU" | AMD 主机上 `apple_mfi_fastcharge` 被卸载了 → `sudo modprobe apple_mfi_fastcharge` |
| 一直 `ret -110` 不前进 | 有残留 checkra1n/palera1n 进程，或 `fwupd` 在抢设备 → 杀干净、停 fwupd |
| 屏幕亮着（不是黑屏） | 进的是 Recovery（`05ac:1281`）不是 DFU（`05ac:1227`），重按组合键 |
| 设备重新回到 DFU 而不是 PongoOS | checkm8 没成功；重跑 palera1n，先确认 mfi 模块与进程状态 |
| `claim interface 0: BUSY` | 内核 `xfz1986_udisp` 占着接口 → 手动 unbind（见上）|
| `USB error: LIBUSB_ERROR_IO` | 正常现象，见步骤 3 |

## 硬件支持范围

Hoolock Linux 对 A8 只做了「能引导 + 显示 + USB」的最小外设集：

- ✅ CPU、内存、显示（simple-framebuffer + 背光）、USB 2.0 device、PMIC（RTC/NVRAM）、
  GPIO 按键、UART console、cpufreq。
- ❌ NAND（A8 是专有控制器，无驱动）、GPU、触摸、Wi-Fi/蓝牙、基带、摄像头、音频、
  NFC、Touch ID、以及全部传感器。

详见 `architecture.md`。NAND 在 A8 上无解（苹果从 A9 起才用 NVMe 存储），
这就是为什么本机只能跑 initramfs、无法持久刷入。
