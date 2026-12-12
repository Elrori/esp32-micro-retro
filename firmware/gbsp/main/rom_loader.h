// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <rg_system.h>

// Returns NULL on success, otherwise a message suitable for a launcher alert.
const char *gba_prepare_rom(const char *source, char path[RG_PATH_MAX]);
