#pragma once

#include <stdint.h>

typedef void (*WinSnoozeDoneCallback)(uint16_t minutes, void *ctx);

void win_snooze_push(WinSnoozeDoneCallback on_done, void *ctx);
