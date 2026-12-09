# 软件调研与决策（2026-12-09）

硬件已确认：ESP32-S3 N16R8 开发板、ST7789 240×240 SPI 屏、SD 卡槽。具体开发板型号、屏幕偏移/色序/背光接法、按键和音频硬件尚未确认。

## 结论

GB/GBC/NES 以原机满速为目标；GBA 采用 gpSP Xtensa JIT，针对游戏验证 55–60 FPS，不能承诺全游戏；SNES 按游戏分级，上游明确标记 slow。

GBA 原生 240×160 居中，上下各 40 像素黑边。单线 SPI RGB565 40 MHz 传有效区域需 15.36 ms，理论上限 65.10 FPS；全屏需 23.04 ms，上限 43.40 FPS。80 MHz 是待实测选项，并非所有 ST7789 模组保证支持。

## 来源与证据边界

- https://github.com/ducalex/retro-go ：多机种框架，主线没有 GBA。
- https://github.com/ashkan89/xtensa-68000-dynarec ：公开 gpSP ARM/Thumb→Xtensa JIT、可执行 PSRAM 映射、双核渲染。
- https://github.com/ashkan89/xtensa-68000-dynarec/blob/main/docs/gba.md ：作者实机 Sonic 58.8 模拟/54.5 显示 FPS；Metal Slug 55.7/55.6；TMNT 59.5/58.7；Mario Kart 比赛 44–51；NFS 回退解释器约 13。不能解读成全部游戏 60 帧。
- https://github.com/ashkan89/xtensa-68000-dynarec/blob/main/docs/performance.md ：作者平台 N16R8 240 MHz，ILI9488 20 MHz 8 位并口，非本项目 SPI 屏。三缓冲、热点 IRAM、VRAM 副本是重要优化。
- 作者引用 pjcau/retro-go 和 pjcau/esp32-emu-turbo 本次返回 404。因此本仓库自行实现应用层，不能直接继承作者整机性能结论。
- https://github.com/maskofsin/Retro-Go-Katarina ：block interpreter 集成参考，作者称部分 16 MB ROM 实玩 30–35 FPS，标题画面 60 FPS 不代表实玩。
- https://github.com/Chaeng3/retro-go_chaeng ：中文界面、S3 硬件参考。
- https://github.com/AshrafHanyy/GameBoy-ESP32-S3 ：N16R8 硬件参考。
- P4 后备方案：https://github.com/midworld/gpsp-esp32 与 https://github.com/andjiang0083/retro-go-tab5 。RV32 JIT 不适用于 S3。

## 实施选择

锁定上游为 git submodule，覆盖层生成独立 build/retro-go，避免修改上游。LCD SPI2，SD SPI3；先采用 SD SPI 以适配普通卡槽，SDMMC 后续视接线验证。不开 Wi-Fi。未确认音频硬件，默认无物理音频输出，仍运行音频模拟。不能据此报告有声性能。

N16 是 Flash，R8 是 PSRAM，不能把 16 MB 误作运行内存。大 ROM 使用核心现有缓存/分页；4 MB ROM 缓存预算仍需测量实际分配量、SD 缺页与卡顿。不能假设高速 SD 消除随机读取延迟。

保留 JIT 的 IRAM 热点和 PSRAM 可执行映射。先验证集成正确性，再调优异步显示、读取回调与缓存。当前不实现自动崩溃回退解释器，不应把上游整机功能当成本仓库已有功能。

## 验收

分开测模拟速度、提交显示帧率、实际屏幕呈现、跳帧、音频欠载、SD 缺页、P95/P99 帧时间。QEMU 可验证指令/运行功能，不用于推断真实 FPS。指定游戏关卡连续 10–15 分钟，覆盖切场景、存档与声音。PAL NES 约 50 Hz 属于正常；GBA 约 59.7275 Hz。
