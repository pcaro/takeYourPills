#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define PILL_SCHEMA_VERSION 1
#define PILL_PERSIST_MAX_BYTES 256

#define PILL_PERSIST_KEY_CONFIG 1
#define PILL_PERSIST_KEY_STATE  2
#define PILL_PERSIST_KEY_LOG    3

#define WORKER_MSG_STATE_UPDATED 1
#define WORKER_MSG_ALERT_DUE     2
#define WORKER_MSG_STATE_CHANGED 3

#define PILL_DEFAULT_DOSES_PER_DAY         2
#define PILL_DEFAULT_WAKE_DELAY_MIN        15
#define PILL_DEFAULT_INTERVAL_HOURS        12
#define PILL_DEFAULT_NIGHT_START_MIN       0
#define PILL_DEFAULT_NIGHT_END_MIN         480
#define PILL_DEFAULT_NIGHT_ADVANCE_MIN     30
#define PILL_DEFAULT_DOUBLE_DOSE_GUARD_H   4
#define PILL_DEFAULT_BLISTER_SIZE          28
#define PILL_DEFAULT_BLISTER_LOW_THRESHOLD 4

#define PILL_QUIET_DEFER_MIN     10
#define PILL_LOG_RETENTION_DAYS  3
#define PILL_LOG_MAX             20

#define PILL_MINUTES_PER_DAY     1440
#define PILL_SECONDS_PER_MINUTE  60
#define PILL_SECONDS_PER_HOUR    3600
#define PILL_SECONDS_PER_DAY     86400

typedef enum {
  PILL_SOURCE_ALERT = 1,
  PILL_SOURCE_MANUAL = 2,
} PillDoseSource;

typedef enum {
  PILL_EVENT_NONE = 0,
  PILL_EVENT_DOSE_TAKEN = 1,
  PILL_EVENT_DOSE_UNDONE = 2,
  PILL_EVENT_BLISTER_REFILLED = 3,
} PillEventType;

typedef struct {
  int32_t utc_ts;
  int32_t day_key;        // Local calendar date as YYYYMMDD (e.g. 20261228)
  uint16_t minute_of_day; // Local minute of day [0..1439]
} PillLocalTime;

typedef struct {
  uint8_t schema_version;
  uint8_t doses_per_day;           // 1..4
  uint16_t wake_delay_min;         // 0..120
  uint8_t interval_hours;          // 4..24
  uint8_t double_dose_guard_hours; // 1..12
  uint16_t night_start_min;        // 0..1439
  uint16_t night_end_min;          // 0..1439
  uint16_t night_advance_min;      // 0..120
  uint8_t blister_size;            // 1..90
  uint8_t blister_low_threshold;   // 0..14
} PillConfig;

typedef struct {
  uint8_t schema_version;
  uint8_t ignored_count;
  uint8_t blister_remaining;
  uint8_t last_event_type;
  bool paused_today;
  bool pending_alert;
  bool was_sleeping;
  bool sync_pending;
  int32_t current_day_key;
  int32_t wake_time;
  int32_t next_due;
  int32_t last_event_ts;
} PillState;

typedef struct {
  int32_t timestamp;
  int32_t day_key;
  uint8_t source;
} PillLogEntry;

typedef struct {
  uint8_t schema_version;
  uint8_t count;
  uint8_t reserved[2];
  PillLogEntry entries[PILL_LOG_MAX];
} PillLog;

typedef struct {
  bool should_launch_alert;
  bool state_changed;
} PillTickResult;

// Enforce PebbleOS PERSIST_DATA_MAX_LENGTH (256 bytes) at compile time (C99-compatible).
typedef char pill_assert_config_size[(sizeof(PillConfig) <= PILL_PERSIST_MAX_BYTES) ? 1 : -1];
typedef char pill_assert_state_size[(sizeof(PillState) <= PILL_PERSIST_MAX_BYTES) ? 1 : -1];
typedef char pill_assert_log_size[(sizeof(PillLog) <= PILL_PERSIST_MAX_BYTES) ? 1 : -1];
