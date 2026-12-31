#include "app_context.h"

#include <string.h>

#include "pill_scheduler.h"
#include "pill_storage.h"

#define APP_MSG_INBOX_SIZE       512
#define APP_MSG_OUTBOX_SIZE      512
#define WORKER_RESTART_POLL_MS   150
#define WORKER_RESTART_MAX_TRIES 20

static AppContext s_ctx;
static AppTimer *s_worker_restart_timer = NULL;
static uint8_t s_worker_restart_tries = 0;

static int32_t prv_clamp_i32(int32_t val, int32_t min_val, int32_t max_val) {
  if (val < min_val) {
    return min_val;
  }
  if (val > max_val) {
    return max_val;
  }
  return val;
}

static bool prv_tuple_as_int32(const Tuple *t, int32_t *out) {
  if (!t || !out) {
    return false;
  }
  if (t->type == TUPLE_INT) {
    if (t->length == 1) {
      *out = (int32_t)t->value->int8;
      return true;
    }
    if (t->length == 2) {
      *out = (int32_t)t->value->int16;
      return true;
    }
    if (t->length == 4) {
      *out = t->value->int32;
      return true;
    }
  } else if (t->type == TUPLE_UINT) {
    if (t->length == 1) {
      *out = (int32_t)t->value->uint8;
      return true;
    }
    if (t->length == 2) {
      *out = (int32_t)t->value->uint16;
      return true;
    }
    if (t->length == 4) {
      *out = (int32_t)t->value->uint32;
      return true;
    }
  }
  return false;
}

static void prv_notify_worker(void) {
  if (!app_worker_is_running()) {
    return;
  }
  AppWorkerMessage msg = {
      .data0 = 0,
      .data1 = 0,
      .data2 = 0,
  };
  app_worker_send_message(WORKER_MSG_STATE_UPDATED, &msg);
}

static void prv_notify_ui(void) {
  if (s_ctx.on_change) {
    s_ctx.on_change();
  }
}

static void prv_reload_persisted(int32_t day_key, bool reload_log) {
  pill_storage_load_all(&s_ctx.cfg, &s_ctx.st, reload_log ? &s_ctx.log : NULL, day_key);
}

static void prv_cancel_worker_restart_timer(void) {
  if (s_worker_restart_timer) {
    app_timer_cancel(s_worker_restart_timer);
    s_worker_restart_timer = NULL;
  }
  s_worker_restart_tries = 0;
}

static void prv_worker_restart_poll_cb(void *context) {
  (void)context;
  s_worker_restart_timer = NULL;

  if (!app_worker_is_running()) {
    s_worker_restart_tries = 0;
    app_worker_launch();
    prv_notify_ui();
    return;
  }

  s_worker_restart_tries++;
  if (s_worker_restart_tries >= WORKER_RESTART_MAX_TRIES) {
    s_worker_restart_tries = 0;
    APP_LOG(APP_LOG_LEVEL_WARNING, "Timed out waiting for worker to stop");
    prv_notify_ui();
    return;
  }

  s_worker_restart_timer =
      app_timer_register(WORKER_RESTART_POLL_MS, prv_worker_restart_poll_cb, NULL);
}

static void prv_worker_msg_handler(uint16_t type, AppWorkerMessage *data) {
  (void)data;
  if (type == WORKER_MSG_STATE_CHANGED) {
    PillLocalTime now = pill_time_now();
    prv_reload_persisted(now.day_key, false);
    prv_notify_ui();
  } else if (type == WORKER_MSG_ALERT_DUE) {
    PillLocalTime now = pill_time_now();
    prv_reload_persisted(now.day_key, false);
    if (s_ctx.on_alert) {
      s_ctx.on_alert();
    } else {
      prv_notify_ui();
    }
  }
}

