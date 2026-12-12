// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <stdint.h>

typedef struct {
    uint32_t blocks, underruns, discarded;
} pdm_stats_t;

pdm_stats_t pdm_stats(void);
