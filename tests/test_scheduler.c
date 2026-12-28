#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pill_scheduler.h"

static int s_tests_run = 0;
static int s_assertions = 0;

#define ASSERT_TRUE(cond)                                                                      \
  do {                                                                                         \
    s_assertions++;                                                                            \
    if (!(cond)) {                                                                             \
      fprintf(stderr, "FAIL %s:%d: expected true: %s\n", __FILE__, __LINE__, #cond);           \
      exit(1);                                                                                 \
    }                                                                                          \
  } while (0)

#define ASSERT_EQ_INT(expected, actual)                                                        \
  do {                                                                                         \
    s_assertions++;                                                                            \
    long long _e = (long long)(expected);                                                      \
    long long _a = (long long)(actual);                                                        \
    if (_e != _a) {                                                                            \
      fprintf(stderr, "FAIL %s:%d: expected %lld, got %lld (%s)\n", __FILE__, __LINE__, _e,    \
              _a, #actual);                                                                    \
      exit(1);                                                                                 \
    }                                                                                          \
  } while (0)

#define RUN_TEST(fn)                                                                           \
  do {                                                                                         \
    s_tests_run++;                                                                             \
    fn();                                                                                      \
  } while (0)

// Base midnight timestamp for 2026-12-28 00:00:00 UTC (for deterministic arithmetic)
static const int32_t k_day0_midnight = 1798416000;
static const int32_t k_day0_key = 20261228;
static const int32_t k_day1_key = 20261229;

static PillLocalTime make_time(int32_t day_offset, int32_t day_key, uint16_t hour, uint16_t min) {
  uint16_t mod = (uint16_t)(hour * 60 + min);
  PillLocalTime t = {
      .utc_ts = k_day0_midnight + day_offset * PILL_SECONDS_PER_DAY +
                (int32_t)mod * PILL_SECONDS_PER_MINUTE,
      .day_key = day_key,
      .minute_of_day = mod,
  };
  return t;
}

static void test_sizes_and_defaults(void) {
  ASSERT_TRUE(sizeof(PillConfig) <= PILL_PERSIST_MAX_BYTES);
  ASSERT_TRUE(sizeof(PillState) <= PILL_PERSIST_MAX_BYTES);
  ASSERT_TRUE(sizeof(PillLog) <= PILL_PERSIST_MAX_BYTES);

  PillConfig cfg;
  pill_config_init_defaults(&cfg);
  ASSERT_EQ_INT(PILL_SCHEMA_VERSION, cfg.schema_version);
  ASSERT_EQ_INT(2, cfg.doses_per_day);
  ASSERT_EQ_INT(15, cfg.wake_delay_min);
  ASSERT_EQ_INT(12, cfg.interval_hours);
  ASSERT_EQ_INT(0, cfg.night_start_min);
  ASSERT_EQ_INT(480, cfg.night_end_min);
  ASSERT_EQ_INT(30, cfg.night_advance_min);
  ASSERT_EQ_INT(4, cfg.double_dose_guard_hours);
  ASSERT_EQ_INT(28, cfg.blister_size);
  ASSERT_EQ_INT(4, cfg.blister_low_threshold);

  PillState st;
  pill_state_init_defaults(&st, &cfg, k_day0_key);
  ASSERT_EQ_INT(PILL_SCHEMA_VERSION, st.schema_version);
  ASSERT_EQ_INT(k_day0_key, st.current_day_key);
  ASSERT_EQ_INT(28, st.blister_remaining);
  ASSERT_EQ_INT(0, st.wake_time);
  ASSERT_EQ_INT(0, st.next_due);
  ASSERT_EQ_INT(0, st.ignored_count);
  ASSERT_TRUE(!st.paused_today);
  ASSERT_TRUE(!st.pending_alert);
  ASSERT_TRUE(!st.was_sleeping);
  ASSERT_TRUE(!st.sync_pending);

  PillLog log;
  pill_log_init_empty(&log);
  ASSERT_EQ_INT(PILL_SCHEMA_VERSION, log.schema_version);
  ASSERT_EQ_INT(0, log.count);
}

static void test_night_window(void) {
  // Standard 00:00..08:00
  ASSERT_TRUE(pill_is_in_night_window(0, 0, 480));
  ASSERT_TRUE(pill_is_in_night_window(120, 0, 480));
  ASSERT_TRUE(pill_is_in_night_window(479, 0, 480));
  ASSERT_TRUE(!pill_is_in_night_window(480, 0, 480));
  ASSERT_TRUE(!pill_is_in_night_window(1439, 0, 480));

  // Wraparound 23:00..07:00
  ASSERT_TRUE(pill_is_in_night_window(1380, 1380, 420));
  ASSERT_TRUE(pill_is_in_night_window(1410, 1380, 420));
  ASSERT_TRUE(pill_is_in_night_window(0, 1380, 420));
  ASSERT_TRUE(pill_is_in_night_window(419, 1380, 420));
  ASSERT_TRUE(!pill_is_in_night_window(420, 1380, 420));
  ASSERT_TRUE(!pill_is_in_night_window(600, 1380, 420));
  ASSERT_TRUE(!pill_is_in_night_window(1379, 1380, 420));

  // Disabled when start == end
  ASSERT_TRUE(!pill_is_in_night_window(0, 0, 0));
  ASSERT_TRUE(!pill_is_in_night_window(120, 480, 480));
  ASSERT_TRUE(!pill_is_in_night_window(480, 480, 480));
}

static void test_ignored_backoff(void) {
  ASSERT_EQ_INT(10, pill_ignored_backoff_min(0));
  ASSERT_EQ_INT(20, pill_ignored_backoff_min(1));
  ASSERT_EQ_INT(40, pill_ignored_backoff_min(2));
  ASSERT_EQ_INT(60, pill_ignored_backoff_min(3));
  ASSERT_EQ_INT(60, pill_ignored_backoff_min(7));
  ASSERT_EQ_INT(60, pill_ignored_backoff_min(255));
}

static void test_sleep_to_wake_and_alert_launch(void) {
  PillConfig cfg;
  PillState st;
  PillLog log;
  pill_config_init_defaults(&cfg);
  pill_state_init_defaults(&st, &cfg, k_day0_key);
  pill_log_init_empty(&log);

  // Sleeping at 07:30 (night window)
  PillLocalTime t_sleep = make_time(0, k_day0_key, 7, 30);
  PillTickResult r = pill_scheduler_tick(&st, &cfg, &log, t_sleep, true, false);
  ASSERT_TRUE(!r.should_launch_alert);
  ASSERT_TRUE(r.state_changed);
  ASSERT_TRUE(st.was_sleeping);
  ASSERT_EQ_INT(0, st.wake_time);
  ASSERT_EQ_INT(0, st.next_due);

  // Wake up at 08:10 (outside night window)
  PillLocalTime t_wake = make_time(0, k_day0_key, 8, 10);
  r = pill_scheduler_tick(&st, &cfg, &log, t_wake, false, false);
  ASSERT_TRUE(!r.should_launch_alert);
  ASSERT_TRUE(r.state_changed);
  ASSERT_TRUE(!st.was_sleeping);
  ASSERT_EQ_INT(t_wake.utc_ts, st.wake_time);
  ASSERT_EQ_INT(t_wake.utc_ts + 15 * 60, st.next_due);

  // Before due (08:20): no launch, no state change
  PillLocalTime t_before = make_time(0, k_day0_key, 8, 20);
  r = pill_scheduler_tick(&st, &cfg, &log, t_before, false, false);
  ASSERT_TRUE(!r.should_launch_alert);
  ASSERT_TRUE(!r.state_changed);

  // At due (08:25): launch alert!
  PillLocalTime t_due = make_time(0, k_day0_key, 8, 25);
  r = pill_scheduler_tick(&st, &cfg, &log, t_due, false, false);
  ASSERT_TRUE(r.should_launch_alert);
  ASSERT_TRUE(r.state_changed);
  ASSERT_TRUE(st.pending_alert);

  // While pending_alert is already set, next tick does not re-launch
  PillLocalTime t_due2 = make_time(0, k_day0_key, 8, 26);
  r = pill_scheduler_tick(&st, &cfg, &log, t_due2, false, false);
  ASSERT_TRUE(!r.should_launch_alert);
  ASSERT_TRUE(!r.state_changed);
}

static void test_no_sleep_fallback(void) {
  PillConfig cfg;
  PillState st;
  PillLog log;
  pill_config_init_defaults(&cfg);
  pill_state_init_defaults(&st, &cfg, k_day0_key);
  pill_log_init_empty(&log);

  // Never detected sleeping; at 08:00 (end of night window), fallback schedules Dose 1
  PillLocalTime t_0800 = make_time(0, k_day0_key, 8, 0);
  PillTickResult r = pill_scheduler_tick(&st, &cfg, &log, t_0800, false, false);
  ASSERT_TRUE(!r.should_launch_alert);
  ASSERT_TRUE(r.state_changed);
  ASSERT_EQ_INT(t_0800.utc_ts, st.wake_time);
  ASSERT_EQ_INT(t_0800.utc_ts + 15 * 60, st.next_due);
}

static void test_early_manual_dose_before_night_end(void) {
  PillConfig cfg;
  PillState st;
  PillLog log;
  pill_config_init_defaults(&cfg);
  pill_state_init_defaults(&st, &cfg, k_day0_key);
  pill_log_init_empty(&log);

  // User wakes early at 06:30 and manually takes Dose 1
  PillLocalTime t_0630 = make_time(0, k_day0_key, 6, 30);
  pill_record_dose(&st, &cfg, &log, t_0630, PILL_SOURCE_MANUAL);
  ASSERT_EQ_INT(t_0630.utc_ts, st.wake_time);
  ASSERT_EQ_INT(27, st.blister_remaining);
  ASSERT_EQ_INT(t_0630.utc_ts + 12 * 3600, st.next_due); // 18:30

  // Worker ticks at 06:31 (still in night window): must NOT discard 18:30 next_due
  PillLocalTime t_0631 = make_time(0, k_day0_key, 6, 31);
  PillTickResult r = pill_scheduler_tick(&st, &cfg, &log, t_0631, false, false);
  ASSERT_TRUE(!r.should_launch_alert);
  ASSERT_EQ_INT(t_0630.utc_ts + 12 * 3600, st.next_due);

  // Worker ticks at 08:00 (night ends): must NOT schedule Dose 1 at 08:15
  PillLocalTime t_0800 = make_time(0, k_day0_key, 8, 0);
  r = pill_scheduler_tick(&st, &cfg, &log, t_0800, false, false);
  ASSERT_TRUE(!r.should_launch_alert);
  ASSERT_EQ_INT(t_0630.utc_ts, st.wake_time);
  ASSERT_EQ_INT(t_0630.utc_ts + 12 * 3600, st.next_due);
}

static void test_sleep_and_night_discard(void) {
  PillConfig cfg;
  PillState st;
  PillLog log;
  pill_config_init_defaults(&cfg);
  pill_state_init_defaults(&st, &cfg, k_day0_key);
  pill_log_init_empty(&log);

  // Case 1: Sleeping when dose is due -> silences & discards
  PillLocalTime t_2100 = make_time(0, k_day0_key, 21, 0);
  st.wake_time = make_time(0, k_day0_key, 8, 0).utc_ts;
  st.next_due = t_2100.utc_ts;
  st.ignored_count = 2;
  st.pending_alert = true;

  PillTickResult r = pill_scheduler_tick(&st, &cfg, &log, t_2100, true, false);
  ASSERT_TRUE(!r.should_launch_alert);
  ASSERT_TRUE(r.state_changed);
  ASSERT_EQ_INT(0, st.next_due);
  ASSERT_TRUE(!st.pending_alert);
  ASSERT_EQ_INT(0, st.ignored_count);

  // Case 2: Daytime nap while future next_due is hours away -> preserves next_due
  PillLocalTime t_1400 = make_time(0, k_day0_key, 14, 0);
  st.next_due = t_2100.utc_ts;
  st.pending_alert = false;
  r = pill_scheduler_tick(&st, &cfg, &log, t_1400, true, false);
  ASSERT_TRUE(!r.should_launch_alert);
  ASSERT_EQ_INT(t_2100.utc_ts, st.next_due);

  // Case 3: Overdue next_due entering night window (wraparound 23:00..07:00) -> discards
  cfg.night_start_min = 1380;
  cfg.night_end_min = 420;
  PillLocalTime t_2305 = make_time(0, k_day0_key, 23, 5);
  st.next_due = make_time(0, k_day0_key, 22, 30).utc_ts;
  st.ignored_count = 1;
  st.pending_alert = false;
  r = pill_scheduler_tick(&st, &cfg, &log, t_2305, false, false);
  ASSERT_TRUE(!r.should_launch_alert);
  ASSERT_TRUE(r.state_changed);
  ASSERT_EQ_INT(0, st.next_due);
  ASSERT_EQ_INT(0, st.ignored_count);
  ASSERT_TRUE(!st.pending_alert);

  // Case 4: Dose deferred to exact night_end (08:00) is NOT discarded at 07:59:30
  pill_config_init_defaults(&cfg);
  st.next_due = make_time(0, k_day0_key, 8, 0).utc_ts;
  PillLocalTime t_075930 = make_time(0, k_day0_key, 7, 59);
  t_075930.utc_ts += 30;
  r = pill_scheduler_tick(&st, &cfg, &log, t_075930, false, false);
  ASSERT_TRUE(!r.should_launch_alert);
  ASSERT_EQ_INT(make_time(0, k_day0_key, 8, 0).utc_ts, st.next_due);
}

static void test_quiet_time_and_paused_today(void) {
  PillConfig cfg;
  PillState st;
  PillLog log;
  pill_config_init_defaults(&cfg);
  pill_state_init_defaults(&st, &cfg, k_day0_key);
  pill_log_init_empty(&log);

  PillLocalTime t_1000 = make_time(0, k_day0_key, 10, 0);
  st.wake_time = make_time(0, k_day0_key, 8, 0).utc_ts;
  st.next_due = t_1000.utc_ts;
  st.ignored_count = 1;

  // Quiet Time active when due: does NOT launch, defers by 10m, keeps ignored_count
  PillTickResult r = pill_scheduler_tick(&st, &cfg, &log, t_1000, false, true);
  ASSERT_TRUE(!r.should_launch_alert);
  ASSERT_TRUE(r.state_changed);
  ASSERT_TRUE(!st.pending_alert);
  ASSERT_EQ_INT(t_1000.utc_ts + 10 * 60, st.next_due);
  ASSERT_EQ_INT(1, st.ignored_count);

  // Direct pill_handle_quiet_defer (outside night window)
  st.pending_alert = true;
  PillLocalTime t_1010 = make_time(0, k_day0_key, 10, 10);
  pill_handle_quiet_defer(&st, &cfg, t_1010);
  ASSERT_TRUE(!st.pending_alert);
  ASSERT_EQ_INT(t_1010.utc_ts + 10 * 60, st.next_due);
  ASSERT_EQ_INT(1, st.ignored_count);

  // Quiet defer landing in standard night window (00:00..08:00) -> next_due = 0
  st.pending_alert = true;
  PillLocalTime t_2355 = make_time(0, k_day0_key, 23, 55);
  pill_handle_quiet_defer(&st, &cfg, t_2355);
  ASSERT_TRUE(!st.pending_alert);
  ASSERT_EQ_INT(0, st.next_due);

  // Quiet defer landing in wraparound night window (23:00..07:00) -> next_due = 0
  cfg.night_start_min = 1380;
  cfg.night_end_min = 420;
  st.pending_alert = true;
  PillLocalTime t_2255 = make_time(0, k_day0_key, 22, 55);
  pill_handle_quiet_defer(&st, &cfg, t_2255);
  ASSERT_TRUE(!st.pending_alert);
  ASSERT_EQ_INT(0, st.next_due);

  // Quiet time via pill_scheduler_tick at 22:55 with wraparound night window -> next_due = 0
  st.next_due = t_2255.utc_ts;
  r = pill_scheduler_tick(&st, &cfg, &log, t_2255, false, true);
  ASSERT_TRUE(!r.should_launch_alert);
  ASSERT_TRUE(r.state_changed);
  ASSERT_TRUE(!st.pending_alert);
  ASSERT_EQ_INT(0, st.next_due);

  // Restore defaults for paused_today check
  pill_config_init_defaults(&cfg);
  st.next_due = make_time(0, k_day0_key, 10, 20).utc_ts;

  // Paused today: does NOT launch alert
  st.paused_today = true;
  PillLocalTime t_1020 = make_time(0, k_day0_key, 10, 20);
  r = pill_scheduler_tick(&st, &cfg, &log, t_1020, false, false);
  ASSERT_TRUE(!r.should_launch_alert);
  ASSERT_TRUE(!st.pending_alert);
}

static void test_day_rollover(void) {
  PillConfig cfg;
  PillState st;
  PillLog log;
  pill_config_init_defaults(&cfg);
  pill_state_init_defaults(&st, &cfg, k_day0_key);
  pill_log_init_empty(&log);

  st.wake_time = make_time(0, k_day0_key, 8, 0).utc_ts;
  st.next_due = make_time(0, k_day0_key, 22, 0).utc_ts;
  st.ignored_count = 3;
  st.paused_today = true;
  st.pending_alert = true;
  st.was_sleeping = true;
  st.blister_remaining = 17;
  st.sync_pending = true;
  st.last_event_type = PILL_EVENT_DOSE_TAKEN;
  st.last_event_ts = make_time(0, k_day0_key, 10, 0).utc_ts;

  // Day rolls over to 20261229 at 00:30 (in night window 00:00..08:00)
  PillLocalTime t_next = make_time(1, k_day1_key, 0, 30);
  PillTickResult r = pill_scheduler_tick(&st, &cfg, &log, t_next, true, false);
  ASSERT_TRUE(!r.should_launch_alert);
  ASSERT_TRUE(r.state_changed);

  // Daily fields reset
  ASSERT_EQ_INT(k_day1_key, st.current_day_key);
  ASSERT_EQ_INT(0, st.wake_time);
  ASSERT_EQ_INT(0, st.next_due);
  ASSERT_EQ_INT(0, st.ignored_count);
  ASSERT_TRUE(!st.paused_today);
  ASSERT_TRUE(!st.pending_alert);

  // Persistent fields preserved
  ASSERT_EQ_INT(17, st.blister_remaining);
  ASSERT_TRUE(st.was_sleeping);
  ASSERT_TRUE(st.sync_pending);
  ASSERT_EQ_INT(PILL_EVENT_DOSE_TAKEN, st.last_event_type);
  ASSERT_EQ_INT(make_time(0, k_day0_key, 10, 0).utc_ts, st.last_event_ts);
}

static void test_record_dose_and_prenight_advance(void) {
  PillConfig cfg;
  PillState st;
  PillLog log;
  pill_config_init_defaults(&cfg);

  // 1) Normal dose at 10:00 -> next_due = 22:00
  pill_state_init_defaults(&st, &cfg, k_day0_key);
  pill_log_init_empty(&log);
  st.ignored_count = 2;
  st.pending_alert = true;

  PillLocalTime t_1000 = make_time(0, k_day0_key, 10, 0);
  pill_record_dose(&st, &cfg, &log, t_1000, PILL_SOURCE_ALERT);
  ASSERT_EQ_INT(1, log.count);
  ASSERT_EQ_INT(27, st.blister_remaining);
  ASSERT_EQ_INT(make_time(0, k_day0_key, 22, 0).utc_ts, st.next_due);
  ASSERT_EQ_INT(0, st.ignored_count);
  ASSERT_TRUE(!st.pending_alert);
  ASSERT_TRUE(st.sync_pending);
  ASSERT_EQ_INT(PILL_EVENT_DOSE_TAKEN, st.last_event_type);
  ASSERT_EQ_INT(t_1000.utc_ts, st.last_event_ts);
  ASSERT_EQ_INT(t_1000.utc_ts, st.wake_time);

  // Second dose at 22:00 -> daily quota met, next_due = 0
  PillLocalTime t_2200 = make_time(0, k_day0_key, 22, 0);
  pill_record_dose(&st, &cfg, &log, t_2200, PILL_SOURCE_ALERT);
  ASSERT_EQ_INT(2, log.count);
  ASSERT_EQ_INT(26, st.blister_remaining);
  ASSERT_EQ_INT(0, st.next_due);

  // 2) Pre-night advance: 13:00 + 12h = 01:00 (in 00:00..08:00) -> 23:30
  pill_state_init_defaults(&st, &cfg, k_day0_key);
  pill_log_init_empty(&log);
  PillLocalTime t_1300 = make_time(0, k_day0_key, 13, 0);
  pill_record_dose(&st, &cfg, &log, t_1300, PILL_SOURCE_MANUAL);
  ASSERT_EQ_INT(make_time(0, k_day0_key, 23, 30).utc_ts, st.next_due);

  // 3) Unsafe pre-night advance blocked by 4h guard: 21:00 -> 23:30 is only 2.5h away -> 0
  pill_state_init_defaults(&st, &cfg, k_day0_key);
  pill_log_init_empty(&log);
  PillLocalTime t_2100 = make_time(0, k_day0_key, 21, 0);
  pill_record_dose(&st, &cfg, &log, t_2100, PILL_SOURCE_MANUAL);
  ASSERT_EQ_INT(0, st.next_due);

  // 4) Exact 4h guard boundary: 19:30 -> 23:30 is exactly 4h -> allowed
  pill_state_init_defaults(&st, &cfg, k_day0_key);
  pill_log_init_empty(&log);
  PillLocalTime t_1930 = make_time(0, k_day0_key, 19, 30);
  pill_record_dose(&st, &cfg, &log, t_1930, PILL_SOURCE_MANUAL);
  ASSERT_EQ_INT(make_time(0, k_day0_key, 23, 30).utc_ts, st.next_due);

  // 5) Wraparound night 23:00..07:00
  cfg.night_start_min = 1380;
  cfg.night_end_min = 420;
  pill_state_init_defaults(&st, &cfg, k_day0_key);
  pill_log_init_empty(&log);
  PillLocalTime t_1200 = make_time(0, k_day0_key, 12, 0);
  pill_record_dose(&st, &cfg, &log, t_1200, PILL_SOURCE_MANUAL);
  ASSERT_EQ_INT(make_time(0, k_day0_key, 22, 30).utc_ts, st.next_due);

  // Unsafe wraparound: 19:00 -> 22:30 is 3.5h < 4h -> 0
  pill_state_init_defaults(&st, &cfg, k_day0_key);
  pill_log_init_empty(&log);
  PillLocalTime t_1900 = make_time(0, k_day0_key, 19, 0);
  pill_record_dose(&st, &cfg, &log, t_1900, PILL_SOURCE_MANUAL);
  ASSERT_EQ_INT(0, st.next_due);

  // 6) Blister 0 floor (no underflow)
  pill_config_init_defaults(&cfg);
  pill_state_init_defaults(&st, &cfg, k_day0_key);
  pill_log_init_empty(&log);
  st.blister_remaining = 0;
  pill_record_dose(&st, &cfg, &log, t_1000, PILL_SOURCE_MANUAL);
  ASSERT_EQ_INT(0, st.blister_remaining);
}

static void test_double_dose_risk(void) {
  PillConfig cfg;
  PillState st;
  PillLog log;
  pill_config_init_defaults(&cfg);
  pill_state_init_defaults(&st, &cfg, k_day0_key);
  pill_log_init_empty(&log);

  int32_t last_ts = -1;
  PillLocalTime t_1000 = make_time(0, k_day0_key, 10, 0);
  ASSERT_TRUE(!pill_is_double_dose_risk(&log, &cfg, t_1000.utc_ts, &last_ts));
  ASSERT_EQ_INT(0, last_ts);

  pill_record_dose(&st, &cfg, &log, t_1000, PILL_SOURCE_MANUAL);

  // 2h later -> risk!
  ASSERT_TRUE(pill_is_double_dose_risk(&log, &cfg, t_1000.utc_ts + 2 * 3600, &last_ts));
  ASSERT_EQ_INT(t_1000.utc_ts, last_ts);

  // Exactly 4h later -> safe
  ASSERT_TRUE(!pill_is_double_dose_risk(&log, &cfg, t_1000.utc_ts + 4 * 3600, &last_ts));

  // 5h later -> safe
  ASSERT_TRUE(!pill_is_double_dose_risk(&log, &cfg, t_1000.utc_ts + 5 * 3600, NULL));
}

static void test_undo_last_dose(void) {
  PillConfig cfg;
  PillState st;
  PillLog log;
  pill_config_init_defaults(&cfg);
  pill_state_init_defaults(&st, &cfg, k_day0_key);
  pill_log_init_empty(&log);

  PillLocalTime t_1000 = make_time(0, k_day0_key, 10, 0);
  // Undo on empty log -> false
  ASSERT_TRUE(!pill_undo_last_dose(&st, &cfg, &log, t_1000));

  // Record 1 dose at 10:00, then undo at 10:05
  pill_record_dose(&st, &cfg, &log, t_1000, PILL_SOURCE_MANUAL);
  ASSERT_EQ_INT(27, st.blister_remaining);
  ASSERT_EQ_INT(1, log.count);

  PillLocalTime t_1005 = make_time(0, k_day0_key, 10, 5);
  ASSERT_TRUE(pill_undo_last_dose(&st, &cfg, &log, t_1005));
  ASSERT_EQ_INT(0, log.count);
  ASSERT_EQ_INT(28, st.blister_remaining);
  ASSERT_TRUE(st.sync_pending);
  ASSERT_EQ_INT(PILL_EVENT_DOSE_UNDONE, st.last_event_type);
  ASSERT_EQ_INT(t_1005.utc_ts, st.last_event_ts);
  // wake_time was 10:00 -> wake_due 10:15 is still in the future
  ASSERT_EQ_INT(make_time(0, k_day0_key, 10, 15).utc_ts, st.next_due);

  // Record 2 doses (08:00 and 10:00), undo second at 10:05 -> next_due recomputes to 20:00
  pill_state_init_defaults(&st, &cfg, k_day0_key);
  pill_log_init_empty(&log);
  PillLocalTime t_0800 = make_time(0, k_day0_key, 8, 0);
  pill_record_dose(&st, &cfg, &log, t_0800, PILL_SOURCE_ALERT);
  pill_record_dose(&st, &cfg, &log, t_1000, PILL_SOURCE_MANUAL);
  ASSERT_EQ_INT(0, st.next_due);

  ASSERT_TRUE(pill_undo_last_dose(&st, &cfg, &log, t_1005));
  ASSERT_EQ_INT(1, log.count);
  ASSERT_EQ_INT(27, st.blister_remaining);
  ASSERT_EQ_INT(make_time(0, k_day0_key, 20, 0).utc_ts, st.next_due);

  // Undo caps blister_remaining at 255
  st.blister_remaining = 255;
  ASSERT_TRUE(pill_undo_last_dose(&st, &cfg, &log, t_1005));
  ASSERT_EQ_INT(255, st.blister_remaining);

  // Undo early manual dose during night resets wake_time so morning Dose 1 still fires
  pill_state_init_defaults(&st, &cfg, k_day0_key);
  pill_log_init_empty(&log);
  PillLocalTime t_0630 = make_time(0, k_day0_key, 6, 30);
  PillLocalTime t_0631 = make_time(0, k_day0_key, 6, 31);
  pill_record_dose(&st, &cfg, &log, t_0630, PILL_SOURCE_MANUAL);
  ASSERT_EQ_INT(t_0630.utc_ts, st.wake_time);
  ASSERT_TRUE(pill_undo_last_dose(&st, &cfg, &log, t_0631));
  ASSERT_EQ_INT(0, st.wake_time);
  ASSERT_EQ_INT(0, st.next_due);

  // Undo clamps corrupted log->count > PILL_LOG_MAX before indexing entries
  pill_state_init_defaults(&st, &cfg, k_day0_key);
  pill_log_init_empty(&log);
  for (uint8_t i = 0; i < PILL_LOG_MAX; i++) {
    log.entries[i] = (PillLogEntry){
        .timestamp = k_day0_midnight + 30000 + (int32_t)i * 60,
        .day_key = 20261227,
        .source = PILL_SOURCE_MANUAL,
    };
  }
  log.count = PILL_LOG_MAX + 5;
  st.blister_remaining = 10;
  ASSERT_TRUE(pill_undo_last_dose(&st, &cfg, &log, t_1005));
  ASSERT_EQ_INT(PILL_LOG_MAX - 1, log.count);
  ASSERT_EQ_INT(11, st.blister_remaining);
}

static void test_snooze_and_ignored_escalation(void) {
  PillConfig cfg;
  PillState st;
  pill_config_init_defaults(&cfg);
  pill_state_init_defaults(&st, &cfg, k_day0_key);

  // Manual snooze resets ignored_count and pending_alert
  st.ignored_count = 3;
  st.pending_alert = true;
  PillLocalTime t_1000 = make_time(0, k_day0_key, 10, 0);
  pill_snooze_manual(&st, &cfg, t_1000, 30);
  ASSERT_EQ_INT(make_time(0, k_day0_key, 10, 30).utc_ts, st.next_due);
  ASSERT_EQ_INT(0, st.ignored_count);
  ASSERT_TRUE(!st.pending_alert);

  // Manual snooze into night window -> next_due = 0
  PillLocalTime t_2345 = make_time(0, k_day0_key, 23, 45);
  pill_snooze_manual(&st, &cfg, t_2345, 30);
  ASSERT_EQ_INT(0, st.next_due);

  // Escalating ignored backoff: 10 -> 20 -> 40 -> 60 -> 60
  pill_state_init_defaults(&st, &cfg, k_day0_key);
  st.pending_alert = true;
  pill_handle_ignored_alert(&st, &cfg, make_time(0, k_day0_key, 10, 0));
  ASSERT_EQ_INT(make_time(0, k_day0_key, 10, 10).utc_ts, st.next_due);
  ASSERT_EQ_INT(1, st.ignored_count);
  ASSERT_TRUE(!st.pending_alert);

  pill_handle_ignored_alert(&st, &cfg, make_time(0, k_day0_key, 10, 10));
  ASSERT_EQ_INT(make_time(0, k_day0_key, 10, 30).utc_ts, st.next_due);
  ASSERT_EQ_INT(2, st.ignored_count);

  pill_handle_ignored_alert(&st, &cfg, make_time(0, k_day0_key, 10, 30));
  ASSERT_EQ_INT(make_time(0, k_day0_key, 11, 10).utc_ts, st.next_due);
  ASSERT_EQ_INT(3, st.ignored_count);

  pill_handle_ignored_alert(&st, &cfg, make_time(0, k_day0_key, 11, 10));
  ASSERT_EQ_INT(make_time(0, k_day0_key, 12, 10).utc_ts, st.next_due);
  ASSERT_EQ_INT(4, st.ignored_count);

  pill_handle_ignored_alert(&st, &cfg, make_time(0, k_day0_key, 12, 10));
  ASSERT_EQ_INT(make_time(0, k_day0_key, 13, 10).utc_ts, st.next_due);
  ASSERT_EQ_INT(5, st.ignored_count);

  // Ignored alert whose backoff lands in night window -> next_due = 0
  pill_state_init_defaults(&st, &cfg, k_day0_key);
  pill_handle_ignored_alert(&st, &cfg, make_time(0, k_day0_key, 23, 55));
  ASSERT_EQ_INT(0, st.next_due);
}

static void test_blister_operations(void) {
  PillConfig cfg;
  PillState st;
  pill_config_init_defaults(&cfg);
  pill_state_init_defaults(&st, &cfg, k_day0_key);

  st.blister_remaining = 5;
  ASSERT_TRUE(!pill_is_blister_low(&st, &cfg));
  st.blister_remaining = 4;
  ASSERT_TRUE(pill_is_blister_low(&st, &cfg));
  st.blister_remaining = 0;
  ASSERT_TRUE(pill_is_blister_low(&st, &cfg));

  // Refill replace (add_pack = false)
  st.blister_remaining = 2;
  int32_t ts = make_time(0, k_day0_key, 12, 0).utc_ts;
  pill_refill_blister(&st, &cfg, ts, false);
  ASSERT_EQ_INT(28, st.blister_remaining);
  ASSERT_TRUE(st.sync_pending);
  ASSERT_EQ_INT(PILL_EVENT_BLISTER_REFILLED, st.last_event_type);
  ASSERT_EQ_INT(ts, st.last_event_ts);

  // Refill add pack (add_pack = true)
  st.blister_remaining = 2;
  st.sync_pending = false;
  pill_refill_blister(&st, &cfg, ts + 60, true);
  ASSERT_EQ_INT(30, st.blister_remaining);
  ASSERT_TRUE(st.sync_pending);
  ASSERT_EQ_INT(PILL_EVENT_BLISTER_REFILLED, st.last_event_type);

  // Refill add pack caps at 255
  st.blister_remaining = 240;
  pill_refill_blister(&st, &cfg, ts + 120, true);
  ASSERT_EQ_INT(255, st.blister_remaining);

  // Adjust blister +/- with clamping
  st.blister_remaining = 1;
  pill_adjust_blister(&st, -5);
  ASSERT_EQ_INT(0, st.blister_remaining);
  pill_adjust_blister(&st, 3);
  ASSERT_EQ_INT(3, st.blister_remaining);
  pill_adjust_blister(&st, 300);
  ASSERT_EQ_INT(255, st.blister_remaining);
}

static void test_log_prune_and_capacity(void) {
  PillLog log;
  pill_log_init_empty(&log);

  // Add entries across 4 days: 20261225 (3 days ago), 20261226, 20261227, 20261228
  int32_t days[4] = {20261225, 20261226, 20261227, 20261228};
  for (int i = 0; i < 4; i++) {
    log.entries[log.count].day_key = days[i];
    log.entries[log.count].timestamp = k_day0_midnight + (i - 3) * PILL_SECONDS_PER_DAY + 36000;
    log.entries[log.count].source = PILL_SOURCE_ALERT;
    log.count++;
  }

  pill_log_prune(&log, 20261228);
  ASSERT_EQ_INT(3, log.count);
  ASSERT_EQ_INT(0, pill_count_doses_for_day(&log, 20261225));
  ASSERT_EQ_INT(1, pill_count_doses_for_day(&log, 20261226));
  ASSERT_EQ_INT(1, pill_count_doses_for_day(&log, 20261227));
  ASSERT_EQ_INT(1, pill_count_doses_for_day(&log, 20261228));

  // Month boundary (non-leap year: 2026-03-01 -> keep 20260227..20260301, drop 20260226)
  pill_log_init_empty(&log);
  log.entries[0] = (PillLogEntry){.timestamp = 1, .day_key = 20260226, .source = PILL_SOURCE_ALERT};
  log.entries[1] = (PillLogEntry){.timestamp = 2, .day_key = 20260227, .source = PILL_SOURCE_ALERT};
  log.entries[2] = (PillLogEntry){.timestamp = 3, .day_key = 20260228, .source = PILL_SOURCE_ALERT};
  log.entries[3] = (PillLogEntry){.timestamp = 4, .day_key = 20260301, .source = PILL_SOURCE_ALERT};
  log.count = 4;
  pill_log_prune(&log, 20260301);
  ASSERT_EQ_INT(3, log.count);
  ASSERT_EQ_INT(20260227, log.entries[0].day_key);

  // Leap year boundary (2024-03-01 -> keep 20240228..20240301, drop 20240227)
  pill_log_init_empty(&log);
  log.entries[0] = (PillLogEntry){.timestamp = 1, .day_key = 20240227, .source = PILL_SOURCE_ALERT};
  log.entries[1] = (PillLogEntry){.timestamp = 2, .day_key = 20240228, .source = PILL_SOURCE_ALERT};
  log.entries[2] = (PillLogEntry){.timestamp = 3, .day_key = 20240229, .source = PILL_SOURCE_ALERT};
  log.entries[3] = (PillLogEntry){.timestamp = 4, .day_key = 20240301, .source = PILL_SOURCE_ALERT};
  log.count = 4;
  pill_log_prune(&log, 20240301);
  ASSERT_EQ_INT(3, log.count);
  ASSERT_EQ_INT(20240228, log.entries[0].day_key);

  // Year boundary (2027-01-01 -> keep 20261230..20270101, drop 20261229)
  pill_log_init_empty(&log);
  log.entries[0] = (PillLogEntry){.timestamp = 1, .day_key = 20261229, .source = PILL_SOURCE_ALERT};
  log.entries[1] = (PillLogEntry){.timestamp = 2, .day_key = 20261230, .source = PILL_SOURCE_ALERT};
  log.entries[2] = (PillLogEntry){.timestamp = 3, .day_key = 20261231, .source = PILL_SOURCE_ALERT};
  log.entries[3] = (PillLogEntry){.timestamp = 4, .day_key = 20270101, .source = PILL_SOURCE_ALERT};
  log.count = 4;
  pill_log_prune(&log, 20270101);
  ASSERT_EQ_INT(3, log.count);
  ASSERT_EQ_INT(20261230, log.entries[0].day_key);

  // Capacity overflow: recording beyond PILL_LOG_MAX evicts oldest entry
  PillConfig cfg;
  PillState st;
  pill_config_init_defaults(&cfg);
  pill_state_init_defaults(&st, &cfg, k_day0_key);
  pill_log_init_empty(&log);
  for (int i = 0; i < PILL_LOG_MAX + 3; i++) {
    PillLocalTime t = {
        .utc_ts = k_day0_midnight + 30000 + i * 60,
        .day_key = k_day0_key,
        .minute_of_day = (uint16_t)(500 + i),
    };
    pill_record_dose(&st, &cfg, &log, t, PILL_SOURCE_MANUAL);
  }
  ASSERT_EQ_INT(PILL_LOG_MAX, log.count);
  ASSERT_EQ_INT(k_day0_midnight + 30000 + 3 * 60, log.entries[0].timestamp);
  ASSERT_EQ_INT(k_day0_midnight + 30000 + (PILL_LOG_MAX + 2) * 60,
                log.entries[PILL_LOG_MAX - 1].timestamp);
}

int main(void) {
  RUN_TEST(test_sizes_and_defaults);
  RUN_TEST(test_night_window);
  RUN_TEST(test_ignored_backoff);
  RUN_TEST(test_sleep_to_wake_and_alert_launch);
  RUN_TEST(test_no_sleep_fallback);
  RUN_TEST(test_early_manual_dose_before_night_end);
  RUN_TEST(test_sleep_and_night_discard);
  RUN_TEST(test_quiet_time_and_paused_today);
  RUN_TEST(test_day_rollover);
  RUN_TEST(test_record_dose_and_prenight_advance);
  RUN_TEST(test_double_dose_risk);
  RUN_TEST(test_undo_last_dose);
  RUN_TEST(test_snooze_and_ignored_escalation);
  RUN_TEST(test_blister_operations);
  RUN_TEST(test_log_prune_and_capacity);

  printf("OK: %d tests, %d assertions passed (sizeof Config=%zu, State=%zu, Log=%zu)\n",
         s_tests_run, s_assertions, sizeof(PillConfig), sizeof(PillState), sizeof(PillLog));
  return 0;
}
