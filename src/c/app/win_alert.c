#include "win_alert.h"

#include <pebble.h>
#include <stdio.h>
#include <stdlib.h>

#include "app_context.h"
#include "pill_scheduler.h"
#include "pill_storage.h"
#include "win_main.h"
#include "win_snooze.h"

#define ALERT_IGNORE_TIMEOUT_MS  45000
#define ALERT_CONFIRM_TIMEOUT_MS 5000
#define ALERT_TAKEN_TOAST_MS     2000
#define ALERT_SNOOZE_TOAST_MS    1500

static const uint32_t k_strong_vibe_segments[] = {300, 120, 300, 120, 500};

typedef enum {
  ALERT_MODE_ACTIVE = 0,
  ALERT_MODE_TAKEN = 1,
  ALERT_MODE_SNOOZED = 2,
} AlertMode;

typedef struct {
  Window *window;
  Layer *canvas_layer;
  AppTimer *timer;
  AppTimer *confirm_timer;
  AlertMode mode;
  bool is_preview;
  bool handled;
  bool confirm_pending;
  uint16_t snooze_minutes;
  int32_t preview_next_due;
  uint8_t preview_blister_remaining;
  bool preview_blister_low;
} AlertWindowData;

static bool s_alert_active = false;
static Window *s_alert_window = NULL;

static void prv_cancel_confirm_timer(AlertWindowData *data) {
  if (data && data->confirm_timer) {
    app_timer_cancel(data->confirm_timer);
    data->confirm_timer = NULL;
  }
}

static void prv_reset_confirm(AlertWindowData *data) {
  if (!data) {
    return;
  }
  prv_cancel_confirm_timer(data);
  if (data->confirm_pending) {
    data->confirm_pending = false;
    if (data->canvas_layer) {
      layer_mark_dirty(data->canvas_layer);
    }
  }
}

static void prv_confirm_timeout_cb(void *context) {
  AlertWindowData *data = (AlertWindowData *)context;
  if (!data) {
    return;
  }
  data->confirm_timer = NULL;
  if (data->confirm_pending && !data->handled) {
    data->confirm_pending = false;
    if (data->canvas_layer) {
      layer_mark_dirty(data->canvas_layer);
    }
  }
}

static void prv_cancel_timer(AlertWindowData *data) {
  prv_cancel_confirm_timer(data);
  if (data && data->timer) {
    app_timer_cancel(data->timer);
    data->timer = NULL;
  }
}

static void prv_close_alert(AlertWindowData *data, bool animated) {
  if (!data) {
    return;
  }
  prv_cancel_timer(data);
  vibes_cancel();

  if (data->is_preview) {
    window_stack_remove(data->window, animated);
  } else {
    window_stack_pop_all(animated);
  }
}

static void prv_ignore_timer_cb(void *context) {
  AlertWindowData *data = (AlertWindowData *)context;
  if (!data) {
    return;
  }
  data->timer = NULL;
  if (data->handled || data->is_preview) {
    return;
  }
  data->handled = true;
  vibes_cancel();
  app_ctx_handle_ignored();
  window_stack_pop_all(false);
}

static void prv_toast_timer_cb(void *context) {
  AlertWindowData *data = (AlertWindowData *)context;
  if (!data) {
    return;
  }
  data->timer = NULL;
  prv_close_alert(data, true);
}

static void prv_start_ignore_timer(AlertWindowData *data) {
  if (!data || data->is_preview || data->handled || data->mode != ALERT_MODE_ACTIVE) {
    return;
  }
  prv_cancel_timer(data);
  data->timer = app_timer_register(ALERT_IGNORE_TIMEOUT_MS, prv_ignore_timer_cb, data);
}

static void prv_draw_chevron_up(GContext *ctx, int16_t cx, int16_t cy, GColor color) {
  graphics_context_set_stroke_color(ctx, color);
  graphics_context_set_stroke_width(ctx, 2);
  graphics_draw_line(ctx, GPoint(cx - 5, cy + 3), GPoint(cx, cy - 2));
  graphics_draw_line(ctx, GPoint(cx, cy - 2), GPoint(cx + 5, cy + 3));
}

