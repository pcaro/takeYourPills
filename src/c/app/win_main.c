#include "win_main.h"

#include <pebble.h>
#include <stdio.h>
#include <stdlib.h>

#include "app_context.h"
#include "pill_scheduler.h"
#include "pill_storage.h"
#include "win_confirm.h"
#include "win_history.h"
#include "win_settings.h"

#define MAIN_HEADER_HEIGHT_RECT 62

typedef enum {
  MAIN_ROW_TAKE_NOW = 0,
  MAIN_ROW_HISTORY = 1,
  MAIN_ROW_UNDO = 2,
  MAIN_ROW_BLISTER = 3,
  MAIN_ROW_SETTINGS = 4,
  MAIN_ROW_COUNT = 5,
} MainActionRow;

#if defined(PBL_ROUND)
typedef enum {
  MAIN_SEC_STATUS = 0,
  MAIN_SEC_ACTIONS = 1,
  MAIN_SEC_COUNT = 2,
} MainSection;
#endif

typedef struct {
  Window *window;
#if !defined(PBL_ROUND)
  Layer *header_layer;
#endif
  MenuLayer *menu_layer;
} MainWindowData;

typedef struct {
  uint8_t taken_today;
  uint8_t doses_per_day;
  uint8_t blister_remaining;
  uint8_t blister_size;
  bool blister_low;
  bool paused_today;
  bool completed_today;
  char next_text[28];
} MainStatusInfo;

static MainWindowData *s_active_main = NULL;

static void prv_collect_status(MainStatusInfo *out) {
  AppContext *ctx = app_ctx_get();
  PillLocalTime now = pill_time_now();
  int32_t day_key = (now.day_key > 0) ? now.day_key : ctx->st.current_day_key;

  out->taken_today = pill_count_doses_for_day(&ctx->log, day_key);
  out->doses_per_day = ctx->cfg.doses_per_day;
  out->blister_remaining = ctx->st.blister_remaining;
  out->blister_size = ctx->cfg.blister_size;
  out->blister_low = pill_is_blister_low(&ctx->st, &ctx->cfg);
  out->paused_today = ctx->st.paused_today;
  out->completed_today = (out->doses_per_day > 0 && out->taken_today >= out->doses_per_day);

  if (out->paused_today) {
    snprintf(out->next_text, sizeof(out->next_text), "Pausado hoy");
  } else if (out->completed_today) {
    snprintf(out->next_text, sizeof(out->next_text), "Completado");
  } else if (ctx->st.next_due > 0) {
    char hm[8];
    pill_format_time_hm(ctx->st.next_due, hm, sizeof(hm));
    snprintf(out->next_text, sizeof(out->next_text), "Próx: %s", hm);
  } else {
    snprintf(out->next_text, sizeof(out->next_text), "Al despertar");
  }
}

static GColor prv_next_status_color(const MainStatusInfo *info) {
  if (info->paused_today) {
    return GColorChromeYellow;
  }
  if (info->completed_today) {
    return GColorMintGreen;
  }
  return GColorWhite;
}

static void prv_refresh_ui(MainWindowData *data) {
  if (!data) {
    return;
  }
#if !defined(PBL_ROUND)
  if (data->header_layer) {
    layer_mark_dirty(data->header_layer);
  }
#endif
  if (data->menu_layer) {
    menu_layer_reload_data(data->menu_layer);
  }
}

static void prv_on_ctx_change(void) {
  prv_refresh_ui(s_active_main);
}

static void prv_confirm_take_cb(void *context) {
  (void)context;
  app_ctx_record_dose(PILL_SOURCE_MANUAL);
  app_ctx_vibe_dose_confirmed();
}

static void prv_confirm_undo_cb(void *context) {
  (void)context;
  if (app_ctx_undo_last_dose()) {
    vibes_short_pulse();
  }
}

static void prv_confirm_refill_cb(void *context) {
  (void)context;
  app_ctx_refill_blister(false);
  vibes_short_pulse();
}