static void prv_inbox_received(DictionaryIterator *iter, void *context) {
  (void)context;
  if (!iter) {
    return;
  }

  PillLocalTime now = pill_time_now();
  prv_reload_persisted(now.day_key, false);

  bool cfg_changed = false;
  bool state_changed = false;
  bool worker_needs_update = false;
  int32_t val = 0;

  if (dict_find(iter, MESSAGE_KEY_HA_SYNC_ACK)) {
    if (s_ctx.st.sync_pending) {
      s_ctx.st.sync_pending = false;
      state_changed = true;
    }
  }

  if (prv_tuple_as_int32(dict_find(iter, MESSAGE_KEY_CFG_DOSES_PER_DAY), &val)) {
    s_ctx.cfg.doses_per_day = (uint8_t)prv_clamp_i32(val, 1, 4);
    cfg_changed = true;
  }
  if (prv_tuple_as_int32(dict_find(iter, MESSAGE_KEY_CFG_WAKE_DELAY_MIN), &val)) {
    s_ctx.cfg.wake_delay_min = (uint16_t)prv_clamp_i32(val, 0, 120);
    cfg_changed = true;
  }
  if (prv_tuple_as_int32(dict_find(iter, MESSAGE_KEY_CFG_INTERVAL_HOURS), &val)) {
    s_ctx.cfg.interval_hours = (uint8_t)prv_clamp_i32(val, 4, 24);
    cfg_changed = true;
  }
  if (prv_tuple_as_int32(dict_find(iter, MESSAGE_KEY_CFG_NIGHT_START_MIN), &val)) {
    s_ctx.cfg.night_start_min = (uint16_t)prv_clamp_i32(val, 0, 1439);
    cfg_changed = true;
  }
  if (prv_tuple_as_int32(dict_find(iter, MESSAGE_KEY_CFG_NIGHT_END_MIN), &val)) {
    s_ctx.cfg.night_end_min = (uint16_t)prv_clamp_i32(val, 0, 1439);
    cfg_changed = true;
  }
  if (prv_tuple_as_int32(dict_find(iter, MESSAGE_KEY_CFG_NIGHT_ADVANCE_MIN), &val)) {
    s_ctx.cfg.night_advance_min = (uint16_t)prv_clamp_i32(val, 0, 120);
    cfg_changed = true;
  }
  if (prv_tuple_as_int32(dict_find(iter, MESSAGE_KEY_CFG_DOUBLE_DOSE_GUARD_H), &val)) {
    s_ctx.cfg.double_dose_guard_hours = (uint8_t)prv_clamp_i32(val, 1, 12);
    cfg_changed = true;
  }
  if (prv_tuple_as_int32(dict_find(iter, MESSAGE_KEY_CFG_BLISTER_SIZE), &val)) {
    s_ctx.cfg.blister_size = (uint8_t)prv_clamp_i32(val, 1, 90);
    cfg_changed = true;
  }
  if (prv_tuple_as_int32(dict_find(iter, MESSAGE_KEY_CFG_BLISTER_LOW_THRESH), &val)) {
    s_ctx.cfg.blister_low_threshold = (uint8_t)prv_clamp_i32(val, 0, 30);
    cfg_changed = true;
  }
  if (prv_tuple_as_int32(dict_find(iter, MESSAGE_KEY_CFG_BLISTER_REMAINING), &val)) {
    s_ctx.st.blister_remaining = (uint8_t)prv_clamp_i32(val, 0, 255);
    state_changed = true;
    worker_needs_update = true;
  }

  if (cfg_changed) {
    pill_storage_save_config(&s_ctx.cfg);
    worker_needs_update = true;
  }
  if (state_changed) {
    pill_storage_save_state(&s_ctx.st);
  }
  if (worker_needs_update) {
    prv_notify_worker();
  }
  if (cfg_changed || state_changed) {
    prv_notify_ui();
  }
}

static void prv_inbox_dropped(AppMessageResult reason, void *context) {
  (void)context;
  APP_LOG(APP_LOG_LEVEL_WARNING, "AppMessage inbox dropped: %d", (int)reason);
}

static void prv_outbox_sent(DictionaryIterator *iter, void *context) {
  (void)iter;
  (void)context;
}

static void prv_outbox_failed(DictionaryIterator *iter, AppMessageResult reason, void *context) {
  (void)iter;
  (void)context;
  APP_LOG(APP_LOG_LEVEL_WARNING, "AppMessage outbox failed: %d", (int)reason);
}