static void prv_draw_chevron_down(GContext *ctx, int16_t cx, int16_t cy, GColor color) {
  graphics_context_set_stroke_color(ctx, color);
  graphics_context_set_stroke_width(ctx, 2);
  graphics_draw_line(ctx, GPoint(cx - 5, cy - 3), GPoint(cx, cy + 2));
  graphics_draw_line(ctx, GPoint(cx, cy + 2), GPoint(cx + 5, cy - 3));
}

static void prv_draw_low_blister_badge(GContext *ctx, GRect frame, uint8_t remaining) {
  char badge_buf[32];
  snprintf(badge_buf, sizeof(badge_buf), "Quedan %u - Comprar", (unsigned)remaining);

  graphics_context_set_fill_color(ctx, GColorYellow);
  graphics_fill_rect(ctx, frame, 6, GCornersAll);

  graphics_context_set_stroke_color(ctx, GColorDarkCandyAppleRed);
  graphics_context_set_stroke_width(ctx, 2);
  graphics_draw_round_rect(ctx, frame, 6);

  graphics_context_set_text_color(ctx, GColorDarkCandyAppleRed);
  GRect text_rect = GRect(frame.origin.x + 4, frame.origin.y + PBL_IF_ROUND_ELSE(7, 8),
                          frame.size.w - 8, frame.size.h - 10);
  graphics_draw_text(ctx, badge_buf, fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD), text_rect,
                     GTextOverflowModeWordWrap, GTextAlignmentCenter, NULL);
}