#if !defined(PBL_ROUND)
static void prv_header_update_proc(Layer *layer, GContext *ctx) {
  GRect bounds = layer_get_bounds(layer);
  MainStatusInfo info;
  prv_collect_status(&info);

  graphics_context_set_fill_color(ctx, GColorOxfordBlue);
  graphics_fill_rect(ctx, bounds, 0, GCornerNone);

  // Bottom accent divider
  graphics_context_set_fill_color(ctx, info.blister_low ? GColorOrange : GColorCobaltBlue);
  graphics_fill_rect(ctx, GRect(0, bounds.size.h - 2, bounds.size.w, 2), 0, GCornerNone);

  // Line 1: Today progress (left) + next scheduled state (right)
  char today_buf[20];
  snprintf(today_buf, sizeof(today_buf), "Hoy %u/%u", (unsigned)info.taken_today,
           (unsigned)info.doses_per_day);

  graphics_context_set_text_color(ctx, GColorWhite);
  graphics_draw_text(ctx, today_buf, fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD),
                     GRect(8, 3, 84, 24), GTextOverflowModeTrailingEllipsis, GTextAlignmentLeft,
                     NULL);

  graphics_context_set_text_color(ctx, prv_next_status_color(&info));
  graphics_draw_text(ctx, info.next_text, fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD),
                     GRect(92, 6, bounds.size.w - 100, 20), GTextOverflowModeTrailingEllipsis,
                     GTextAlignmentRight, NULL);

  // Line 2: Blister status (highlighted red/orange badge when low)
  char blister_buf[36];
  if (info.blister_low) {
    snprintf(blister_buf, sizeof(blister_buf), "COMPRAR! Blister %u/%u",
             (unsigned)info.blister_remaining, (unsigned)info.blister_size);

    GRect badge = GRect(8, 31, bounds.size.w - 16, 23);
    graphics_context_set_fill_color(ctx, GColorDarkCandyAppleRed);
    graphics_fill_rect(ctx, badge, 4, GCornersAll);
    graphics_context_set_stroke_color(ctx, GColorOrange);
    graphics_context_set_stroke_width(ctx, 1);
    graphics_draw_round_rect(ctx, badge, 4);

    graphics_context_set_text_color(ctx, GColorWhite);
    graphics_draw_text(ctx, blister_buf, fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD),
                       GRect(badge.origin.x + 4, badge.origin.y + 2, badge.size.w - 8, 18),
                       GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
  } else {
    snprintf(blister_buf, sizeof(blister_buf), "Blister %u/%u",
             (unsigned)info.blister_remaining, (unsigned)info.blister_size);
    graphics_context_set_text_color(ctx, GColorLightGray);
    graphics_draw_text(ctx, blister_buf, fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD),
                       GRect(8, 33, bounds.size.w - 16, 20), GTextOverflowModeTrailingEllipsis,
                       GTextAlignmentLeft, NULL);
  }
}
#else
static void prv_draw_round_status_row(GContext *ctx, const Layer *cell_layer) {
  GRect bounds = layer_get_bounds(cell_layer);
  bool focused = menu_cell_layer_is_highlighted(cell_layer);
  MainStatusInfo info;
  prv_collect_status(&info);

  graphics_context_set_fill_color(ctx, GColorOxfordBlue);
  graphics_fill_rect(ctx, bounds, 0, GCornerNone);

  graphics_context_set_fill_color(ctx, info.blister_low ? GColorOrange : GColorCobaltBlue);
  graphics_fill_rect(ctx, GRect(0, bounds.size.h - 2, bounds.size.w, 2), 0, GCornerNone);

  char line1[44];
  char blister_buf[32];

  if (focused) {
    // Full 3-line summary centered on the widest chord of the round display.
    snprintf(line1, sizeof(line1), "Hoy %u/%u", (unsigned)info.taken_today,
             (unsigned)info.doses_per_day);
    graphics_context_set_text_color(ctx, GColorWhite);
    graphics_draw_text(ctx, line1, fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD),
                       GRect(24, 5, bounds.size.w - 48, 24), GTextOverflowModeTrailingEllipsis,
                       GTextAlignmentCenter, NULL);

    graphics_context_set_text_color(ctx, prv_next_status_color(&info));
    graphics_draw_text(ctx, info.next_text, fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD),
                       GRect(24, 30, bounds.size.w - 48, 20), GTextOverflowModeTrailingEllipsis,
                       GTextAlignmentCenter, NULL);

    if (info.blister_low) {
      snprintf(blister_buf, sizeof(blister_buf), "COMPRAR! %u/%u",
               (unsigned)info.blister_remaining, (unsigned)info.blister_size);
      GRect badge = GRect(48, 53, bounds.size.w - 96, 23);
      graphics_context_set_fill_color(ctx, GColorDarkCandyAppleRed);
      graphics_fill_rect(ctx, badge, 4, GCornersAll);
      graphics_context_set_stroke_color(ctx, GColorOrange);
      graphics_context_set_stroke_width(ctx, 1);
      graphics_draw_round_rect(ctx, badge, 4);

      graphics_context_set_text_color(ctx, GColorWhite);
      graphics_draw_text(ctx, blister_buf, fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD),
                         GRect(badge.origin.x + 4, badge.origin.y + 2, badge.size.w - 8, 18),
                         GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
    } else {
      snprintf(blister_buf, sizeof(blister_buf), "Blister %u/%u",
               (unsigned)info.blister_remaining, (unsigned)info.blister_size);
      graphics_context_set_text_color(ctx, GColorLightGray);
      graphics_draw_text(ctx, blister_buf, fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD),
                         GRect(24, 54, bounds.size.w - 48, 20), GTextOverflowModeTrailingEllipsis,
                         GTextAlignmentCenter, NULL);
    }
  } else {
    // Compact 2-line summary inset generously so it never clips near the upper round bezel.
    snprintf(line1, sizeof(line1), "Hoy %u/%u - %s", (unsigned)info.taken_today,
             (unsigned)info.doses_per_day, info.next_text);
    graphics_context_set_text_color(ctx, GColorWhite);
    graphics_draw_text(ctx, line1, fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD),
                       GRect(36, 4, bounds.size.w - 72, 20), GTextOverflowModeTrailingEllipsis,
                       GTextAlignmentCenter, NULL);

    if (info.blister_low) {
      snprintf(blister_buf, sizeof(blister_buf), "COMPRAR! %u/%u",
               (unsigned)info.blister_remaining, (unsigned)info.blister_size);
      GRect badge = GRect(52, 26, bounds.size.w - 104, 22);
      graphics_context_set_fill_color(ctx, GColorDarkCandyAppleRed);
      graphics_fill_rect(ctx, badge, 4, GCornersAll);
      graphics_context_set_stroke_color(ctx, GColorOrange);
      graphics_context_set_stroke_width(ctx, 1);
      graphics_draw_round_rect(ctx, badge, 4);

      graphics_context_set_text_color(ctx, GColorWhite);
      graphics_draw_text(ctx, blister_buf, fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD),
                         GRect(badge.origin.x + 4, badge.origin.y + 2, badge.size.w - 8, 18),
                         GTextOverflowModeTrailingEllipsis, GTextAlignmentCenter, NULL);
    } else {
      snprintf(blister_buf, sizeof(blister_buf), "Blister %u/%u",
               (unsigned)info.blister_remaining, (unsigned)info.blister_size);
      graphics_context_set_text_color(ctx, GColorLightGray);
      graphics_draw_text(ctx, blister_buf, fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD),
                         GRect(36, 27, bounds.size.w - 72, 20), GTextOverflowModeTrailingEllipsis,
                         GTextAlignmentCenter, NULL);
    }
  }
}
#endif

