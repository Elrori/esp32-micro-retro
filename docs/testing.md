# 测试记录

日期：2026-12-09。平台：Windows + WSL1 Ubuntu 22.04，ESP-IDF v5.4.2，Xtensa GCC 14.2。

## 已完成

- launcher、retro-core（含 GB/GBC/NES/SNES）、gbsp 三个应用编译链接及完整镜像打包。
- Xtensa JIT encoder 与真实汇编器逐字节比较：seed 1、42、2026，每组 126402 字节相同，0 失败。
- 固件验证脚本检查实际镜像内的分区边界、应用内容、16 MB 容量及 launcher 首启动顺序。
- 固定 CPU 240 MHz、Octal PSRAM 80 MHz、32 KB I-cache、64 KB D-cache；GBA 主任务在核 0，渲染在核 1。

## 未完成

QEMU esp_develop 9.2.2 已下载，但在本机 WSL1 执行 --version 即触发 GLib g_quark_init 断言；没有运行成功，因此没有 QEMU 运行通过结论。可在 Linux/WSL2 使用 upstream/xtensa-jit/test/xjit-test 和 gbajit-test 继续验证。

## 2026-12-12 · Retro-Core 单线音频实测

在 ESP32-S3 上从 SD 卡启动 NES、GB、GBC 和 SNES 游戏，检查 PDM 初始化、串口混音峰值和 DMA 计数。32 kHz 下每 256 个采样产生一次 DMA 回调，每秒应约 125 次。NES 和 GB 各两个采样窗口均无欠载。GBC 两个窗口分别欠载 3 块和 1 块。SNES 高负载场景仍出现欠载，可能断音。模拟帧率包含跳过渲染的帧。

尚未在 Game & Watch、Master System、Game Gear、ColecoVision、PC Engine 和 Lynx 上运行游戏验证音频。未做 GPIO 波形测量或扬声器听测，存档断电恢复仍待验证。

## GBA 测试

GBA 使用独立帧周期调度，支持 GPIO47 / GPIO42 差分 PDM 和 Dummy 对照测试。ROM 分页使用上游基础实现，尚未加入优化读取回调。启动器只列出 .gba，GBA 应用会识别其中实际为 ZIP 的文件。尚无自动崩溃回退或兼容性白名单。

### GBA 文件识别回归测试

- 用普通 .gba 启动，确认直接读取原文件。将包含单个游戏和 macOS 隐藏元数据的 ZIP 以 .gba 文件名放入游戏目录，确认首次解压显示进度并识别正确的游戏代码，再启动应出现 `GBA cache hit`。
- 用空文件、无效文件头、多个游戏的 ZIP 和 CRC 错误的 ZIP 测试（测试前确保无对应缓存）。预期出现错误提示，确认后返回启动器，不进入动态翻译器，不写入游戏存档。

GBA 日志 MICRO_RETRO 包含 emu_fps、submitted_fps、dropped、internal_free、psram_free，以及 audio、submit_us、underruns、discarded、dma_blocks。submitted_fps 是显示任务接受的帧数，无法据此判断面板有无撕裂。P95/P99 和 SD 缺页统计待补齐。

GitHub Actions 提供相同构建和编码器测试，远端执行结果以 Actions 页面为准。