static void prv_draw_active(GContext *ctx, GRect bounds, const AlertWindowData *data) {
  AppContext *app_ctx = app_ctx_get();
  PillLocalTime now = pill_time_now();
  int32_t day_key = (now.day_key > 0) ? now.day_key : app_ctx->st.current_day_key;
  uint8_t taken_today = pill_count_doses_for_day(&app_ctx->log, day_key);
  uint8_t total_doses = (app_ctx->cfg.doses_per_day > 0) ? app_ctx->cfg.doses_per_day : 1;
  uint8_t dose_num = (uint8_t)(taken_today + 1);
  if (dose_num > total_doses) {
    dose_num = total_doses;
  }

  char time_buf[8];
  pill_format_time_hm(now.utc_ts, time_buf, sizeof(time_buf));

  char dose_buf[24];
  snprintf(dose_buf, sizeof(dose_buf), "Toma %u de %u", (unsigned)dose_num, (unsigned)total_doses);

  char sub_buf[28];
  sub_buf[0] = '\0';
  GColor sub_color = GColorDarkGray;
  if (data->confirm_pending) {
    snprintf(sub_buf, sizeof(sub_buf), "Pulsa otra vez");
    sub_color = GColorDarkCandyAppleRed;
  } else if (data->is_preview) {
    snprintf(sub_buf, sizeof(sub_buf), "Modo prueba");
    sub_color = GColorCobaltBlue;
  } else if (app_ctx->st.ignored_count > 0) {
    snprintf(sub_buf, sizeof(sub_buf), "Reintento #%u", (unsigned)app_ctx->st.ignored_count);
    sub_color = GColorDarkCandyAppleRed;
  }

  bool blister_low = pill_is_blister_low(&app_ctx->st, &app_ctx->cfg);
  char blister_buf[24];
  snprintf(blister_buf, sizeof(blister_buf), "Blister: %u/%u",
           (unsigned)app_ctx->st.blister_remaining, (unsigned)app_ctx->cfg.blister_size);

  // Base background
  graphics_context_set_fill_color(ctx, GColorWhite);
  graphics_fill_rect(ctx, bounds, 0, GCornerNone);

#if defined(PBL_ROUND)
  // Top alert banner (safe chord inside round bezel)
  graphics_context_set_fill_color(ctx, GColorDarkCandyAppleRed);
  graphics_fill_rect(ctx, GRect(0, 0, bounds.size.w, 54), 0, GCornerNone);
  graphics_context_set_text_color(ctx, GColorWhite);
  graphics_draw_text(ctx, "PASTILLA", fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD),
                     GRect(50, 16, bounds.size.w - 100, 30), GTextOverflowModeTrailingEllipsis,
                     GTextAlignmentCenter, NULL);

  // Right action strip (inset cleanly from circular bezel)
  const int16_t strip_x = 160;
  graphics_context_set_fill_color(ctx, GColorOxfordBlue);
  graphics_fill_rect(ctx, GRect(strip_x, 54, bounds.size.w - strip_x, 140), 0, GCornerNone);

  // UP: Posponer
  prv_draw_chevron_up(ctx, 198, 66, GColorChromeYellow);
  graphics_context_set_text_color(ctx, GColorWhite);
  graphics_draw_text(ctx, "Posponer", fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD),
                     GRect(162, 72, 72, 20), GTextOverflowModeTrailingEllipsis,
                     GTextAlignmentCenter, NULL);

  // SELECT: Tomada / Confirmar (2-step double press)
  graphics_context_set_fill_color(
      ctx, data->confirm_pending ? GColorChromeYellow : GColorIslamicGreen);
  graphics_fill_rect(ctx, GRect(164, 100, 82, 50), 6, GCornersAll);
  graphics_context_set_fill_color(ctx, data->confirm_pending ? GColorBlack : GColorWhite);
  graphics_fill_circle(ctx, GPoint(205, 112), 4);
  graphics_context_set_text_color(ctx, data->confirm_pending ? GColorBlack : GColorWhite);
  graphics_draw_text(ctx, data->confirm_pending ? "Confirmar" : "Tomada",
                     fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD), GRect(166, 122, 78, 20),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);

  // DOWN: Inicio
  graphics_context_set_text_color(ctx, GColorWhite);
  graphics_draw_text(ctx, "Inicio", fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD),
                     GRect(162, 156, 72, 20), GTextOverflowModeTrailingEllipsis,
                     GTextAlignmentCenter, NULL);
  prv_draw_chevron_down(ctx, 198, 181, GColorLightGray);

  // Left main content area (x = 22..156)
  const int16_t content_x = 22;
  const int16_t content_w = 134;

  graphics_context_set_text_color(ctx, GColorBlack);
  graphics_draw_text(ctx, time_buf, fonts_get_system_font(FONT_KEY_GOTHIC_28_BOLD),
                     GRect(content_x, 66, content_w, 34), GTextOverflowModeTrailingEllipsis,
                     GTextAlignmentCenter, NULL);

  graphics_context_set_text_color(ctx, GColorOxfordBlue);
  graphics_draw_text(ctx, dose_buf, fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD),
                     GRect(content_x, 108, content_w, 24), GTextOverflowModeTrailingEllipsis,
                     GTextAlignmentCenter, NULL);

  if (sub_buf[0] != '\0') {
    graphics_context_set_text_color(ctx, sub_color);
    graphics_draw_text(ctx, sub_buf, fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD),
                       GRect(content_x, 138, content_w, 20), GTextOverflowModeTrailingEllipsis,
                       GTextAlignmentCenter, NULL);
  }

  if (blister_low) {
    prv_draw_low_blister_badge(ctx, GRect(54, 198, 152, 34), app_ctx->st.blister_remaining);
  } else {
    graphics_context_set_text_color(ctx, GColorDarkGray);
    graphics_draw_text(ctx, blister_buf, fonts_get_system_font(FONT_KEY_GOTHIC_14),
                       GRect(content_x, (sub_buf[0] != '\0') ? 162 : 146, content_w, 20),
                       GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
  }
#else
  // Rectangular emery (200x228)
  const int16_t strip_w = 68;
  const int16_t strip_x = bounds.size.w - strip_w;
  const int16_t left_w = strip_x;

  // Top alert banner on left content
  graphics_context_set_fill_color(ctx, GColorDarkCandyAppleRed);
  graphics_fill_rect(ctx, GRect(0, 0, left_w, 42), 0, GCornerNone);
  graphics_context_set_text_color(ctx, GColorWhite);
  graphics_draw_text(ctx, "PASTILLA", fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD),
                     GRect(2, 6, left_w - 4, 30), GTextOverflowModeTrailingEllipsis,
                     GTextAlignmentCenter, NULL);

  // Right action strip
  graphics_context_set_fill_color(ctx, GColorOxfordBlue);
  graphics_fill_rect(ctx, GRect(strip_x, 0, strip_w, bounds.size.h), 0, GCornerNone);

  // Subtle dividers
  graphics_context_set_fill_color(ctx, GColorCobaltBlue);
  graphics_fill_rect(ctx, GRect(strip_x + 6, 75, strip_w - 12, 1), 0, GCornerNone);
  graphics_fill_rect(ctx, GRect(strip_x + 6, 152, strip_w - 12, 1), 0, GCornerNone);

  // UP: Posponer
  prv_draw_chevron_up(ctx, strip_x + strip_w / 2, 22, GColorChromeYellow);
  graphics_context_set_text_color(ctx, GColorWhite);
  graphics_draw_text(ctx, "Posponer", fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD),
                     GRect(strip_x + 2, 32, strip_w - 4, 20), GTextOverflowModeTrailingEllipsis,
                     GTextAlignmentCenter, NULL);

  // SELECT: Tomada / Confirmar (2-step double press)
  graphics_context_set_fill_color(
      ctx, data->confirm_pending ? GColorChromeYellow : GColorIslamicGreen);
  graphics_fill_rect(ctx, GRect(strip_x + 3, 82, strip_w - 6, 64), 6, GCornersAll);
  graphics_context_set_fill_color(ctx, data->confirm_pending ? GColorBlack : GColorWhite);
  graphics_fill_circle(ctx, GPoint(strip_x + strip_w / 2, 98), 4);
  graphics_context_set_text_color(ctx, data->confirm_pending ? GColorBlack : GColorWhite);
  graphics_draw_text(ctx, data->confirm_pending ? "Confirmar" : "Tomada",
                     fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD),
                     GRect(strip_x + 2, 110, strip_w - 4, 20), GTextOverflowModeTrailingEllipsis,
                     GTextAlignmentCenter, NULL);

  // DOWN: Inicio
  graphics_context_set_text_color(ctx, GColorWhite);
  graphics_draw_text(ctx, "Inicio", fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD),
                     GRect(strip_x + 2, 172, strip_w - 4, 20), GTextOverflowModeTrailingEllipsis,
                     GTextAlignmentCenter, NULL);
  prv_draw_chevron_down(ctx, strip_x + strip_w / 2, 202, GColorLightGray);

  // Main left content
  graphics_context_set_text_color(ctx, GColorBlack);
  graphics_draw_text(ctx, time_buf, fonts_get_system_font(FONT_KEY_GOTHIC_28_BOLD),
                     GRect(4, 48, left_w - 8, 34), GTextOverflowModeTrailingEllipsis,
                     GTextAlignmentCenter, NULL);

  graphics_context_set_text_color(ctx, GColorOxfordBlue);
  graphics_draw_text(ctx, dose_buf, fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD),
                     GRect(4, 88, left_w - 8, 24), GTextOverflowModeTrailingEllipsis,
                     GTextAlignmentCenter, NULL);

  if (sub_buf[0] != '\0') {
    graphics_context_set_text_color(ctx, sub_color);
    graphics_draw_text(ctx, sub_buf, fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD),
                       GRect(4, 118, left_w - 8, 20), GTextOverflowModeTrailingEllipsis,
                       GTextAlignmentCenter, NULL);
  }

  if (blister_low) {
    prv_draw_low_blister_badge(ctx, GRect(6, 148, left_w - 12, 54), app_ctx->st.blister_remaining);
  } else {
    graphics_context_set_text_color(ctx, GColorDarkGray);
    graphics_draw_text(ctx, blister_buf, fonts_get_system_font(FONT_KEY_GOTHIC_14),
                       GRect(4, 162, left_w - 8, 20), GTextOverflowModeTrailingEllipsis,
                       GTextAlignmentCenter, NULL);
  }