static uint16_t prv_get_num_sections(MenuLayer *menu_layer, void *context) {
  (void)menu_layer;
  (void)context;
  return PBL_IF_ROUND_ELSE(MAIN_SEC_COUNT, 1);
}

static uint16_t prv_get_num_rows(MenuLayer *menu_layer, uint16_t section_index, void *context) {
  (void)menu_layer;
  (void)context;
#if defined(PBL_ROUND)
  if (section_index == MAIN_SEC_STATUS) {
    return 1;
  }
#else
  (void)section_index;
#endif
  return MAIN_ROW_COUNT;
}

static int16_t prv_get_cell_height(MenuLayer *menu_layer, MenuIndex *cell_index, void *context) {
  (void)context;
#if defined(PBL_ROUND)
  bool selected = menu_layer_is_index_selected(menu_layer, cell_index);
  if (cell_index->section == MAIN_SEC_STATUS) {
    return selected ? MENU_CELL_ROUND_FOCUSED_TALL_CELL_HEIGHT : 54;
  }
  return selected ? MENU_CELL_ROUND_FOCUSED_SHORT_CELL_HEIGHT
                  : MENU_CELL_ROUND_UNFOCUSED_SHORT_CELL_HEIGHT;
#else
  (void)menu_layer;
  (void)cell_index;
  return 52;
#endif
}

