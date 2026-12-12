// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "hal/usb_serial_jtag_ll.h"

#define USB_PAD_KEYS (RG_KEY_UP | RG_KEY_RIGHT | RG_KEY_DOWN | RG_KEY_LEFT | \
                      RG_KEY_SELECT | RG_KEY_START | RG_KEY_MENU | RG_KEY_OPTION | \
                      RG_KEY_A | RG_KEY_B | RG_KEY_L | RG_KEY_R)

// The secondary USB console only writes logs. Poll its RX FIFO from the
// existing input task, leaving UART0 and the USB console TX path untouched.
static uint32_t usb_pad_poll(void)
{
    static uint8_t packet[3], pos = 3;
    static uint32_t keys;
    static int64_t expires;
    int64_t now = rg_system_timer();
    if (expires && now >= expires) {
        keys = expires = 0;
        pos = 3;
    }
    uint8_t buf[64];
    unsigned n = usb_serial_jtag_ll_read_rxfifo(buf, sizeof(buf));
    for (unsigned i = 0; i < n; ++i) {
        uint8_t b = buf[i];
        if (b & 0x80) {
            pos = b == 0xfe ? 0 : 3;
        } else if (pos < 3) {
            packet[pos++] = b;
            if (pos == 3 && b == (packet[0] ^ packet[1] ^ 0x55)) {
                if (!expires)
                    RG_LOGI("MICRO_RETRO USB_PAD connected\n");
                keys = (packet[0] | (packet[1] << 7)) & USB_PAD_KEYS;
                expires = now + 250000;
            }
        }
    }
    return keys;
}