#endif
}

static void prv_draw_taken_toast(GContext *ctx, GRect bounds, const AlertWindowData *data) {
  AppContext *app_ctx = app_ctx_get();
  int32_t next_due = data->is_preview ? data->preview_next_due : app_ctx->st.next_due;
  uint8_t remaining =
      data->is_preview ? data->preview_blister_remaining : app_ctx->st.blister_remaining;
  bool blister_low = data->is_preview ? data->preview_blister_low
                                      : pill_is_blister_low(&app_ctx->st, &app_ctx->cfg);

  graphics_context_set_fill_color(ctx, GColorIslamicGreen);
  graphics_fill_rect(ctx, bounds, 0, GCornerNone);

  char next_buf[32];
  if (next_due > 0) {
    char hm[8];
    pill_format_time_hm(next_due, hm, sizeof(hm));
    snprintf(next_buf, sizeof(next_buf), "Próx: %s", hm);
  } else {
    snprintf(next_buf, sizeof(next_buf), "Completado hoy");
  }

  const int16_t pad_x = PBL_IF_ROUND_ELSE(28, 12);
  const int16_t title_y = PBL_IF_ROUND_ELSE(blister_low ? 64 : 84, blister_low ? 42 : 66);

  graphics_context_set_text_color(ctx, GColorWhite);
  graphics_draw_text(ctx, "Tomada!", fonts_get_system_font(FONT_KEY_GOTHIC_28_BOLD),
                     GRect(pad_x, title_y, bounds.size.w - 2 * pad_x, 36),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);

  graphics_draw_text(ctx, next_buf, fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD),
                     GRect(pad_x, title_y + 44, bounds.size.w - 2 * pad_x, 34),
                     GTextOverflowModeWordWrap, GTextAlignmentCenter, NULL);

  if (blister_low) {
    GRect badge_rect = PBL_IF_ROUND_ELSE(GRect(54, 178, 152, 34),
                                         GRect(14, 152, bounds.size.w - 28, 36));
    prv_draw_low_blister_badge(ctx, badge_rect, remaining);
  }
}

