# ESP32 Micro Retro

ESP32-S3 N16R8 + ST7789 240×240 SPI + SD 的 retro-go 掌机软件。

开发中，尚未上板验证，不保证 GBA 60 帧。GB/GBC/NES/SNES 来自 retro-go；GBA 使用 gpSP Xtensa JIT 实验性应用层。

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

SD 使用 FAT32，ROM 放在 roms/gb、roms/gbc、roms/nes、roms/snes、roms/gba。GBA 仅接受解压后的 .gba。本仓库不含商业 ROM。

上游软件许可证分别保留；本项目新增代码 GPL-2.0-or-later。具体核心和第三方代码以各自声明为准。
