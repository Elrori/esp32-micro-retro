// SPDX-License-Identifier: GPL-2.0-or-later
#include "rg_system.h"
#include "rg_audio.h"
#include "pdm_audio.h"
#include "driver/i2s_pdm.h"
#include "hal/i2s_hal.h"
#include "hal/i2s_ll.h"
#include <stdatomic.h>
#include <string.h>

// One producer (emulator), one consumer (DMA ISR). Indices wrap modulo 2^32.
// Keep all samples in internal RAM and publish each batch only after mixing.
enum { CAPACITY = 2048, BLOCK = 256, PREFILL = 768 };
static int16_t ring[CAPACITY];
static _Atomic uint32_t head, tail, blocks, underruns;
static _Atomic bool muted;
static uint32_t discarded;
static int gain;
static bool playing, enabled;
static i2s_chan_handle_t tx;

static bool IRAM_ATTR fill_dma(i2s_chan_handle_t chan, i2s_event_data_t *event, void *ctx)
{
    uint32_t r = atomic_load_explicit(&tail, memory_order_relaxed);
    uint32_t w = atomic_load_explicit(&head, memory_order_acquire);
    size_t n = event->size / sizeof(int16_t);
    int16_t *dst = event->dma_buf;
    if (atomic_load_explicit(&muted, memory_order_relaxed)) {
        r = w;
        playing = false;
    }
    if (w - r >= PREFILL)
        playing = true;
    size_t take = playing ? RG_MIN(w - r, n) : 0;
    if (take) {
        size_t first = RG_MIN(take, CAPACITY - (r & (CAPACITY - 1)));
        memcpy(dst, ring + (r & (CAPACITY - 1)), first * sizeof(*dst));
        if (take > first)
            memcpy(dst + first, ring, (take - first) * sizeof(*dst));
    }
    if (take < n) {
        memset(dst + take, 0, (n - take) * sizeof(*dst));
        if (playing)
            ++underruns;
    }
    atomic_store_explicit(&tail, r + take, memory_order_release);
    ++blocks;
    return false;
}

static bool stop(void)
{
    if (enabled)
        i2s_channel_disable(tx);
    if (tx)
        i2s_del_channel(tx);
    tx = NULL;
    enabled = false;
    return true;
}

static bool start(int device, int rate)
{
    head = tail = 0;
    playing = false;
    muted = true;
    i2s_chan_config_t channel = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    channel.dma_desc_num = 4;
    channel.dma_frame_num = BLOCK;
    i2s_pdm_tx_config_t config = {
        // Use integer 960/480 oversampling even at the GBA's 32768 Hz.
        .clk_cfg = I2S_PDM_TX_CLK_DEFAULT_CONFIG(rate),
        .slot_cfg = I2S_PDM_TX_SLOT_DAC_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO),
        .gpio_cfg = { .clk = I2S_GPIO_UNUSED, .dout = RG_GPIO_SND_I2S_DATA, .dout2 = I2S_GPIO_UNUSED },
    };
    i2s_event_callbacks_t callbacks = { .on_sent = fill_dma };
    config.clk_cfg.clk_src = I2S_CLK_SRC_PLL_160M;
    config.clk_cfg.bclk_div = 19; // 160 MHz / (2 + ~1/129) / 19 / 128
    esp_err_t err = i2s_new_channel(&channel, &tx, NULL);
    if (err == ESP_OK)
        err = i2s_channel_init_pdm_tx_mode(tx, &config);
    if (err == ESP_OK) {
        // IDF 5.4.2 i2s_pdm_tx_set_clock replaces the fractional divider
        // with an integer noise workaround (39062.5 instead of 32768 Hz).
        // Restore it while I2S0 is exclusively owned and still stopped.
        hal_utils_clk_div_t div = {0};
        i2s_hal_calc_mclk_precise_division(160000000, rate * 128 * config.clk_cfg.bclk_div, &div);
        i2s_ll_tx_set_mclk(I2S_LL_GET_HW(0), &div);
        RG_LOGI("PDM clock divider %u + %u/%u", (unsigned)div.integer,
                (unsigned)div.numerator, (unsigned)div.denominator);
    }
    if (err == ESP_OK)
        err = i2s_channel_register_event_callback(tx, &callbacks, NULL);
    if (err == ESP_OK)
        err = i2s_channel_enable(tx);
    if (err != ESP_OK) {
        RG_LOGE("PDM init failed: %s", esp_err_to_name(err));
        stop();
        return false;
    }
    enabled = true;
    RG_LOGI("PDM mono GPIO%d, %d Hz, 4 x %d samples", RG_GPIO_SND_I2S_DATA, rate, BLOCK);
    return true;
}

static bool submit(const rg_audio_frame_t *frames, size_t count)
{
    if (muted)
        return true;
    uint32_t w = atomic_load_explicit(&head, memory_order_relaxed);
    uint32_t r = atomic_load_explicit(&tail, memory_order_acquire);
    size_t take = RG_MIN(count, CAPACITY - (w - r));
    for (size_t i = 0; i < take; ++i) {
        int sum = (int)frames[i].left + frames[i].right;
        ring[(w + i) & (CAPACITY - 1)] = (sum * gain) / 65536;
    }
    atomic_store_explicit(&head, w + take, memory_order_release);
    discarded += count - take;
    return take == count;
}

static bool volume(int percent)
{
    gain = RG_MIN(100, RG_MAX(0, percent)) * 32768 / 100;
    return true;
}

static bool mute(bool value)
{
    muted = value;
    return true;
}

pdm_stats_t pdm_stats(void)
{
    return (pdm_stats_t){blocks, underruns, discarded};
}

const rg_audio_driver_t rg_audio_driver_pdm = {
    .name = "pdm", .init = start, .deinit = stop, .submit = submit,
    .set_volume = volume, .set_mute = mute,
};
