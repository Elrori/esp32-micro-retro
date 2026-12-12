// SPDX-License-Identifier: GPL-2.0-or-later
#include "rg_system.h"
#include "rg_audio.h"
#include "pdm_audio.h"
#include "driver/i2s_pdm.h"
#include "driver/gpio.h"
#include "esp_rom_gpio.h"
#include "soc/gpio_sig_map.h"
#include "soc/gpio_struct.h"
#include "soc/i2s_periph.h"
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

// Both bridge legs use the same I2S0 stream. The GPIO matrix inverts only
// the second pad, with no second PCM channel or per-sample processing.
_Static_assert(RG_GPIO_PDM_POS != RG_GPIO_PDM_NEG, "PDM bridge needs two pins");
static void route_bridge(bool active)
{
    const int signal = active ? i2s_periph_signal[I2S_NUM_0].data_out_sig : SIG_GPIO_OUT_IDX;
    // The GPIO output latches are kept low, including while I2S owns the pins.
    esp_rom_gpio_connect_out_signal(RG_GPIO_PDM_POS, signal, false, false);
    esp_rom_gpio_connect_out_signal(RG_GPIO_PDM_NEG, signal, active, false);
}

static bool bridge_ready(void)
{
    const int signal = i2s_periph_signal[I2S_NUM_0].data_out_sig;
    return GPIO.func_out_sel_cfg[RG_GPIO_PDM_POS].func_sel == signal &&
           GPIO.func_out_sel_cfg[RG_GPIO_PDM_NEG].func_sel == signal &&
           !GPIO.func_out_sel_cfg[RG_GPIO_PDM_POS].inv_sel &&
           GPIO.func_out_sel_cfg[RG_GPIO_PDM_NEG].inv_sel;
}

#ifdef RG_PDM_PACE_AUDIO
// Retro-Core uses audio as its clock. GBA has its own frame deadline.
static unsigned source_rate, phase, stride, skip;
static int64_t deadline, report_at;
static unsigned peak;
static pdm_stats_t previous;

static void pace(size_t count, size_t queued)
{
    int64_t now = rg_system_timer();
    uint64_t ticks = phase + (uint64_t)count * 1000000;
    int64_t duration = ticks / source_rate;
    phase = ticks % source_rate;
    deadline += duration;
    // Allow a slow rendered frame to catch up on the following skipped frame.
    // Never charge a full extra frame when the emulator is already late.
    if (deadline < now - 20000)
        deadline = now - 20000;
    if (queued < PREFILL && deadline > now)
        deadline = now;
    if (queued > CAPACITY - BLOCK && deadline < now + 1000)
        deadline = now + 1000;
    // Sleep instead of spinning. Carry the sub-ms difference into the next call.
    if (deadline > now)
        rg_task_delay((deadline - now + 999) / 1000);
}
#endif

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
    if (enabled) {
        route_bridge(false);
        i2s_channel_disable(tx);
    }
    if (tx)
        i2s_del_channel(tx);
    tx = NULL;
    if (enabled) {
        gpio_reset_pin(RG_GPIO_PDM_POS);
        gpio_reset_pin(RG_GPIO_PDM_NEG);
    }
    enabled = false;
    return true;
}

static bool start(int device, int rate)
{
    if (rate <= 0 || rate > 96000) return false;
#ifdef RG_PDM_PACE_AUDIO
    source_rate = rate;
    // Retro-Go implements fast forward by increasing the sample rate.
    stride = rate > 48000 ? 2 : 1;
    rate /= stride;
    phase = skip = peak = 0;
    deadline = report_at = 0;
    previous = pdm_stats();
#endif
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
        .gpio_cfg = { .clk = I2S_GPIO_UNUSED, .dout = RG_GPIO_PDM_POS, .dout2 = I2S_GPIO_UNUSED },
    };
    i2s_event_callbacks_t callbacks = { .on_sent = fill_dma };
    config.clk_cfg.clk_src = I2S_CLK_SRC_PLL_160M;
    // Keep MCLK below 80 MHz and the fractional divider close to 2.
    config.clk_cfg.bclk_div = RG_MIN(63, 160000000 / (2 * 128 * rate));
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
    if (err == ESP_OK) {
        enabled = true;
        gpio_set_level(RG_GPIO_PDM_POS, 0);
        gpio_set_level(RG_GPIO_PDM_NEG, 0);
        gpio_config_t negative = {
            .pin_bit_mask = 1ULL << RG_GPIO_PDM_NEG,
            .mode = GPIO_MODE_OUTPUT,
        };
        err = gpio_config(&negative);
        if (err == ESP_OK) {
            route_bridge(true);
            if (!bridge_ready()) err = ESP_ERR_INVALID_STATE;
        }
    }
    if (err != ESP_OK) {
        RG_LOGE("PDM init failed: %s", esp_err_to_name(err));
        stop();
        return false;
    }
    RG_LOGI("PDM BTL GPIO%d+/GPIO%d- matrix verified, %d Hz, 4 x %d samples",
            RG_GPIO_PDM_POS, RG_GPIO_PDM_NEG, rate, BLOCK);
    return true;
}

static bool submit(const rg_audio_frame_t *frames, size_t count)
{
#ifdef RG_PDM_PACE_AUDIO
    const size_t input_count = count;
    if (muted) {
        pace(count, PREFILL);
        return true;
    }
    const unsigned first = skip;
    count = (count + stride - 1 - first) / stride;
    skip = first + count * stride - input_count;
#else
    if (muted) return true;
    const unsigned first = 0, stride = 1;
#endif
    uint32_t w = atomic_load_explicit(&head, memory_order_relaxed);
    uint32_t r = atomic_load_explicit(&tail, memory_order_acquire);
    size_t take = RG_MIN(count, CAPACITY - (w - r));
    for (size_t i = 0; i < take; ++i) {
        const rg_audio_frame_t *frame = &frames[first + i * stride];
        int sum = (int)frame->left + frame->right;
        int sample = (sum * gain) / 65536;
        ring[(w + i) & (CAPACITY - 1)] = sample;
#ifdef RG_PDM_PACE_AUDIO
        unsigned magnitude = sample < 0 ? -sample : sample;
        if (magnitude > peak) peak = magnitude;
#endif
    }
    atomic_store_explicit(&head, w + take, memory_order_release);
    discarded += count - take;
#ifdef RG_PDM_PACE_AUDIO
    if (!report_at) {
        previous = pdm_stats();
        report_at = deadline = rg_system_timer();
    }
    pace(input_count, w + take - r);
    if (deadline - report_at >= 5000000) {
        pdm_stats_t now = pdm_stats();
        printf("MICRO_RETRO core=%s audio=pdm rate=%u peak=%u underruns=%u discarded=%u dma_blocks=%u\n",
               rg_system_get_app()->configNs, source_rate / stride, peak,
               (unsigned)(now.underruns - previous.underruns), (unsigned)(now.discarded - previous.discarded),
               (unsigned)(now.blocks - previous.blocks));
        previous = now;
        report_at = deadline;
        peak = 0;
    }
#endif
    return take == count;
}

static bool volume(int percent)
{
    gain = RG_MIN(100, RG_MAX(0, percent)) * 32768 / 100;
    if (enabled) route_bridge(!muted && gain > 0);
    return true;
}

static bool mute(bool value)
{
    muted = value;
    if (enabled) route_bridge(!value && gain > 0);
#ifdef RG_PDM_PACE_AUDIO
    report_at = 0;
    peak = 0;
#endif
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
