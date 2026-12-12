/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <rg_system.h>
#include "pdm/pdm_audio.h"
#include "rom_loader.h"
#include "common.h"
#include "xjit_exec.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

int dynarec_enable = 1;
u32 idle_loop_target_pc = 0xFFFFFFFF;
u32 translation_gate_target_pc[MAX_TRANSLATION_GATES];
u32 translation_gate_targets;
boot_mode selected_boot_mode = boot_game;
u32 skip_next_frame;
int sprite_limit = 1;
gbsp_memory_t *gbsp_memory;
extern u32 xt_exec_delta;
extern u8 *rom_translation_ptr, *ram_translation_ptr;
u32 execute_arm_translate(u32 cycles);
void gbsp_render_start(void);
void gbsp_render_sync(void);
void gbsp_rvram_alloc(void);
void netpacket_poll_receive(void) {}
void netpacket_send(uint16_t client_id, const void *buf, size_t len) {}
void set_fastforward_override(bool fastforward) {}
void gbsp_display_poll(void) {}

static rg_app_t *app;
static rg_surface_t frames[3];
static rg_surface_t *shown;
static unsigned keys;
static char *battery_path;
static int16_t audio[4096];
static int16_t input_cb(unsigned port, unsigned device, unsigned index, unsigned id)
{
    return id == RETRO_DEVICE_ID_JOYPAD_MASK ? keys : ((keys >> id) & 1);
}
static unsigned read_keys(uint32_t pad)
{
    unsigned result = 0;
    const unsigned src[] = {RG_KEY_A, RG_KEY_B, RG_KEY_START, RG_KEY_SELECT,
        RG_KEY_UP, RG_KEY_DOWN, RG_KEY_LEFT, RG_KEY_RIGHT, RG_KEY_L, RG_KEY_R};
    const unsigned dst[] = {RETRO_DEVICE_ID_JOYPAD_A, RETRO_DEVICE_ID_JOYPAD_B,
        RETRO_DEVICE_ID_JOYPAD_START, RETRO_DEVICE_ID_JOYPAD_SELECT,
        RETRO_DEVICE_ID_JOYPAD_UP, RETRO_DEVICE_ID_JOYPAD_DOWN,
        RETRO_DEVICE_ID_JOYPAD_LEFT, RETRO_DEVICE_ID_JOYPAD_RIGHT,
        RETRO_DEVICE_ID_JOYPAD_L, RETRO_DEVICE_ID_JOYPAD_R};
    for (unsigned i = 0; i < sizeof(src)/sizeof(src[0]); ++i)
        if (pad & src[i]) result |= 1u << dst[i];
    return result;
}
static bool write_file(const char *path, const void *data, size_t size)
{
    char tmp[RG_PATH_MAX];
    if (snprintf(tmp, sizeof(tmp), "%s.tmp", path) >= sizeof(tmp)) return false;
    rg_storage_mkdir(rg_dirname(path));
    FILE *fp = fopen(tmp, "wb");
    if (!fp) return false;
    bool ok = fwrite(data, 1, size, fp) == size;
    if (fflush(fp)) ok = false;
    if (fclose(fp)) ok = false;
    if (ok) ok = rename(tmp, path) == 0;
    if (!ok) remove(tmp);
    return ok;
}
static void save_battery(void)
{
    if (!write_file(battery_path, gamepak_backup, sizeof(gamepak_backup)))
        RG_LOGE("Battery save failed: %s", battery_path);
}
static bool save_state(const char *path)
{
    gbsp_render_sync();
    void *buf = heap_caps_malloc(GBA_STATE_MEM_SIZE, MALLOC_CAP_SPIRAM);
    if (!buf) return false;
    gba_save_state(buf);
    bool ok = write_file(path, buf, GBA_STATE_MEM_SIZE);
    free(buf);
    return ok;
}
static bool load_state(const char *path)
{
    gbsp_render_sync();
    void *buf = heap_caps_malloc(GBA_STATE_MEM_SIZE, MALLOC_CAP_SPIRAM);
    FILE *fp = fopen(path, "rb");
    bool ok = buf && fp && fread(buf, 1, GBA_STATE_MEM_SIZE, fp) == GBA_STATE_MEM_SIZE;
    if (fp) fclose(fp);
    if (ok) ok = gba_load_state(buf);
    free(buf);
    return ok;
}
static bool reset_handler(bool hard) { gbsp_render_sync(); reset_gba(); return true; }
static bool screenshot(const char *path, int w, int h)
{ return shown && rg_surface_save_image_file(shown, path, w, h); }
static void event(int ev, void *arg)
{
    if (ev == RG_EVENT_REDRAW && shown) rg_display_submit(shown, 0);
    if (ev == RG_EVENT_SHUTDOWN && battery_path) save_battery();
}
void app_main(void)
{
    const rg_handlers_t handlers = {.saveState=save_state, .loadState=load_state,
        .reset=reset_handler, .screenshot=screenshot, .event=event};
    app = rg_system_init(GBA_SOUND_FREQUENCY, &handlers, NULL);
    rg_system_set_tick_rate(60); // UI counter only; pacing below uses the GBA clock.
    rg_display_set_scaling(RG_DISPLAY_SCALING_OFF);
    rg_display_set_filter(RG_DISPLAY_FILTER_OFF);
    char rom_path[RG_PATH_MAX];
    const char *error = gba_prepare_rom(app->romPath, rom_path);
    if (error) {
        RG_LOGE("GBA: %s", error);
        rg_gui_alert("GBA ROM", error);
        rg_system_exit();
    }
    for (int i=0; i<3; ++i) {
        frames[i] = (rg_surface_t){.width=240, .height=160, .stride=480, .format=RG_PIXEL_565_LE};
        frames[i].data = heap_caps_calloc(240*161, 2, MALLOC_CAP_SPIRAM);
        RG_ASSERT(frames[i].data, "No framebuffer memory");
    }
    gbsp_memory = heap_caps_calloc(1, sizeof(*gbsp_memory), MALLOC_CAP_SPIRAM);
    RG_ASSERT(gbsp_memory, "No GBA memory");
    static xj_exec_t jit;
    RG_ASSERT(xj_exec_alloc_psram(&jit, ROM_TRANSLATION_CACHE_SIZE + RAM_TRANSLATION_CACHE_SIZE), "JIT allocation failed");
    rom_translation_cache = jit.data;
    ram_translation_cache = jit.data + ROM_TRANSLATION_CACHE_SIZE;
    rom_translation_ptr = rom_translation_cache;
    ram_translation_ptr = ram_translation_cache;
    xt_exec_delta = jit.exec - (u32)(uintptr_t)jit.data;
    gba_screen_pixels = frames[0].data;
    libretro_supports_bitmasks = true;
    retro_set_input_state(input_cb);
    gbsp_render_start();
    init_gamepak_buffer();
    init_sound();
    memset(gamepak_backup, 0xff, sizeof(gamepak_backup));
    if (load_gamepak(NULL, rom_path, FEAT_DISABLE, FEAT_DISABLE, SERIAL_MODE_DISABLED) != 0) {
        rg_gui_alert("GBA ROM", "ROM load failed");
        rg_system_exit();
    }
    reset_gba();
    gbsp_rvram_alloc();
    battery_path = rg_emu_get_path(RG_PATH_SAVE_SRAM, app->romPath);
    FILE *fp = fopen(battery_path, "rb");
    if (fp) { fread(gamepak_backup, 1, sizeof(gamepak_backup), fp); fclose(fp); }
    if (app->bootFlags & RG_BOOT_RESUME) rg_emu_load_state(app->saveSlot);
    uint64_t emulated=0, submitted=0, dropped=0;
    pdm_stats_t prev=pdm_stats();
    int64_t prev_busy=rg_audio_get_counters().busyTime;
    int index=0;
    int64_t deadline=esp_timer_get_time(), window=deadline;
    uint32_t remainder=0;
    while (true) {
        uint32_t pad=rg_input_read_gamepad();
        if (pad & (RG_KEY_MENU | RG_KEY_OPTION)) {
            gbsp_render_sync(); rg_display_sync(true);
            if (pad & RG_KEY_MENU) {
                save_battery();
                rg_gui_game_menu();
            } else {
                rg_gui_options_menu();
            }
            prev=pdm_stats();
            prev_busy=rg_audio_get_counters().busyTime;
            window=deadline=esp_timer_get_time();
            emulated=submitted=dropped=0;
            pad=rg_input_read_gamepad();
        }
        keys=read_keys(pad);
        int64_t start=esp_timer_get_time();
        gba_screen_pixels=frames[index].data;
        update_input(); rumble_frame_reset(); clear_gamepak_stickybits();
        execute_arm_translate(execute_cycles);
        gbsp_render_sync();
        ++emulated;
        if (rg_display_sync(false)) {
            shown=&frames[index];
            rg_display_submit(shown, 0);
            ++submitted;
            index=(index+1)%3;
        } else ++dropped; // Reuse only the unsubmitted buffer, never the display's buffer.
        unsigned n=sound_read_samples(audio, 2048);
        if (strcmp(rg_audio_get_driver(), "dummy") != 0) {
            if (!sound_master_enable)
                memset(audio, 0, n * sizeof(rg_audio_frame_t));
            rg_audio_submit((rg_audio_frame_t *)audio, n);
        }
        rg_system_tick(esp_timer_get_time()-start);
        // 280896 guest cycles per frame / 16777216 Hz = 16742 + 181/256 us.
        deadline += 16742;
        remainder += 181;
        deadline += remainder/256; remainder %= 256;
        int64_t remaining=deadline-esp_timer_get_time();
        if (remaining > 1000) vTaskDelay(pdMS_TO_TICKS(remaining/1000));
        while (esp_timer_get_time()<deadline) {}
        if (esp_timer_get_time()-deadline>16743) deadline=esp_timer_get_time();
        int64_t now=esp_timer_get_time();
        if (now-window>=5000000) {
            double seconds=(now-window)/1000000.0;
            // ESP-IDF nano printf does not support long long conversions.
            pdm_stats_t stats=pdm_stats();
            int64_t busy=rg_audio_get_counters().busyTime;
            printf("MICRO_RETRO emu_fps=%.2f submitted_fps=%.2f dropped=%u internal_free=%u psram_free=%u"
                   " audio=%s submit_us=%.1f underruns=%u discarded=%u dma_blocks=%u\n",
                emulated/seconds, submitted/seconds, (unsigned)dropped,
                (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
                rg_audio_get_driver(), (double)(busy-prev_busy)/emulated,
                (unsigned)(stats.underruns-prev.underruns), (unsigned)(stats.discarded-prev.discarded),
                (unsigned)(stats.blocks-prev.blocks));
            prev=stats;
            prev_busy=busy;
            emulated=submitted=dropped=0; window=now;
        }
    }
}
