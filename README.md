# Godox-C3-IT30PRO（ESP32-C3 SuperMini 神牛无线引闪控制器）

基于一块几块钱的 **ESP32-C3 SuperMini（4MB Flash）** 硬件直驱 2.4GHz I/Q 射频，无线引闪并远程调参 **神牛 iT30 Pro** 及 Godox X 系统闪光灯（同时完整保留上游 Waveshare ESP32-S3 触摸墨水屏目标支持）。

> 本仓库基于 [YuchanHu/Godox-S3-Trigger](https://github.com/YuchanHu/Godox-S3-Trigger) 移植与扩展，遵循 **GPL-3.0-or-later** 开源协议。
>
> **本项目仅用于学习、协议研究与实验。使用者须遵守所在地无线电管理法规，确认频段、发射功率、杂散和设备使用条件，取得所需许可后开展实验。**

---

## 📸 测试成品展示

![ESP32-C3 SuperMini 引闪器测试成品安装在 Sony ZV-E10 热靴上的实拍](docs/images/godox-c3-hotshoe-test.jpg)

ESP32-C3 SuperMini 引闪器安装在 Sony ZV-E10 热靴上的实拍，展示开发板、电池和热靴接线的实物布局。

---

## ✨ ESP32-C3 SuperMini 新增核心特性

1. **📸 相机热靴机械快门极速同步引闪（Sony ZV-E10 等实测通过）**
   - **`GPIO4` 接热靴中心触点（X-Sync）**，**`GND` 接热靴金属侧边地**（内部已启用上拉与下降沿 IRAM 中断 + 触点释放消抖）。
   - 热靴待命期间每 `950ms` 自动发送 `PREPARE` 保活，快门闭合瞬间零 DSP 直接发射预置波形：**首包 `3.45ms`、3 连发 `6.01ms` 内完成**，稳定跑进索尼 ZV-E10 `1/160s`（`6.25ms`）机械快门全开窗口。
   - **板载 `BOOT` 键（`GPIO9`）一键双模切换**：
     - **短按**：切换「📸 相机热靴待命模式（蓝灯 `GPIO8` 常亮，每次快门引闪闪烁反馈）」⇄「📶 蓝牙/网页调参模式（蓝灯熄灭，自动恢复 BLE 广播）」。
     - **长按（≥0.55s）**：立即无线试闪一次。
2. **📱 免安装单文件 Web 控制台（[`web/index.html`](./web/index.html)）**
   - 同时支持 **Web Bluetooth（手机/电脑 Chrome/Edge 蓝牙无线连接 `Godox-C3`）**、**桌面端 WebSerial** 以及 **安卓手机 OTG 免 App 直连（WebUSB 自动兼容层）**。
   - 若开启仓库 GitHub Pages，手机 Chrome 可直接通过 HTTPS 在线访问：`https://sakura2222.github.io/Godox-C3-IT30PRO/web/`。
   - 支持远程修改频道（`CH1–32`）、无线 ID（`OFF / 01–99`）、组别（`ALL / A–E`）、手动功率（`1/128` ~ `1/1`）、推送功率至灯屏（`sync`）及远程试闪。
3. **🔍 免触碰主动轮询寻灯 + 7 步二分法秒锁未知非 0 ID**
   - 闪光灯只需保持在 **`RX`（无线从属接收）模式**，全程无需触碰闪光灯屏幕或按键：
     - **全 ID 通杀轮询（`prange`）**：单频道一次性批量横扫全部 100 个 ID（`OFF + 01~99`），逐频道试闪寻灯；
     - **7 步二分折半定位**：看到闪光灯亮起点击锁定后，自动折半范围（`50 → 25 → 12 → 6 → 3 → 2 → 1`），约 10 秒精准找出未知非 0 ID 并同步为主控参数。
4. **📡 纯定点整数 FFT + GFSK 空中信号扫描与群闪（`JOINT`）**
   - 针对无硬件 FPU 的 ESP32-C3 将 9 窗 FFT 与鉴频器全部重写为 32 位定点整数运算，单帧解码从 `152ms` 降至 **`5.5ms`（提速 28 倍）**，支持捕获外部 `TX` 主控引闪器信号及多组合群闪。

---

## 🔌 ESP32-C3 SuperMini 硬件接线与刷入

### 1. 热靴与板载引脚定义

| ESP32-C3 SuperMini 引脚 | 连接目标 / 功能 |
| --- | --- |
| `GPIO4` | 相机热靴中心触点（X-Sync 快门同步，接地触发） |
| `GND` | 相机热靴金属底座外壳（共地） |
| `GPIO9`（板载 `BOOT`） | 短按：切换热靴待命 ⇄ 蓝牙调参；长按：立即试闪 |
| `GPIO8`（板载蓝灯） | 常亮：热靴极速待命；灭：蓝牙空闲；快闪：正在发射/扫描 |
| `USB-C` | 5V 供电（充电宝/机身供电）或连接电脑串口 / WebSerial |

### 2. 编译与烧录（ESP-IDF v5.5.x）

```powershell
# 构建 ESP32-C3 固件并自动校验 RF SRAM 内存边界 (0x3fca0000..0x3fcc0000)
./tools/build.ps1 -IdfPath C:\tools\esp-idf-v5.5.4 -Target esp32c3

# 烧录至串口（将 COM6 替换为实际端口）
python -m esptool --chip esp32c3 -p COM6 -b 921600 --before usb_reset --after hard_reset write_flash "@build_c3/flash_args"
```

### 3. 打开网页控制台

使用本地 HTTP 服务（或托管至 HTTPS / GitHub Pages）在桌面端或 Android **Chrome / Edge** 打开 `web/index.html`：

```powershell
python -m http.server 8088 --directory web
# 浏览器访问 http://localhost:8088
```

---

## 原生墨水屏版本说明（ESP32-S3 上游兼容）

用一块触摸墨水屏 ESP32-S3 控制神牛闪光灯，支持单个 CH / ID 的连续引闪，以及扫描现场引闪信号后的多组合共同引闪。射频收发使用 ESP32-S3 内置硬件。

适配 Waveshare ESP32-S3-ePaper-1.54 的 200 × 200 触摸屏设备（构建时传 `-Target esp32s3`）。

![实际固件 UI，依次为主菜单、引闪控制、频道编辑、共同引闪、信号接收、运行计数](docs/images/overview.png)

图片由当前固件的 C 渲染函数和内嵌字体直接生成，各页面为原生 200 × 200 像素。参数、电量和扫描组合使用示例状态。复现方法见 [UI 图片说明](docs/images/README.md)。

## 功能

| 功能 | 用途 |
| --- | --- |
| [引闪控制](docs/user-guide.md#single) | 设置 CH、Group、ID、功率、次数、间隔，按 BOOT 执行有限次数群闪 |
| [共同引闪](docs/user-guide.md#joint) | 解析现场引闪器的 CH / ID，按统一参数依次触发多个已存组合 |
| [手动添加](docs/user-guide.md#manual) | 自定义多个 CH / ID，支持 OFF、去重及持久保存 |
| [信号扫描](docs/user-guide.md#scan) | 自动轮转覆盖 CH1–32，识别 ID OFF / 1–99，最多保存 32 个组合 |
| [触摸编辑](docs/user-guide.md#parameters) | 数字键盘与选项按钮，参数和组合保存到 NVS |
| [波形缓存](docs/user-guide.md#preparation) | 参数变化后预先计算波形，显示当前准备操作与进度 |
| [屏幕状态](docs/user-guide.md#display) | 局部刷新、执行计数、停止操作、电压估算电池百分比 |
| [电源管理](docs/user-guide.md#power) | 功能页按 PWR 返回主菜单，主菜单再次按 PWR 清白屏休眠 |
| [串口诊断](docs/user-guide.md#console) | 配置参数、查看状态、固定频道接收、导出 IQ 日志 |

共同引闪使用单路射频依次发送各组合，组合间存在时间差。TEST 会触发相同 CH / ID 的灯，Group 选择功率配置对象，ALL 会给 A–E 分别设置功率。

## 硬件与验证范围

- 已使用 Waveshare ESP32-S3-ePaper-1.54，200 × 200 墨水屏、FT6336 触摸、BOOT / PWR 按键。
- 已核验 ESP32-S3-PICO-1，8MB Flash、8MB Octal PSRAM。默认 Flash DIO / 40MHz、PSRAM 40MHz、CPU 240MHz。
- 用户已确认能触发 **Godox V850II**。其他 Godox X 灯具和引闪器需要分别实测。
- 私有 PHY 集成强制使用 **ESP-IDF v5.5.5**。

32 个 CH 和两套频率表已通过离线回放。v0.6.3 真实空中自动扫描验证了 **CH14 / ID OFF**，一次 60 秒测试约 7 秒发现候选、10.6 秒完成确认，6595 次采样、0 次采样错误。其余频道、距离和干扰环境的实际延迟仍需验证。该空中接收记录来自 v0.6.3；新增手动组合与 PWR 导航通过主机测试，尚待实机验证。

## 构建与刷入

安装并激活 [ESP-IDF v5.5.5](https://github.com/espressif/esp-idf/tree/v5.5.5) 开发环境，在项目目录执行。

```sh
idf.py set-target esp32s3
idf.py build
python tools/check_elf.py build/Godox-S3-Trigger.elf --waves components/godox_waveform/waves
idf.py -p YOUR_PORT flash monitor
```

将 `YOUR_PORT` 替换成已核实的设备端口，例如 Windows 的 `COM5` 或 Linux 的 `/dev/ttyACM0`。Windows 的 ESP-IDF PowerShell 也支持 `./tools/build.ps1`，会构建并检查 RF 内存保留区域。

工程包含构建必需的驱动、字形和波形资源。首次刷入应使用完整的 `flash` 命令写入分区表与应用。分区要求 8MB Flash，见 [partitions.csv](partitions.csv)。

应用产物为 `build/Godox-S3-Trigger.bin`。`components/godox_waveform/waves/` 下的 `.bin` 是 I/Q 数据资源。

## 上手使用

每项功能的操作步骤及对应固件界面见 **[功能操作图解](docs/user-guide.md)**，包括全部参数编辑、接收、组合管理、共同引闪、准备进度、停止重播、电量、休眠与串口操作。

### 引闪控制

1. 在灯具上设置 CH、Group、ID。旧灯具没有 ID 选项时使用 OFF。
2. 主菜单进入「引闪控制」，触摸卡片修改参数，使控制器 CH / ID 与灯具匹配。
3. 初次可用 CH08、Group A、ID OFF、1/128 功率、3 次、1000ms 间隔进行观察。
4. 等待参数准备完成后按 **BOOT** 开始。运行中再次按 BOOT 或触摸底部停止。

| 参数 | 范围 |
| --- | --- |
| CH | 1–32 |
| Group | ALL、A–E |
| ID | OFF、1–99 |
| 功率 | 1/128 至 1/1，整档 |
| 次数 | 1–999 |
| 间隔 | 1–60000ms |

间隔是软件请求的发送节拍。灯具回电、射频准备和多组合发送都会影响实际闪光时间，过短时可能显示「延迟」。设备没有灯端确认，屏幕计数表示已经下发的次数。

### 共同引闪

1. 已知 CH / ID 时，进入「共同引闪 → 已存 → 手动添加」，编辑并添加组合；可连续添加多个目标。
2. 需要发现未知组合时，点击「接收信号」，按以下流程扫描。
2. 依次让现场真实引闪器发送 TEST。接收持续到手动停止，最长 2 分钟。
3. 确认的 CH / ID 组合会进入列表并保存。「已存」入口支持查看、翻页和清空。
4. 返回共同引闪页面，设置统一功率、次数、间隔和功率配置组，按 **BOOT** 执行。

扫描需要捕获真实发出的信号，双采样率确认会等待重复信号。四缓冲 PSRAM 队列让采样和解析并行，快照及换频仍有接收空档。

电池百分比根据电压估算。功能页按 PWR 停止任务并返回主菜单，在主菜单再次按 PWR 进入白屏休眠，随后按 PWR 唤醒。

## 串口与日志

```text
status
plan
set ch 8
set group ALL
set id OFF
set power 1/128
set count 3
set interval 1000
prepare
stage
stop
```

`stage` 执行引闪控制配置，`stop` 停止任务。`scan` 自动扫描，`scan 14` 固定接收 CH14，`rx_dump` 导出保留的 IQ。旧诊断 `fire [gap_ms]` 固定 CH08 / ID OFF，发送两份 TEST；`dryrun [gap_ms]` 输出离线计划。

关闭其他串口监视器后，可将扫描过程和完整 IQ 直接保存到文件。

```powershell
./tools/capture_rx_log.ps1 -Port COM5 -Seconds 60
```

跨平台可用 `python tools/capture_rx_log.py --port YOUR_PORT --seconds 60`，需要额外安装 `pyserial`。详见 [日志导出](docs/capture_rx_log.md)。

## 结构与开发

| 目录 | 内容 |
| --- | --- |
| `main/` | 启动与串口控制台 |
| `components/` | 协议、波形、RF 收发、任务控制、触摸和屏幕渲染 |
| `assets/` | 秋叶字体、Spleen 点阵字体及许可证 |
| `third_party/` | 固定版本驱动、来源与许可 |
| `tools/` | 构建检查、波形生成、实际 UI 配图生成和日志导出 |
| `tests/` | 主机回归及真实 IQ 夹具 |
| `docs/` | 当前说明和历史验证记录 |

当前版本通过 116 项主机测试与 ESP-IDF v5.5.5 构建。可选上游研究源码缺失时，3 项对比测试会明确跳过。开发与图片复现方法见 [开发说明](docs/development.md)，验证范围见 [当前记录](docs/validation-current.json)。

## 许可与致谢

项目代码采用 **GPL-3.0-or-later**，见 [LICENSE](LICENSE)。秋叶字体采用 SIL OFL 1.1，Spleen 采用 BSD-2-Clause，Waveshare EPD 数据表保留原 MIT 许可。

感谢 whstudio123/esp32-iq-tx、ESPARGOS/esp-sdr 以及 Godox 协议研究者。固定提交、修改范围和完整归属见 [第三方说明](third_party/README.md)。

私有射频接口的发射功率、杂散和地区无线法规符合性需要在实际硬件上评估。Godox 与相关产品名称归各自权利人所有。
