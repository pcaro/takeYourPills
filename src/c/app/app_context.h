#pragma once

#include <pebble.h>

#include "pill_types.h"

typedef void (*AppCtxChangeCallback)(void);

typedef struct {
  PillConfig cfg;
  PillState st;
  PillLog log;
  AppCtxChangeCallback on_change;
} AppContext;

void app_ctx_init(void);
void app_ctx_deinit(void);

AppContext *app_ctx_get(void);
void app_ctx_set_change_cb(AppCtxChangeCallback cb);

void app_ctx_try_sync_ha(void);

void app_ctx_record_dose(uint8_t source);
bool app_ctx_undo_last_dose(void);
void app_ctx_snooze_manual(uint16_t minutes);
void app_ctx_handle_ignored(void);
void app_ctx_handle_quiet_defer(void);
void app_ctx_clear_pending_alert(void);
void app_ctx_refill_blister(bool add_pack);
void app_ctx_adjust_blister(int delta);
void app_ctx_toggle_pause_today(void);

AppWorkerResult app_ctx_ensure_worker(void);
AppWorkerResult app_ctx_restart_worker(void);