static void prv_draw_action_row(GContext *ctx, const Layer *cell_layer, MainActionRow row) {
  AppContext *app_ctx = app_ctx_get();
  uint8_t log_count = (app_ctx->log.count > PILL_LOG_MAX) ? PILL_LOG_MAX : app_ctx->log.count;
  char title[36];
  char subtitle[44];

  switch (row) {
    case MAIN_ROW_TAKE_NOW: {
      PillLocalTime now = pill_time_now();
      int32_t day_key = (now.day_key > 0) ? now.day_key : app_ctx->st.current_day_key;
      uint8_t taken_today = pill_count_doses_for_day(&app_ctx->log, day_key);
      const char *sub = (app_ctx->cfg.doses_per_day > 0 && taken_today >= app_ctx->cfg.doses_per_day)
                            ? "Dosis extra hoy"
                            : "Registrar dosis";
      menu_cell_basic_draw(ctx, cell_layer, "Tomar ahora", sub, NULL);
      break;
    }

    case MAIN_ROW_HISTORY:
      if (log_count == 0) {
        snprintf(subtitle, sizeof(subtitle), "Sin tomas");
      } else if (log_count == 1) {
        snprintf(subtitle, sizeof(subtitle), "1 toma registrada");
      } else {
        snprintf(subtitle, sizeof(subtitle), "%u tomas registradas", (unsigned)log_count);
      }
      menu_cell_basic_draw(ctx, cell_layer, "Historial (3 días)", subtitle, NULL);
      break;

    case MAIN_ROW_UNDO:
      if (log_count == 0) {
        snprintf(subtitle, sizeof(subtitle), "Sin tomas");
      } else {
        char hm[8];
        pill_format_time_hm(app_ctx->log.entries[log_count - 1].timestamp, hm, sizeof(hm));
        snprintf(subtitle, sizeof(subtitle), "Última: %s", hm);
      }
      menu_cell_basic_draw(ctx, cell_layer, "Deshacer última toma", subtitle, NULL);
      break;

    case MAIN_ROW_BLISTER: {
      bool low = pill_is_blister_low(&app_ctx->st, &app_ctx->cfg);
      snprintf(title, sizeof(title), "Blister: %u/%u", (unsigned)app_ctx->st.blister_remaining,
               (unsigned)app_ctx->cfg.blister_size);
      menu_cell_basic_draw(ctx, cell_layer, title,
                           low ? "Quedan pocas! Nuevo blister" : "Marcar nuevo blister", NULL);
      break;
    }

    case MAIN_ROW_SETTINGS:
      menu_cell_basic_draw(ctx, cell_layer, "Ajustes rápidos",
                           app_ctx->st.paused_today ? "Avisos pausados hoy"
                                                    : "Pausa, blister y worker",
                           NULL);
      break;

    default:
      break;
  }
}