static void prv_draw_snoozed_toast(GContext *ctx, GRect bounds, const AlertWindowData *data) {
  AppContext *app_ctx = app_ctx_get();
  int32_t next_due = data->is_preview ? data->preview_next_due : app_ctx->st.next_due;

  graphics_context_set_fill_color(ctx, GColorCobaltBlue);
  graphics_fill_rect(ctx, bounds, 0, GCornerNone);

  char dur_buf[32];
  if (data->snooze_minutes >= 60 && (data->snooze_minutes % 60) == 0) {
    uint16_t hours = data->snooze_minutes / 60;
    snprintf(dur_buf, sizeof(dur_buf), "Pospuesto %uh", (unsigned)hours);
  } else {
    snprintf(dur_buf, sizeof(dur_buf), "Pospuesto %um", (unsigned)data->snooze_minutes);
  }

  char next_buf[32];
  if (next_due > 0) {
    char hm[8];
    pill_format_time_hm(next_due, hm, sizeof(hm));
    snprintf(next_buf, sizeof(next_buf), "Próx: %s", hm);
  } else {
    snprintf(next_buf, sizeof(next_buf), "Silencio (noche)");
  }

  const int16_t pad_x = PBL_IF_ROUND_ELSE(28, 12);
  const int16_t title_y = PBL_IF_ROUND_ELSE(84, 68);

  graphics_context_set_text_color(ctx, GColorWhite);
  graphics_draw_text(ctx, dur_buf, fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD),
                     GRect(pad_x, title_y, bounds.size.w - 2 * pad_x, 34),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);

  graphics_draw_text(ctx, next_buf, fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD),
                     GRect(pad_x, title_y + 42, bounds.size.w - 2 * pad_x, 28),
                     GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
}

static void prv_canvas_update_proc(Layer *layer, GContext *ctx) {
  AlertWindowData *data = *(AlertWindowData **)layer_get_data(layer);
  if (!data) {
    return;
  }
  GRect bounds = layer_get_bounds(layer);

  switch (data->mode) {
    case ALERT_MODE_TAKEN:
      prv_draw_taken_toast(ctx, bounds, data);
      break;
    case ALERT_MODE_SNOOZED:
      prv_draw_snoozed_toast(ctx, bounds, data);
      break;
    case ALERT_MODE_ACTIVE:
    default:
      prv_draw_active(ctx, bounds, data);
      break;
  }
}

