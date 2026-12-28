#pragma once

#include "pill_types.h"

void pill_config_init_defaults(PillConfig *cfg);
void pill_state_init_defaults(PillState *st, const PillConfig *cfg, int32_t today_day_key);
void pill_log_init_empty(PillLog *log);

bool pill_is_in_night_window(uint16_t minute_of_day, uint16_t night_start_min,
                             uint16_t night_end_min);
uint16_t pill_ignored_backoff_min(uint8_t ignored_count);

uint8_t pill_count_doses_for_day(const PillLog *log, int32_t day_key);
void pill_log_prune(PillLog *log, int32_t today_day_key);

PillTickResult pill_scheduler_tick(PillState *st, const PillConfig *cfg, const PillLog *log,
                                   PillLocalTime now, bool is_sleeping, bool is_quiet_time);

void pill_record_dose(PillState *st, const PillConfig *cfg, PillLog *log, PillLocalTime now,
                      uint8_t source);
bool pill_undo_last_dose(PillState *st, const PillConfig *cfg, PillLog *log, PillLocalTime now);
bool pill_is_double_dose_risk(const PillLog *log, const PillConfig *cfg, int32_t now_ts,
                              int32_t *out_last_ts);

void pill_snooze_manual(PillState *st, const PillConfig *cfg, PillLocalTime now,
                        uint16_t snooze_min);
void pill_handle_ignored_alert(PillState *st, const PillConfig *cfg, PillLocalTime now);
void pill_handle_quiet_defer(PillState *st, const PillConfig *cfg, PillLocalTime now);

void pill_refill_blister(PillState *st, const PillConfig *cfg, int32_t now_ts, bool add_pack);
void pill_adjust_blister(PillState *st, int delta);
bool pill_is_blister_low(const PillState *st, const PillConfig *cfg);
