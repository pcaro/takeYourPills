#include "pill_scheduler.h"

#include <string.h>

static bool prv_is_leap_year(int year) {
  return (year % 4 == 0 && year % 100 != 0) || (year % 400 == 0);
}

static int prv_days_in_month(int year, int month) {
  static const uint8_t k_days[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  if (month == 2 && prv_is_leap_year(year)) {
    return 29;
  }
  if (month < 1 || month > 12) {
    return 31;
  }
  return k_days[month - 1];
}

static int32_t prv_day_key_subtract(int32_t day_key, int days) {
  int year = day_key / 10000;
  int month = (day_key / 100) % 100;
  int day = day_key % 100;

  for (int i = 0; i < days; i++) {
    day--;
    if (day < 1) {
      month--;
      if (month < 1) {
        month = 12;
        year--;
      }
      day = prv_days_in_month(year, month);
    }
  }
  return year * 10000 + month * 100 + day;
}

static uint16_t prv_normalize_minute(int32_t minute) {
  int32_t m = minute % PILL_MINUTES_PER_DAY;
  if (m < 0) {
    m += PILL_MINUTES_PER_DAY;
  }
  return (uint16_t)m;
}

static void prv_rollover_day(PillState *st, int32_t new_day_key) {
  st->current_day_key = new_day_key;
  st->wake_time = 0;
  st->next_due = 0;
  st->ignored_count = 0;
  st->paused_today = false;
  st->pending_alert = false;
}

static int32_t prv_compute_next_due_after_dose(const PillConfig *cfg, PillLocalTime dose_time) {
  int32_t interval_sec = (int32_t)cfg->interval_hours * PILL_SECONDS_PER_HOUR;
  int32_t candidate_ts = dose_time.utc_ts + interval_sec;

  uint16_t start_min = prv_normalize_minute(cfg->night_start_min);
  uint16_t end_min = prv_normalize_minute(cfg->night_end_min);
  if (start_min == end_min) {
    return candidate_ts;
  }

  uint16_t now_min = prv_normalize_minute(dose_time.minute_of_day);
  uint16_t candidate_min = prv_normalize_minute((int32_t)now_min + (int32_t)cfg->interval_hours * 60);

  int32_t mins_to_night_start =
      ((int32_t)start_min - (int32_t)now_min + PILL_MINUTES_PER_DAY) % PILL_MINUTES_PER_DAY;
  if (mins_to_night_start == 0) {
    mins_to_night_start = PILL_MINUTES_PER_DAY;
  }
  int32_t upcoming_night_start_ts =
      dose_time.utc_ts + mins_to_night_start * PILL_SECONDS_PER_MINUTE;

  if (candidate_ts < upcoming_night_start_ts) {
    if (!pill_is_in_night_window(candidate_min, start_min, end_min)) {
      return candidate_ts;
    }
    // Dose was taken during the current night window and candidate also falls in the same
    // night window; defer to the end of the current night window.
    int32_t mins_to_night_end =
        ((int32_t)end_min - (int32_t)now_min + PILL_MINUTES_PER_DAY) % PILL_MINUTES_PER_DAY;
    return dose_time.utc_ts + mins_to_night_end * PILL_SECONDS_PER_MINUTE;
  }

  // Candidate falls inside or past the upcoming night window: try advancing before night starts.
  int32_t advance_sec = (int32_t)cfg->night_advance_min * PILL_SECONDS_PER_MINUTE;
  int32_t advanced_ts = upcoming_night_start_ts - advance_sec;
  int32_t guard_sec = (int32_t)cfg->double_dose_guard_hours * PILL_SECONDS_PER_HOUR;
  uint16_t advanced_min = prv_normalize_minute((int32_t)start_min - (int32_t)cfg->night_advance_min);

  if (advanced_ts >= dose_time.utc_ts + guard_sec &&
      advanced_ts >= dose_time.utc_ts &&
      !pill_is_in_night_window(advanced_min, start_min, end_min)) {
    return advanced_ts;
  }

  return 0;
}

void pill_config_init_defaults(PillConfig *cfg) {
  if (!cfg) {
    return;
  }
  memset(cfg, 0, sizeof(*cfg));
  cfg->schema_version = PILL_SCHEMA_VERSION;
  cfg->doses_per_day = PILL_DEFAULT_DOSES_PER_DAY;
  cfg->wake_delay_min = PILL_DEFAULT_WAKE_DELAY_MIN;
  cfg->interval_hours = PILL_DEFAULT_INTERVAL_HOURS;
  cfg->double_dose_guard_hours = PILL_DEFAULT_DOUBLE_DOSE_GUARD_H;
  cfg->night_start_min = PILL_DEFAULT_NIGHT_START_MIN;
  cfg->night_end_min = PILL_DEFAULT_NIGHT_END_MIN;
  cfg->night_advance_min = PILL_DEFAULT_NIGHT_ADVANCE_MIN;
  cfg->blister_size = PILL_DEFAULT_BLISTER_SIZE;
  cfg->blister_low_threshold = PILL_DEFAULT_BLISTER_LOW_THRESHOLD;
}

void pill_state_init_defaults(PillState *st, const PillConfig *cfg, int32_t today_day_key) {
  if (!st) {
    return;
  }
  memset(st, 0, sizeof(*st));
  st->schema_version = PILL_SCHEMA_VERSION;
  st->current_day_key = today_day_key;
  st->blister_remaining = cfg ? cfg->blister_size : PILL_DEFAULT_BLISTER_SIZE;
}

void pill_log_init_empty(PillLog *log) {
  if (!log) {
    return;
  }
  memset(log, 0, sizeof(*log));
  log->schema_version = PILL_SCHEMA_VERSION;
}

bool pill_is_in_night_window(uint16_t minute_of_day, uint16_t night_start_min,
                             uint16_t night_end_min) {
  uint16_t m = minute_of_day % PILL_MINUTES_PER_DAY;
  uint16_t start = night_start_min % PILL_MINUTES_PER_DAY;
  uint16_t end = night_end_min % PILL_MINUTES_PER_DAY;

  if (start == end) {
    return false;
  }
  if (start < end) {
    return (m >= start && m < end);
  }
  return (m >= start || m < end);
}

uint16_t pill_ignored_backoff_min(uint8_t ignored_count) {
  switch (ignored_count) {
    case 0:
      return 10;
    case 1:
      return 20;
    case 2:
      return 40;
    default:
      return 60;
  }
}

uint8_t pill_count_doses_for_day(const PillLog *log, int32_t day_key) {
  if (!log) {
    return 0;
  }
  uint8_t limit = (log->count > PILL_LOG_MAX) ? PILL_LOG_MAX : log->count;
  uint8_t total = 0;
  for (uint8_t i = 0; i < limit; i++) {
    if (log->entries[i].day_key == day_key) {
      total++;
    }
  }
  return total;
}

void pill_log_prune(PillLog *log, int32_t today_day_key) {
  if (!log || today_day_key <= 0) {
    return;
  }
  uint8_t limit = (log->count > PILL_LOG_MAX) ? PILL_LOG_MAX : log->count;
  int32_t min_day_key = prv_day_key_subtract(today_day_key, PILL_LOG_RETENTION_DAYS - 1);
  uint8_t write_idx = 0;

  for (uint8_t i = 0; i < limit; i++) {
    if (log->entries[i].day_key >= min_day_key) {
      if (write_idx != i) {
        log->entries[write_idx] = log->entries[i];
      }
      write_idx++;
    }
  }
  log->count = write_idx;
}

PillTickResult pill_scheduler_tick(PillState *st, const PillConfig *cfg, const PillLog *log,
                                   PillLocalTime now, bool is_sleeping, bool is_quiet_time) {
  PillTickResult res = {.should_launch_alert = false, .state_changed = false};
  if (!st || !cfg || !log) {
    return res;
  }

  if (st->current_day_key != now.day_key) {
    prv_rollover_day(st, now.day_key);
    res.state_changed = true;
  }

  bool prev_was_sleeping = st->was_sleeping;
  if (st->was_sleeping != is_sleeping) {
    st->was_sleeping = is_sleeping;
    res.state_changed = true;
  }

  bool in_night =
      pill_is_in_night_window(now.minute_of_day, cfg->night_start_min, cfg->night_end_min);

  if (is_sleeping || in_night) {
    bool should_clear = false;
    if (st->pending_alert) {
      should_clear = true;
    } else if (st->next_due > 0 && now.utc_ts >= st->next_due) {
      should_clear = true;
    } else if (in_night && st->next_due > now.utc_ts) {
      uint16_t now_min = prv_normalize_minute(now.minute_of_day);
      uint16_t end_min = prv_normalize_minute(cfg->night_end_min);
      int32_t mins_to_night_end =
          ((int32_t)end_min - (int32_t)now_min + PILL_MINUTES_PER_DAY) % PILL_MINUTES_PER_DAY;
      if (mins_to_night_end > 1 &&
          (st->next_due - now.utc_ts) < (mins_to_night_end - 1) * PILL_SECONDS_PER_MINUTE) {
        should_clear = true;
      }
    }

    if (should_clear) {
      st->next_due = 0;
      st->pending_alert = false;
      st->ignored_count = 0;
      res.state_changed = true;
    }
    return res;
  }

  uint8_t taken_today = pill_count_doses_for_day(log, now.day_key);

  // Wake detection (sleep -> awake transition) or no-sleep fallback outside night window.
  if (st->wake_time == 0) {
    if (prev_was_sleeping || taken_today == 0) {
      st->wake_time = now.utc_ts;
      if (taken_today == 0 && st->next_due == 0 && cfg->doses_per_day > 0) {
        st->next_due = now.utc_ts + (int32_t)cfg->wake_delay_min * PILL_SECONDS_PER_MINUTE;
      }
      res.state_changed = true;
    }
  }

  if (!st->paused_today && !st->pending_alert && st->next_due > 0 && now.utc_ts >= st->next_due) {
    if (taken_today >= cfg->doses_per_day) {
      st->next_due = 0;
      res.state_changed = true;
    } else if (is_quiet_time) {
      pill_handle_quiet_defer(st, cfg, now);
      res.state_changed = true;
    } else {
      st->pending_alert = true;
      res.should_launch_alert = true;
      res.state_changed = true;
    }
  }

  return res;
}

void pill_record_dose(PillState *st, const PillConfig *cfg, PillLog *log, PillLocalTime now,
                      uint8_t source) {
  if (!st || !cfg || !log) {
    return;
  }

  if (st->current_day_key != now.day_key) {
    prv_rollover_day(st, now.day_key);
  }

  pill_log_prune(log, now.day_key);

  if (log->count >= PILL_LOG_MAX) {
    memmove(&log->entries[0], &log->entries[1], (PILL_LOG_MAX - 1) * sizeof(PillLogEntry));
    log->count = PILL_LOG_MAX - 1;
  }

  PillLogEntry entry = {
      .timestamp = now.utc_ts,
      .day_key = now.day_key,
      .source = source,
  };
  log->entries[log->count++] = entry;

  if (st->blister_remaining > 0) {
    st->blister_remaining--;
  }

  st->ignored_count = 0;
  st->pending_alert = false;
  st->sync_pending = true;
  st->last_event_type = PILL_EVENT_DOSE_TAKEN;
  st->last_event_ts = now.utc_ts;

  if (st->wake_time == 0) {
    st->wake_time = now.utc_ts;
  }

  uint8_t taken_today = pill_count_doses_for_day(log, now.day_key);
  if (taken_today < cfg->doses_per_day) {
    st->next_due = prv_compute_next_due_after_dose(cfg, now);
  } else {
    st->next_due = 0;
  }
}

bool pill_undo_last_dose(PillState *st, const PillConfig *cfg, PillLog *log, PillLocalTime now) {
  if (!st || !cfg || !log || log->count == 0) {
    return false;
  }

  if (log->count > PILL_LOG_MAX) {
    log->count = PILL_LOG_MAX;
  }

  if (st->current_day_key != now.day_key) {
    prv_rollover_day(st, now.day_key);
  }

  PillLogEntry removed = log->entries[log->count - 1];
  log->count--;

  if (st->blister_remaining < 255) {
    st->blister_remaining++;
  }

  st->ignored_count = 0;
  st->pending_alert = false;
  st->sync_pending = true;
  st->last_event_type = PILL_EVENT_DOSE_UNDONE;
  st->last_event_ts = now.utc_ts;

  if (removed.day_key == now.day_key) {
    bool in_night =
        pill_is_in_night_window(now.minute_of_day, cfg->night_start_min, cfg->night_end_min);
    uint8_t taken_today = pill_count_doses_for_day(log, now.day_key);

    if (taken_today >= cfg->doses_per_day) {
      st->next_due = 0;
    } else if (taken_today > 0) {
      // Find latest remaining dose from today and reschedule from it.
      int32_t prev_ts = 0;
      for (uint8_t i = 0; i < log->count; i++) {
        if (log->entries[i].day_key == now.day_key && log->entries[i].timestamp > prev_ts) {
          prev_ts = log->entries[i].timestamp;
        }
      }
      int32_t delta_min = (now.utc_ts - prev_ts) / PILL_SECONDS_PER_MINUTE;
      PillLocalTime prev_time = {
          .utc_ts = prev_ts,
          .day_key = now.day_key,
          .minute_of_day = prv_normalize_minute((int32_t)now.minute_of_day - delta_min),
      };
      int32_t recomputed = prv_compute_next_due_after_dose(cfg, prev_time);
      if (in_night && recomputed > 0 && recomputed <= now.utc_ts) {
        st->next_due = 0;
      } else {
        st->next_due = recomputed;
      }
    } else {
      // Zero doses left today.
      if (in_night) {
        if (st->wake_time == removed.timestamp) {
          st->wake_time = 0;
        }
        st->next_due = 0;
      } else if (cfg->doses_per_day > 0) {
        int32_t wake_due =
            (st->wake_time > 0)
                ? (st->wake_time + (int32_t)cfg->wake_delay_min * PILL_SECONDS_PER_MINUTE)
                : 0;
        if (wake_due > now.utc_ts) {
          st->next_due = wake_due;
        } else {
          st->next_due = now.utc_ts + (int32_t)cfg->wake_delay_min * PILL_SECONDS_PER_MINUTE;
        }
      } else {
        st->next_due = 0;
      }
    }
  }

  return true;
}

bool pill_is_double_dose_risk(const PillLog *log, const PillConfig *cfg, int32_t now_ts,
                              int32_t *out_last_ts) {
  if (out_last_ts) {
    *out_last_ts = 0;
  }
  if (!log || !cfg || log->count == 0) {
    return false;
  }

  uint8_t limit = (log->count > PILL_LOG_MAX) ? PILL_LOG_MAX : log->count;
  int32_t last_ts = log->entries[0].timestamp;
  for (uint8_t i = 1; i < limit; i++) {
    if (log->entries[i].timestamp > last_ts) {
      last_ts = log->entries[i].timestamp;
    }
  }

  if (out_last_ts) {
    *out_last_ts = last_ts;
  }

  int32_t guard_sec = (int32_t)cfg->double_dose_guard_hours * PILL_SECONDS_PER_HOUR;
  return (now_ts >= last_ts && (now_ts - last_ts) < guard_sec);
}

void pill_snooze_manual(PillState *st, const PillConfig *cfg, PillLocalTime now,
                        uint16_t snooze_min) {
  if (!st || !cfg) {
    return;
  }
  st->ignored_count = 0;
  st->pending_alert = false;

  uint16_t target_min = prv_normalize_minute((int32_t)now.minute_of_day + (int32_t)snooze_min);
  if (pill_is_in_night_window(target_min, cfg->night_start_min, cfg->night_end_min)) {
    st->next_due = 0;
  } else {
    st->next_due = now.utc_ts + (int32_t)snooze_min * PILL_SECONDS_PER_MINUTE;
  }
}

void pill_handle_ignored_alert(PillState *st, const PillConfig *cfg, PillLocalTime now) {
  if (!st || !cfg) {
    return;
  }
  uint16_t backoff_min = pill_ignored_backoff_min(st->ignored_count);
  if (st->ignored_count < 255) {
    st->ignored_count++;
  }
  st->pending_alert = false;

  uint16_t target_min = prv_normalize_minute((int32_t)now.minute_of_day + (int32_t)backoff_min);
  if (pill_is_in_night_window(target_min, cfg->night_start_min, cfg->night_end_min)) {
    st->next_due = 0;
  } else {
    st->next_due = now.utc_ts + (int32_t)backoff_min * PILL_SECONDS_PER_MINUTE;
  }
}

void pill_handle_quiet_defer(PillState *st, const PillConfig *cfg, PillLocalTime now) {
  if (!st || !cfg) {
    return;
  }
  st->pending_alert = false;

  uint16_t target_min =
      prv_normalize_minute((int32_t)now.minute_of_day + PILL_QUIET_DEFER_MIN);
  if (pill_is_in_night_window(target_min, cfg->night_start_min, cfg->night_end_min)) {
    st->next_due = 0;
  } else {
    st->next_due = now.utc_ts + PILL_QUIET_DEFER_MIN * PILL_SECONDS_PER_MINUTE;
  }
}

void pill_refill_blister(PillState *st, const PillConfig *cfg, int32_t now_ts, bool add_pack) {
  if (!st || !cfg) {
    return;
  }
  if (add_pack) {
    uint16_t sum = (uint16_t)st->blister_remaining + (uint16_t)cfg->blister_size;
    st->blister_remaining = (sum > 255) ? 255 : (uint8_t)sum;
  } else {
    st->blister_remaining = cfg->blister_size;
  }
  st->sync_pending = true;
  st->last_event_type = PILL_EVENT_BLISTER_REFILLED;
  st->last_event_ts = now_ts;
}

void pill_adjust_blister(PillState *st, int delta) {
  if (!st) {
    return;
  }
  int val = (int)st->blister_remaining + delta;
  if (val < 0) {
    val = 0;
  } else if (val > 255) {
    val = 255;
  }
  st->blister_remaining = (uint8_t)val;
}

bool pill_is_blister_low(const PillState *st, const PillConfig *cfg) {
  if (!st || !cfg) {
    return false;
  }
  return st->blister_remaining <= cfg->blister_low_threshold;
}