static void prv_on_snooze_done(uint16_t minutes, void *ctx) {
  AlertWindowData *data = (AlertWindowData *)ctx;
  if (!data) {
    return;
  }
  prv_cancel_timer(data);
  vibes_cancel();

  data->handled = true;
  data->mode = ALERT_MODE_SNOOZED;
  data->snooze_minutes = minutes;
  if (data->is_preview) {
    AppContext *app_ctx = app_ctx_get();
    PillState sim_st = app_ctx->st;
    PillLocalTime now = pill_time_now();
    pill_snooze_manual(&sim_st, &app_ctx->cfg, now, minutes);
    data->preview_next_due = sim_st.next_due;
  }
  if (data->canvas_layer) {
    layer_mark_dirty(data->canvas_layer);
  }
  data->timer = app_timer_register(ALERT_SNOOZE_TOAST_MS, prv_toast_timer_cb, data);
}

static void prv_up_click_handler(ClickRecognizerRef recognizer, void *context) {
  (void)recognizer;
  AlertWindowData *data = (AlertWindowData *)context;
  if (!data || data->handled) {
    return;
  }
  prv_reset_confirm(data);
  prv_cancel_timer(data);
  vibes_cancel();
  win_snooze_push(data->is_preview, prv_on_snooze_done, data);
}

static void prv_select_click_handler(ClickRecognizerRef recognizer, void *context) {
  (void)recognizer;
  AlertWindowData *data = (AlertWindowData *)context;
  if (!data || data->handled) {
    return;
  }

  if (!data->confirm_pending) {
    data->confirm_pending = true;
    vibes_cancel();
    vibes_short_pulse();
    prv_cancel_confirm_timer(data);
    data->confirm_timer = app_timer_register(ALERT_CONFIRM_TIMEOUT_MS, prv_confirm_timeout_cb, data);
    if (data->canvas_layer) {
      layer_mark_dirty(data->canvas_layer);
    }
    return;
  }

  prv_cancel_timer(data);
  data->confirm_pending = false;
  data->handled = true;
  data->mode = ALERT_MODE_TAKEN;
  if (data->is_preview) {
    AppContext *app_ctx = app_ctx_get();
    PillState sim_st = app_ctx->st;
    PillLog sim_log = app_ctx->log;
    PillLocalTime now = pill_time_now();
    pill_record_dose(&sim_st, &app_ctx->cfg, &sim_log, now, PILL_SOURCE_ALERT);
    data->preview_next_due = sim_st.next_due;
    data->preview_blister_remaining = sim_st.blister_remaining;
    data->preview_blister_low = pill_is_blister_low(&sim_st, &app_ctx->cfg);
  } else {
    app_ctx_record_dose(PILL_SOURCE_ALERT);
  }

  app_ctx_vibe_dose_confirmed();

  if (data->canvas_layer) {
    layer_mark_dirty(data->canvas_layer);
  }
  data->timer = app_timer_register(ALERT_TAKEN_TOAST_MS, prv_toast_timer_cb, data);
}

static void prv_down_click_handler(ClickRecognizerRef recognizer, void *context) {
  (void)recognizer;
  AlertWindowData *data = (AlertWindowData *)context;
  if (!data || data->handled) {
    return;
  }
  prv_reset_confirm(data);
  prv_cancel_timer(data);
  vibes_cancel();

  data->handled = true;
  bool is_preview = data->is_preview;
  Window *win = data->window;

  if (is_preview) {
    window_stack_remove(win, true);
  } else {
    app_ctx_handle_ignored();
    window_stack_pop_all(false);
    win_main_push();
  }
}

static void prv_back_click_handler(ClickRecognizerRef recognizer, void *context) {
  (void)recognizer;
  AlertWindowData *data = (AlertWindowData *)context;
  if (!data) {
    return;
  }
  if (!data->handled && data->confirm_pending) {
    prv_reset_confirm(data);
    return;
  }
  prv_cancel_timer(data);
  vibes_cancel();

  if (data->handled) {
    prv_close_alert(data, true);
    return;
  }

  if (data->is_preview) {
    window_stack_remove(data->window, true);
    return;
  }

  data->handled = true;
  app_ctx_handle_ignored();
  window_stack_pop_all(true);
}

