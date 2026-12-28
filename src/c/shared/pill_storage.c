#include "pill_storage.h"
#include "pill_scheduler.h"

#ifdef PILL_WORKER_BUILD
#include <pebble_worker.h>
#else
#include <pebble.h>
#endif

static int32_t prv_tm_to_day_key(const struct tm *tm_local) {
  return (int32_t)(tm_local->tm_year + 1900) * 10000 +
         (int32_t)(tm_local->tm_mon + 1) * 100 +
         (int32_t)tm_local->tm_mday;
}

static bool prv_load_struct(uint32_t key, void *dst, size_t size) {
  if (!persist_exists(key) || persist_get_size(key) != (int)size) {
    return false;
  }
  return persist_read_data(key, dst, size) == (int)size;
}

void pill_storage_load_all(PillConfig *cfg, PillState *st, PillLog *log, int32_t today_day_key) {
  if (cfg) {
    if (!prv_load_struct(PILL_PERSIST_KEY_CONFIG, cfg, sizeof(*cfg)) ||
        cfg->schema_version != PILL_SCHEMA_VERSION) {
      pill_config_init_defaults(cfg);
    }
  }

  if (st) {
    if (!prv_load_struct(PILL_PERSIST_KEY_STATE, st, sizeof(*st)) ||
        st->schema_version != PILL_SCHEMA_VERSION) {
      pill_state_init_defaults(st, cfg, today_day_key);
    }
  }

  if (log) {
    if (!prv_load_struct(PILL_PERSIST_KEY_LOG, log, sizeof(*log)) ||
        log->schema_version != PILL_SCHEMA_VERSION ||
        log->count > PILL_LOG_MAX) {
      pill_log_init_empty(log);
    }
  }
}

void pill_storage_save_config(const PillConfig *cfg) {
  if (!cfg) {
    return;
  }
  persist_write_data(PILL_PERSIST_KEY_CONFIG, cfg, sizeof(*cfg));
}

void pill_storage_save_state(const PillState *st) {
  if (!st) {
    return;
  }
  persist_write_data(PILL_PERSIST_KEY_STATE, st, sizeof(*st));
}

void pill_storage_save_log(const PillLog *log) {
  if (!log) {
    return;
  }
  persist_write_data(PILL_PERSIST_KEY_LOG, log, sizeof(*log));
}

PillLocalTime pill_time_now(void) {
  time_t now = time(NULL);
  struct tm *tm_local = localtime(&now);
  PillLocalTime res = {
      .utc_ts = (int32_t)now,
      .day_key = 0,
      .minute_of_day = 0,
  };
  if (tm_local) {
    res.day_key = prv_tm_to_day_key(tm_local);
    res.minute_of_day = (uint16_t)(tm_local->tm_hour * 60 + tm_local->tm_min);
  }
  return res;
}

int32_t pill_day_key_offset(int32_t now_ts, int day_delta) {
  time_t base = (time_t)now_ts;
  struct tm *tm_base = localtime(&base);
  if (!tm_base) {
    return 0;
  }
  if (day_delta == 0) {
    return prv_tm_to_day_key(tm_base);
  }

  // Anchor near local noon before shifting by 24h multiples so +/-1h DST changes
  // cannot cross midnight into the wrong calendar day.
  int32_t sec_of_day = (int32_t)tm_base->tm_hour * PILL_SECONDS_PER_HOUR +
                       (int32_t)tm_base->tm_min * PILL_SECONDS_PER_MINUTE +
                       (int32_t)tm_base->tm_sec;
  time_t target = (time_t)((int32_t)base - sec_of_day + 12 * PILL_SECONDS_PER_HOUR +
                           (int32_t)day_delta * PILL_SECONDS_PER_DAY);
  struct tm *tm_target = localtime(&target);
  if (!tm_target) {
    return 0;
  }
  return prv_tm_to_day_key(tm_target);
}

void pill_format_time_hm(int32_t utc_ts, char *buf, size_t len) {
  if (!buf || len == 0) {
    return;
  }
  if (utc_ts <= 0) {
    snprintf(buf, len, "--:--");
    return;
  }
  time_t t = (time_t)utc_ts;
  struct tm *tm_local = localtime(&t);
  if (!tm_local) {
    snprintf(buf, len, "--:--");
    return;
  }
  snprintf(buf, len, "%02d:%02d", tm_local->tm_hour, tm_local->tm_min);
}