static void prv_draw_row(GContext *ctx, const Layer *cell_layer, MenuIndex *cell_index,
                         void *context) {
  (void)context;
#if defined(PBL_ROUND)
  if (cell_index->section == MAIN_SEC_STATUS) {
    prv_draw_round_status_row(ctx, cell_layer);
    return;
  }
#endif
  prv_draw_action_row(ctx, cell_layer, (MainActionRow)cell_index->row);
}

static void prv_select_click(MenuLayer *menu_layer, MenuIndex *cell_index, void *context) {
  MainWindowData *data = (MainWindowData *)context;
  if (!data) {
    return;
  }

#if defined(PBL_ROUND)
  if (cell_index->section == MAIN_SEC_STATUS) {
    menu_layer_set_selected_index(menu_layer, (MenuIndex){.section = MAIN_SEC_ACTIONS, .row = 0},
                                  MenuRowAlignCenter, true);
    return;
  }
#else
  (void)menu_layer;
#endif

  AppContext *app_ctx = app_ctx_get();
  uint8_t log_count = (app_ctx->log.count > PILL_LOG_MAX) ? PILL_LOG_MAX : app_ctx->log.count;

  switch ((MainActionRow)cell_index->row) {
    case MAIN_ROW_TAKE_NOW: {
      PillLocalTime now = pill_time_now();
      int32_t last_ts = 0;
      if (pill_is_double_dose_risk(&app_ctx->log, &app_ctx->cfg, now.utc_ts, &last_ts)) {
        char hm[8];
        pill_format_time_hm(last_ts, hm, sizeof(hm));
        char body[96];
        snprintf(body, sizeof(body), "Última a las %s. ¿Tomar otra?", hm);
        win_confirm_push("¿Doble toma?", body, "Sí, tomar", prv_confirm_take_cb, NULL);
      } else {
        int32_t day_key = (now.day_key > 0) ? now.day_key : app_ctx->st.current_day_key;
        uint8_t taken_today = pill_count_doses_for_day(&app_ctx->log, day_key);
        uint8_t total_doses = (app_ctx->cfg.doses_per_day > 0) ? app_ctx->cfg.doses_per_day : 1;
        uint8_t dose_num = (uint8_t)(taken_today + 1);
        uint8_t rem = app_ctx->st.blister_remaining;
        uint8_t next_rem = (rem > 0) ? (uint8_t)(rem - 1) : 0;
        char body[96];
        if (rem > 0) {
          snprintf(body, sizeof(body), "¿Registrar toma %u de %u? (Blister: %u)",
                   (unsigned)dose_num, (unsigned)total_doses, (unsigned)next_rem);
        } else {
          snprintf(body, sizeof(body), "¿Registrar toma %u de %u?",
                   (unsigned)dose_num, (unsigned)total_doses);
        }
        win_confirm_push("¿Confirmar toma?", body, "Sí, tomar", prv_confirm_take_cb, NULL);
      }
      break;
    }

    case MAIN_ROW_HISTORY:
      win_history_push();
      break;

    case MAIN_ROW_UNDO:
      if (log_count > 0) {
        char hm[8];
        pill_format_time_hm(app_ctx->log.entries[log_count - 1].timestamp, hm, sizeof(hm));
        char body[96];
        snprintf(body, sizeof(body), "¿Borrar toma de las %s y sumar 1 al blister?", hm);
        win_confirm_push("Deshacer toma", body, "Deshacer", prv_confirm_undo_cb, NULL);
      }
      break;

    case MAIN_ROW_BLISTER: {
      char body[96];
      snprintf(body, sizeof(body), "¿Reiniciar contador a %u pastillas?",
               (unsigned)app_ctx->cfg.blister_size);
      win_confirm_push("Nuevo blister", body, "Reiniciar", prv_confirm_refill_cb, NULL);
      break;
    }

    case MAIN_ROW_SETTINGS:
      win_settings_push();
      break;

    default:
      break;
  }
}