static void prv_click_config_provider(void *context) {
  window_single_click_subscribe(BUTTON_ID_UP, prv_up_click_handler);
  window_single_click_subscribe(BUTTON_ID_SELECT, prv_select_click_handler);
  window_single_click_subscribe(BUTTON_ID_DOWN, prv_down_click_handler);
  window_single_click_subscribe(BUTTON_ID_BACK, prv_back_click_handler);
  (void)context;
}

static void prv_window_load(Window *window) {
  AlertWindowData *data = (AlertWindowData *)window_get_user_data(window);
  Layer *root = window_get_root_layer(window);
  GRect bounds = layer_get_bounds(root);

  data->canvas_layer = layer_create_with_data(bounds, sizeof(AlertWindowData *));
  *(AlertWindowData **)layer_get_data(data->canvas_layer) = data;
  layer_set_update_proc(data->canvas_layer, prv_canvas_update_proc);
  layer_add_child(root, data->canvas_layer);

  window_set_click_config_provider_with_context(window, prv_click_config_provider, data);

  AppContext *app_ctx = app_ctx_get();
  if (app_ctx->st.ignored_count > 0) {
    VibePattern pat = {
        .durations = k_strong_vibe_segments,
        .num_segments = ARRAY_LENGTH(k_strong_vibe_segments),
    };
    vibes_enqueue_custom_pattern(pat);
  } else {
    vibes_double_pulse();
  }
}

static void prv_window_appear(Window *window) {
  AlertWindowData *data = (AlertWindowData *)window_get_user_data(window);
  if (!data) {
    return;
  }
  if (data->canvas_layer) {
    layer_mark_dirty(data->canvas_layer);
  }
  if (data->mode == ALERT_MODE_ACTIVE) {
    prv_start_ignore_timer(data);
  } else if (!data->timer) {
    uint32_t delay =
        (data->mode == ALERT_MODE_TAKEN) ? ALERT_TAKEN_TOAST_MS : ALERT_SNOOZE_TOAST_MS;
    data->timer = app_timer_register(delay, prv_toast_timer_cb, data);
  }
}

static void prv_window_disappear(Window *window) {
  AlertWindowData *data = (AlertWindowData *)window_get_user_data(window);
  if (!data) {
    return;
  }
  if (data->mode == ALERT_MODE_ACTIVE) {
    data->confirm_pending = false;
    prv_cancel_timer(data);
  }
}

static void prv_window_unload(Window *window) {
  AlertWindowData *data = (AlertWindowData *)window_get_user_data(window);
  if (data) {
    prv_cancel_timer(data);
    vibes_cancel();
    if (!data->handled && !data->is_preview) {
      data->handled = true;
      app_ctx_handle_ignored();
    }
    if (data->canvas_layer) {
      layer_destroy(data->canvas_layer);
    }
    free(data);
  }
  if (s_alert_window == window) {
    s_alert_window = NULL;
    s_alert_active = false;
  }
  window_destroy(window);
}

void win_alert_push(bool is_preview) {
  if (s_alert_active) {
    if (!is_preview && s_alert_window && window_stack_get_top_window() == s_alert_window) {
      AlertWindowData *existing = (AlertWindowData *)window_get_user_data(s_alert_window);
      if (existing && existing->is_preview) {
        window_stack_remove(s_alert_window, false);
      } else {
        return;
      }
    } else {
      return;
    }
  }

  AlertWindowData *data = calloc(1, sizeof(AlertWindowData));
  if (!data) {
    return;
  }
  data->mode = ALERT_MODE_ACTIVE;
  data->is_preview = is_preview;

  data->window = window_create();
  if (!data->window) {
    free(data);
    return;
  }

  s_alert_active = true;
  s_alert_window = data->window;

  window_set_user_data(data->window, data);
  window_set_window_handlers(data->window, (WindowHandlers){
                                               .load = prv_window_load,
                                               .appear = prv_window_appear,
                                               .disappear = prv_window_disappear,
                                               .unload = prv_window_unload,
                                           });
  window_stack_push(data->window, true);
}
