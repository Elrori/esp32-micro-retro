# ESP32 Micro Retro

ESP32-S3 N16R8 + ST7789 240×240 SPI + SD 的 retro-go 掌机软件。

开发中，已在 ESP32-S3 N16R8 上验证 GBA 启动和 USB 手柄，帧率随游戏和场景变化。GB/GBC/NES/SNES 来自 retro-go，GBA 使用 gpSP Xtensa JIT 实验性应用层。

- [调研与来源](docs/research.md)
- [接线与上板验收](docs/hardware.md)
- [测试记录](docs/testing.md)

## 1.3 寸无 CS 引脚 ST7789 接线

当前固件默认适配没有引出 CS 引脚的 ST7789 SPI 屏幕：`RG_GPIO_LCD_CS` 设置为 `-1`，ESP-IDF 不会驱动 LCD CS。此模式要求屏幕模组已经在板上将控制器 CS 固定为有效电平（通常是接地/低电平），使屏幕始终处于选中状态。

| ST7789 模块引脚 | ESP32-S3 |
|---|---|
| GND | GND |
| VCC | 3.3V（以模组规格为准） |
| SCL / SCK | GPIO12 |
| SDA / MOSI | GPIO11 |
| RES / RESET | GPIO13 |
| DC | GPIO9 |
| BL / BLK | GPIO14 |
| CS | 不接；由模组板上的电路固定为低电平 |

注意：

- 这里的 SDA 是 SPI MOSI，不是 I²C SDA。
- **刷机前确认模块的 CS 确实在 PCB 上拉低或固定为有效电平。** 仅仅没有把 CS 引脚引出来，并不能保证它没有悬空。若模组有 CS 焊盘/测试点，应查原理图或用万用表确认。
- 若你的屏幕实际引出了 CS，不能直接使用当前无 CS 配置；应将 `RG_GPIO_LCD_CS` 改回实际连接的 GPIO（默认接线方案为 GPIO10），并连接 CS。
- 屏幕逻辑电平应为 3.3V；VCC 是否可接 5V 取决于具体模组是否带稳压和电平转换。

## USB 键盘与 GBA 帧率测试

可以不接实体按键。使用 ESP32-S3 原生 USB Serial/JTAG 口（GPIO19/20，VID:PID 为 `303A:1001`），板载 USB 转 UART 口只能看日志。保留现有 LCD 和 SD 接线，SD 卡用 FAT32，游戏放到 `/roms/gba/游戏名.gba`。

1. 使用含 USB 手柄支持的合并镜像（`.img`，刷写起始地址 `0x0`，会覆盖原固件）。刷写前断开上位机并关闭串口监视器。
2. Windows 打开 `out/MicroRetroPad.exe`。也可用带 Tk 的 Python 执行 `python -m pip install pyserial` 和 `python tools/usb_pad.py`。
3. 选择原生 USB 串口，点“连接”。看到“板端已确认手柄”后用方向键选 GBA 和游戏，按 X 确认。若切换窗口后没有响应，点一下按键说明并切换到英文输入法。应用重启时会尝试重连同一端口，端口号改变时请断开、刷新并重新选择。

| 电脑键盘 | 手柄 |
|---|---|
| 方向键 | 十字键 |
| X / Z | A / B |
| A / S | L / R |
| Enter / Backspace | Start / Select |
| Esc / F1 | Menu / Option（依应用而定） |

启动游戏后每 5 秒更新一次。模拟 FPS 接近 59.73 表示接近原机速度。提交 FPS 是每秒交给显示任务的帧数，不能直接代表 LCD 实际刷新率。“未提交”是本次采样期间显示任务忙而跳过的帧数。退出游戏菜单会重新计时。启动器的调试 FPS 不参与统计。“导出 CSV”保存本次打开上位机以来的所有 GBA 样本，建议每个游戏单独启动一次上位机。

USB 输入在 Retro-Go 的 10 ms 轮询任务中与 GPIO 输入合并。上位机在按键变化时立即发送，另每 50 ms 补发完整状态。每包四字节，依次为 `0xFE`、按键掩码低 7 位、再高 7 位、两段与 `0x55` 的异或值。位号沿用 `rg_key_t`。失焦发送全松开，连续 250 ms 没有有效包时固件清空 USB 输入。运行 `python tools/test_usb_pad.py` 可做离线测试。

## 模拟器差分音频（GPIO47 / GPIO42）

GBA 与 Retro-Core 默认使用 I2S0 硬件 PDM。按 **F1 → Audio out**，用左右键切换 PDM 和 Dummy（停止输出），按 Z 返回。Volume 控制音量。启动器保持静音。测试前建议先降低音量。

