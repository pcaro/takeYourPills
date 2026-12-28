#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef void (*WinSnoozeDoneCallback)(uint16_t minutes, void *ctx);

void win_snooze_push(bool is_preview, WinSnoozeDoneCallback on_done, void *ctx);
