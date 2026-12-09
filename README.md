# ESP32 Micro Retro

ESP32-S3 N16R8 + ST7789 240×240 SPI + SD 的 retro-go 掌机软件。

开发中，尚未上板验证，不保证 GBA 60 帧。GB/GBC/NES/SNES 来自 retro-go；GBA 使用 gpSP Xtensa JIT 实验性应用层。

- [调研与来源](docs/research.md)
- [接线与上板验收](docs/hardware.md)
- [测试记录](docs/testing.md)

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