- 断电后拆除旧单端接地线，按 `GPIO47 ─ 470 Ω ─ 无源压电片 ─ 470 Ω ─ GPIO42` 接线。**压电片两端均不接地**，GPIO41 留空。确认压电片额定电压适用。
- GPIO 矩阵把同一路 PDM 信号反相送到 GPIO42，无需增加逐样本运算。静音或音量为零时两脚拉低。3.3 V 供电时两脚之间理想空载摆幅为 6.6 Vpp，实际响度取决于压电片、串联电阻和安装方式。
- **4 Ω 或 8 Ω 动圈喇叭不能直接接 GPIO。** 动圈喇叭需配合适的功放和滤波电路。不要把 GPIO42 当作功放地线。
- Retro-Core 按音频采样数控制速度。GB、GBC、NES、SNES、Master System、Game Gear、ColecoVision 和 Lynx 默认 32000 Hz，PC Engine 为 22050 Hz，Game & Watch 为 32768 Hz。SNES 根据 50/60 Hz 分配每帧采样数。超过 48000 Hz 的快进模式会隔点取样。
- Retro-Core 每约 5 秒在串口日志中输出 `core`、`rate`、`peak`、`underruns`、`discarded`、`dma_blocks`。`peak` 表示混音后的峰值，静音画面可能为零。32 kHz 下每 5 秒约 625 个 DMA 块。上位机的帧率面板和 CSV 仍只统计 GBA。
- gpSP 输出 32768 Hz 双声道 PCM，整数混音后写入 2048 点单声道环形缓冲。DMA 使用 4 × 256 点。首次积累 768 点再播放。缓冲满时丢弃多余采样，欠载时对缺失部分补零。游戏持续低于满速时可能听到断音。
- GBA 上位机每约 5 秒记录驱动名、每模拟帧平均提交耗时（微秒，不含 DMA 中断和核心合成）、欠载块数、丢弃采样数和 DMA 完成块数。PDM 正常时每秒约 128 块。更换 ESP-IDF 后应复测采样时钟，当前分频针对 ESP-IDF 5.4.2 和 ESP32-S3。

## TODO · GBA 动态跳帧

- [ ] 增加可关闭的自动跳帧，优先维持 GBA 原生模拟速度（约 59.73 FPS）。目前只在显示任务忙时放弃提交，已经完成的渲染仍消耗 CPU。
- [ ] 当模拟持续落后于目标时，在核心内跳过部分画面渲染，继续执行 CPU、定时器、输入、音频和必要的图形时序。先限制为最多连续跳 1 帧，负载恢复后自动回到逐帧渲染。仅显示提交变慢时保留现有策略。
- [ ] 用同一游戏、同一场景对比开关前后的模拟 FPS、渲染 FPS、提交 FPS、主动跳帧数、显示忙丢帧数和音频欠载。若跳过渲染后仍无法满速，记录实际模拟速度。

## 构建

```sh
git clone --recurse-submodules https://github.com/Elrori/esp32-micro-retro.git
cd esp32-micro-retro
# 安装 ESP-IDF v5.4.2 并执行 install.sh esp32s3
. ~/esp/esp-idf-v5.4.2/export.sh
bash tools/build.sh
```

覆盖层位于 boards/ 与 firmware/，构建脚本将锁定依赖复制至 build/retro-go，再应用覆盖。修改覆盖层后需重新生成构建树。不要在 upstream/ 内编辑。

SD 使用 FAT32，ROM 放在 roms/gb、roms/gbc、roms/nes、roms/snes、roms/gba。本仓库不含商业 ROM。

### GBA 文件与解压缓存

启动器列出 `.gba` 文件，推荐直接放入解压后的 ROM。如果扩展名为 `.gba` 的文件实际是 ZIP，GBA 应用会按文件头识别并提取其中唯一的非隐藏 `.gba`，忽略 macOS 的 `._` 文件和 `__MACOSX` 目录。遇到多个游戏、加密包或无效文件时会提示并返回启动器。ROM 上限为 32 MiB。

首次解压需要 SD 卡有足够空间，进度达到 100% 后还要读取游戏。通过 CRC、大小和文件头检查的 ROM 缓存在 `/retro-go/cache/gba/`，下次启动按 CRC 和大小复用。游戏存档仍沿用原文件名。退出游戏并断电后可以删除该目录中的缓存以释放空间或重新解压。

上游软件许可证分别保留；本项目新增代码 GPL-2.0-or-later。具体核心和第三方代码以各自声明为准。