void app_ctx_init(void) {
  memset(&s_ctx, 0, sizeof(s_ctx));

  PillLocalTime now = pill_time_now();
  pill_storage_load_all(&s_ctx.cfg, &s_ctx.st, &s_ctx.log, now.day_key);

  if (now.day_key > 0) {
    if (s_ctx.st.current_day_key != now.day_key) {
      s_ctx.st.current_day_key = now.day_key;
      s_ctx.st.wake_time = 0;
      s_ctx.st.next_due = 0;
      s_ctx.st.ignored_count = 0;
      s_ctx.st.paused_today = false;
      s_ctx.st.pending_alert = false;
      pill_storage_save_state(&s_ctx.st);
    }

    uint8_t prev_count = s_ctx.log.count;
    pill_log_prune(&s_ctx.log, now.day_key);
    if (s_ctx.log.count != prev_count) {
      pill_storage_save_log(&s_ctx.log);
    }
  }

  // Register AppMessage callbacks before opening AppMessage buffers.
  app_message_register_inbox_received(prv_inbox_received);
  app_message_register_inbox_dropped(prv_inbox_dropped);
  app_message_register_outbox_sent(prv_outbox_sent);
  app_message_register_outbox_failed(prv_outbox_failed);
  AppMessageResult open_res = app_message_open(APP_MSG_INBOX_SIZE, APP_MSG_OUTBOX_SIZE);
  if (open_res != APP_MSG_OK) {
    APP_LOG(APP_LOG_LEVEL_ERROR, "app_message_open failed: %d", (int)open_res);
  }

  app_worker_message_subscribe(prv_worker_msg_handler);
  app_ctx_ensure_worker();

  if (s_ctx.st.sync_pending) {
    app_ctx_try_sync_ha();
  }
}

void app_ctx_deinit(void) {
  prv_cancel_worker_restart_timer();
  s_ctx.on_change = NULL;
  s_ctx.on_alert = NULL;
  app_worker_message_unsubscribe();
  app_message_deregister_callbacks();
}

AppContext *app_ctx_get(void) {
  return &s_ctx;
}

void app_ctx_set_change_cb(AppCtxChangeCallback cb) {
  s_ctx.on_change = cb;
}

void app_ctx_set_alert_cb(AppCtxAlertCallback cb) {
  s_ctx.on_alert = cb;
}

void app_ctx_try_sync_ha(void) {
  if (!s_ctx.st.sync_pending || s_ctx.st.last_event_type == PILL_EVENT_NONE) {
    return;
  }

  DictionaryIterator *iter = NULL;
  AppMessageResult res = app_message_outbox_begin(&iter);
  if (res != APP_MSG_OK || !iter) {
    return;
  }

  PillLocalTime now = pill_time_now();
  int32_t day_key = (now.day_key > 0) ? now.day_key : s_ctx.st.current_day_key;
  int32_t taken_today = (int32_t)pill_count_doses_for_day(&s_ctx.log, day_key);
  int32_t blister_low = pill_is_blister_low(&s_ctx.st, &s_ctx.cfg) ? 1 : 0;

  dict_write_int32(iter, MESSAGE_KEY_EVT_TYPE, (int32_t)s_ctx.st.last_event_type);
  dict_write_int32(iter, MESSAGE_KEY_EVT_TS, s_ctx.st.last_event_ts);
  dict_write_int32(iter, MESSAGE_KEY_EVT_TAKEN_TODAY, taken_today);
  dict_write_int32(iter, MESSAGE_KEY_EVT_DOSES_PER_DAY, (int32_t)s_ctx.cfg.doses_per_day);
  dict_write_int32(iter, MESSAGE_KEY_EVT_BLISTER_REMAINING, (int32_t)s_ctx.st.blister_remaining);
  dict_write_int32(iter, MESSAGE_KEY_EVT_BLISTER_SIZE, (int32_t)s_ctx.cfg.blister_size);
  dict_write_int32(iter, MESSAGE_KEY_EVT_BLISTER_LOW, blister_low);
  dict_write_int32(iter, MESSAGE_KEY_EVT_NEXT_DUE, s_ctx.st.next_due);

  app_message_outbox_send();
}

void app_ctx_record_dose(uint8_t source) {
  PillLocalTime now = pill_time_now();
  prv_reload_persisted(now.day_key, true);
  pill_record_dose(&s_ctx.st, &s_ctx.cfg, &s_ctx.log, now, source);
  pill_storage_save_log(&s_ctx.log);
  pill_storage_save_state(&s_ctx.st);
  prv_notify_worker();
  app_ctx_try_sync_ha();
  prv_notify_ui();
}

