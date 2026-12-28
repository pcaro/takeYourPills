#include <pebble_worker.h>

#include "pill_scheduler.h"
#include "pill_storage.h"

// Keep worker buffers static to stay well within the 10 KB total worker budget
// (health_service_events_subscribe reserves up to 2 KB on the heap).
static PillConfig s_cfg;
static PillState s_st;
static PillLog s_log;

static void prv_evaluate(void) {
  PillLocalTime now = pill_time_now();
  pill_storage_load_all(&s_cfg, &s_st, &s_log, now.day_key);

  HealthActivityMask activities = health_service_peek_current_activities();
  bool is_sleeping = (activities & (HealthActivitySleep | HealthActivityRestfulSleep)) != 0;

  // quiet_time_is_active() is unavailable in pebble_worker.h; the foreground app
  // silently checks Quiet Time before showing any UI or vibrating.
  PillTickResult res = pill_scheduler_tick(&s_st, &s_cfg, &s_log, now, is_sleeping, false);
  if (res.state_changed) {
    pill_storage_save_state(&s_st);
  }
  if (res.should_launch_alert) {
    AppWorkerMessage msg = {
        .data0 = 0,
        .data1 = 0,
        .data2 = 0,
    };
    app_worker_send_message(WORKER_MSG_ALERT_DUE, &msg);
    worker_launch_app();
  } else if (res.state_changed) {
    AppWorkerMessage msg = {
        .data0 = 0,
        .data1 = 0,
        .data2 = 0,
    };
    app_worker_send_message(WORKER_MSG_STATE_CHANGED, &msg);
  }
}

static void prv_health_handler(HealthEventType event, void *context) {
  (void)context;
  if (event == HealthEventSleepUpdate || event == HealthEventSignificantUpdate) {
    prv_evaluate();
  }
}

static void prv_tick_handler(struct tm *tick_time, TimeUnits units_changed) {
  (void)tick_time;
  (void)units_changed;
  prv_evaluate();
}

static void prv_worker_msg_handler(uint16_t type, AppWorkerMessage *data) {
  (void)data;
  if (type == WORKER_MSG_STATE_UPDATED) {
    prv_evaluate();
  }
}

static void prv_init(void) {
  health_service_events_subscribe(prv_health_handler, NULL);
  tick_timer_service_subscribe(MINUTE_UNIT, prv_tick_handler);
  app_worker_message_subscribe(prv_worker_msg_handler);
  prv_evaluate();
}

static void prv_deinit(void) {
  app_worker_message_unsubscribe();
  tick_timer_service_unsubscribe();
  health_service_events_unsubscribe();
}

int main(void) {
  prv_init();
  worker_event_loop();
  prv_deinit();
  return 0;
}
