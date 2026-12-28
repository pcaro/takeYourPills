#pragma once

#include "pill_types.h"

void pill_storage_load_all(PillConfig *cfg, PillState *st, PillLog *log, int32_t today_day_key);
void pill_storage_save_config(const PillConfig *cfg);
void pill_storage_save_state(const PillState *st);
void pill_storage_save_log(const PillLog *log);

PillLocalTime pill_time_now(void);
int32_t pill_day_key_offset(int32_t now_ts, int day_delta);
void pill_format_time_hm(int32_t utc_ts, char *buf, size_t len);