static void prv_window_load(Window *window) {
  MainWindowData *data = (MainWindowData *)window_get_user_data(window);
  Layer *root = window_get_root_layer(window);
  GRect bounds = layer_get_bounds(root);

#if !defined(PBL_ROUND)
  data->header_layer = layer_create(GRect(0, 0, bounds.size.w, MAIN_HEADER_HEIGHT_RECT));
  layer_set_update_proc(data->header_layer, prv_header_update_proc);
  layer_add_child(root, data->header_layer);

  GRect menu_frame = GRect(0, MAIN_HEADER_HEIGHT_RECT, bounds.size.w,
                           bounds.size.h - MAIN_HEADER_HEIGHT_RECT);
#else
  GRect menu_frame = bounds;
#endif

  data->menu_layer = menu_layer_create(menu_frame);
  menu_layer_set_normal_colors(data->menu_layer, GColorWhite, GColorBlack);
  menu_layer_set_highlight_colors(data->menu_layer, GColorCobaltBlue, GColorWhite);
  menu_layer_set_callbacks(data->menu_layer, data,
                           (MenuLayerCallbacks){
                               .get_num_sections = prv_get_num_sections,
                               .get_num_rows = prv_get_num_rows,
                               .get_cell_height = prv_get_cell_height,
                               .draw_row = prv_draw_row,
                               .select_click = prv_select_click,
                           });
  menu_layer_set_click_config_onto_window(data->menu_layer, window);
  layer_add_child(root, menu_layer_get_layer(data->menu_layer));

#if defined(PBL_ROUND)
  // Start focused on "Tomar ahora" so the compact status summary sits cleanly above it.
  menu_layer_set_selected_index(data->menu_layer,
                                (MenuIndex){.section = MAIN_SEC_ACTIONS, .row = 0},
                                MenuRowAlignCenter, false);
#endif
}

static void prv_window_appear(Window *window) {
  MainWindowData *data = (MainWindowData *)window_get_user_data(window);
  s_active_main = data;
  app_ctx_set_change_cb(prv_on_ctx_change);
  prv_refresh_ui(data);
}

static void prv_window_disappear(Window *window) {
  MainWindowData *data = (MainWindowData *)window_get_user_data(window);
  if (s_active_main == data) {
    s_active_main = NULL;
    if (app_ctx_get()->on_change == prv_on_ctx_change) {
      app_ctx_set_change_cb(NULL);
    }
  }
}

static void prv_window_unload(Window *window) {
  MainWindowData *data = (MainWindowData *)window_get_user_data(window);
  if (data) {
    if (s_active_main == data) {
      s_active_main = NULL;
      if (app_ctx_get()->on_change == prv_on_ctx_change) {
        app_ctx_set_change_cb(NULL);
      }
    }
    if (data->menu_layer) {
      menu_layer_destroy(data->menu_layer);
    }
#if !defined(PBL_ROUND)
    if (data->header_layer) {
      layer_destroy(data->header_layer);
    }
#endif
    free(data);
  }
  window_destroy(window);
}

void win_main_push(void) {
  MainWindowData *data = calloc(1, sizeof(MainWindowData));
  if (!data) {
    return;
  }

  data->window = window_create();
  if (!data->window) {
    free(data);
    return;
  }

  window_set_user_data(data->window, data);
  window_set_window_handlers(data->window, (WindowHandlers){
                                               .load = prv_window_load,
                                               .appear = prv_window_appear,
                                               .disappear = prv_window_disappear,
                                               .unload = prv_window_unload,
                                           });
  window_stack_push(data->window, true);
}