bool app_ctx_undo_last_dose(void) {
  PillLocalTime now = pill_time_now();
  prv_reload_persisted(now.day_key, true);
  if (!pill_undo_last_dose(&s_ctx.st, &s_ctx.cfg, &s_ctx.log, now)) {
    return false;
  }
  pill_storage_save_log(&s_ctx.log);
  pill_storage_save_state(&s_ctx.st);
  prv_notify_worker();
  app_ctx_try_sync_ha();
  prv_notify_ui();
  return true;
}

void app_ctx_snooze_manual(uint16_t minutes) {
  PillLocalTime now = pill_time_now();
  prv_reload_persisted(now.day_key, false);
  pill_snooze_manual(&s_ctx.st, &s_ctx.cfg, now, minutes);
  pill_storage_save_state(&s_ctx.st);
  prv_notify_worker();
  app_ctx_try_sync_ha();
  prv_notify_ui();
}

void app_ctx_handle_ignored(void) {
  PillLocalTime now = pill_time_now();
  prv_reload_persisted(now.day_key, false);
  pill_handle_ignored_alert(&s_ctx.st, &s_ctx.cfg, now);
  pill_storage_save_state(&s_ctx.st);
  prv_notify_worker();
  app_ctx_try_sync_ha();
  prv_notify_ui();
}

void app_ctx_handle_quiet_defer(void) {
  PillLocalTime now = pill_time_now();
  prv_reload_persisted(now.day_key, false);
  pill_handle_quiet_defer(&s_ctx.st, &s_ctx.cfg, now);
  pill_storage_save_state(&s_ctx.st);
  prv_notify_worker();
  app_ctx_try_sync_ha();
  prv_notify_ui();
}

void app_ctx_refill_blister(bool add_pack) {
  PillLocalTime now = pill_time_now();
  prv_reload_persisted(now.day_key, false);
  pill_refill_blister(&s_ctx.st, &s_ctx.cfg, now.utc_ts, add_pack);
  pill_storage_save_state(&s_ctx.st);
  prv_notify_worker();
  app_ctx_try_sync_ha();
  prv_notify_ui();
}

void app_ctx_adjust_blister(int delta) {
  PillLocalTime now = pill_time_now();
  prv_reload_persisted(now.day_key, false);
  pill_adjust_blister(&s_ctx.st, delta);
  pill_storage_save_state(&s_ctx.st);
  prv_notify_worker();
  app_ctx_try_sync_ha();
  prv_notify_ui();
}

void app_ctx_toggle_pause_today(void) {
  PillLocalTime now = pill_time_now();
  prv_reload_persisted(now.day_key, false);
  s_ctx.st.paused_today = !s_ctx.st.paused_today;
  if (s_ctx.st.paused_today) {
    s_ctx.st.pending_alert = false;
  }
  pill_storage_save_state(&s_ctx.st);
  prv_notify_worker();
  app_ctx_try_sync_ha();
  prv_notify_ui();
}

AppWorkerResult app_ctx_ensure_worker(void) {
  if (app_worker_is_running()) {
    return APP_WORKER_RESULT_ALREADY_RUNNING;
  }
  return app_worker_launch();
}

AppWorkerResult app_ctx_restart_worker(void) {
  prv_cancel_worker_restart_timer();

  if (!app_worker_is_running()) {
    AppWorkerResult res = app_worker_launch();
    prv_notify_ui();
    return res;
  }

  AppWorkerResult res = app_worker_kill();
  s_worker_restart_tries = 0;
  s_worker_restart_timer =
      app_timer_register(WORKER_RESTART_POLL_MS, prv_worker_restart_poll_cb, NULL);
  prv_notify_ui();
  return res;
}

void app_ctx_vibe_dose_confirmed(void) {
  static const uint32_t k_dose_confirmed_segments[] = {140, 80, 140, 80, 340};
  VibePattern pat = {
      .durations = k_dose_confirmed_segments,
      .num_segments = ARRAY_LENGTH(k_dose_confirmed_segments),
  };
  vibes_cancel();
  vibes_enqueue_custom_pattern(pat);
}
