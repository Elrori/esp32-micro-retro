"""Materialize pinned upstream sources plus our overlay in an ignored build tree."""
from pathlib import Path
import shutil
ROOT = Path(__file__).resolve().parents[1]
DEST = ROOT / "build" / "retro-go"

def install_usb_pad():
    source = Path("components/retro-go/rg_input.c")
    text = (ROOT / "upstream/retro-go" / source).read_text()
    hooks = {
        '#include "rg_input.h"': '#include "rg_input.h"\n#include "targets/micro-retro/usb_pad.h"',
        'gamepad_state = local_gamepad_state;':
            'gamepad_state = local_gamepad_state | usb_pad_poll();',
        '    RG_ASSERT(!input_task_running, "Input already initialized!");':
            '    RG_ASSERT(!input_task_running, "Input already initialized!");\n'
            '    gamepad_mapped |= USB_PAD_KEYS;',
    }
    for anchor, replacement in hooks.items():
        assert text.count(anchor) == 1, anchor
        text = text.replace(anchor, replacement)
    (DEST / source).write_text(text)

def install_gba_launcher():
    source = Path("launcher/main/applications.c")
    text = (ROOT / "upstream/retro-go" / source).read_text()
    anchor = 'application("Nintendo Gameboy Advance", "gba", "gba zip", "gbsp", 0);'
    assert text.count(anchor) == 1
    text = text.replace(anchor, anchor.replace("gba zip", "gba"))
    anchor = "    app->initialized = true;"
    assert text.count(anchor) == 1
    (DEST / source).write_text(text.replace(anchor, """
    if (!strcmp(app->short_name, "gba")) {
        unsigned roms = 0;
        for (size_t i = 0; i < app->files_count; ++i)
            roms += app->files[i].type == RETRO_TYPE_FILE;
        RG_LOGI("MICRO_RETRO gba_roms=%u", roms);
    }
""" + anchor))

def install_pdm():
    component = Path("components/retro-go")
    source = ROOT / "upstream/retro-go" / component
    target = DEST / component
    shutil.copytree(ROOT / "firmware/audio", target / "pdm", dirs_exist_ok=True)
    cmake = (source / "CMakeLists.txt").read_text()
    (target / "CMakeLists.txt").write_text(cmake + """
if(RG_PROJECT_APP STREQUAL "gbsp" OR RG_PROJECT_APP STREQUAL "retro-core")
    target_sources(${COMPONENT_LIB} PRIVATE pdm/pdm_audio.c)
    set_source_files_properties(pdm/pdm_audio.c PROPERTIES COMPILE_OPTIONS "-O2")
    component_compile_options(-DRG_AUDIO_USE_PDM=1)
endif()
if(RG_PROJECT_APP STREQUAL "retro-core")
    component_compile_options(-DRG_PDM_PACE_AUDIO=1)
endif()
""")
    audio = (source / "rg_audio.c").read_text()
    anchor = '    {&rg_audio_driver_dummy,  0, "Dummy"  },'
    assert audio.count(anchor) == 1
    audio = audio.replace('extern const rg_audio_driver_t rg_audio_driver_dummy;',
                          'extern const rg_audio_driver_t rg_audio_driver_dummy;\n'
                          'extern const rg_audio_driver_t rg_audio_driver_pdm;')
    (target / "rg_audio.c").write_text(audio.replace(anchor, anchor + """
#ifdef RG_AUDIO_USE_PDM
    {&rg_audio_driver_pdm, 0, "PDM"},
#endif"""))

    # Match the number of PCM samples to each emulator's frame duration.
    core = Path("retro-core/main")
    for name, hooks in {
        "main_gw.c": [("rg_system_reinit(AUDIO_SAMPLE_RATE,", "rg_system_reinit(GW_AUDIO_FREQ,")],
        # The PCE sound task also prints the periodic DMA statistics.
        "main_pce.c": [('&audioTask, NULL, 2 * 1024', '&audioTask, NULL, 4 * 1024')],
        "main_snes.c": [
            ("    app->frameskip = 3;", """    app->frameskip = 3;
#ifndef USE_BLARGG_APU
    unsigned sample_phase = 0;
#endif"""),
            ("        if (apu_enabled && lowpass_filter)", """        sample_phase += AUDIO_SAMPLE_RATE;
        unsigned frames = sample_phase / Memory.ROMFramesPerSecond;
        sample_phase %= Memory.ROMFramesPerSecond;
        if (apu_enabled && lowpass_filter)"""),
            ("AUDIO_BUFFER_LENGTH << 1", "frames << 1"),
            ("rg_audio_submit(audioBuffer, AUDIO_BUFFER_LENGTH);", "rg_audio_submit(audioBuffer, frames);"),
        ],
    }.items():
        text = (ROOT / "upstream/retro-go" / core / name).read_text()
        for anchor, replacement in hooks:
            assert anchor in text, anchor
            text = text.replace(anchor, replacement)
        (DEST / core / name).write_text(text)

def prepare():
    if DEST.exists():
        raise SystemExit("Build tree already exists; use it or remove build/retro-go explicitly before preparing again.")
    shutil.copytree(ROOT / "upstream/retro-go", DEST, ignore=shutil.ignore_patterns(".git", "build", "sdkconfig.old"))
    shutil.copytree(ROOT / "boards/micro-retro", DEST / "components/retro-go/targets/micro-retro")
    install_usb_pad()
    install_pdm()
    c = DEST / "components/retro-go/config.h"
    c.write_text(c.read_text().replace('#if defined(RG_TARGET_BRUTZELBOY)', '#if defined(RG_TARGET_MICRO_RETRO)\n#include "targets/micro-retro/config.h"\n#elif defined(RG_TARGET_BRUTZELBOY)', 1))
    driver = DEST / "components/retro-go/drivers/display/ili9341.h"
    text = driver.read_text()
    spi_mode = '        .mode = 0,                           // SPI mode 0'
    assert spi_mode in text
    driver.write_text(text.replace(spi_mode, (
        '#ifdef RG_SCREEN_SPI_MODE\n'
        '        .mode = RG_SCREEN_SPI_MODE,\n'
        '#else\n'
        f'{spi_mode}\n'
        '#endif'
    ), 1))
    system = DEST / "components/retro-go/rg_system.c"
    text = system.read_text()
    lcd_cs_setup = ('        gpio_set_direction(RG_GPIO_LCD_CS, GPIO_MODE_OUTPUT);\n'
                    '        gpio_set_level(RG_GPIO_LCD_CS, 1);')
    assert lcd_cs_setup in text
    system.write_text(text.replace(lcd_cs_setup, (
        '        if (RG_GPIO_LCD_CS >= 0)\n'
        '        {\n'
        '            gpio_set_direction(RG_GPIO_LCD_CS, GPIO_MODE_OUTPUT);\n'
        '            gpio_set_level(RG_GPIO_LCD_CS, 1);\n'
        '        }'
    ), 1))
    shutil.copytree(ROOT / "firmware/gbsp", DEST / "gbsp")
    for name in ("xjit", "gbsp-libretro"):
        shutil.copytree(ROOT / "upstream/xtensa-jit/components" / name, DEST / "components" / name)
    install_gba_launcher()
    tool = DEST / "rg_tool.py"
    tool.write_text(tool.read_text().replace("# PROJECT_APPS = {}", "PROJECT_APPS['gbsp'] = [0, 16, 3145728]", 1))
    print(DEST)
if __name__ == "__main__": prepare()
