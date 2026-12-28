#include "win_history.h"

#include <pebble.h>
#include <stdio.h>
#include <stdlib.h>

#include "app_context.h"
#include "pill_storage.h"

#define HISTORY_NUM_DAYS 3

static const char *const k_day_labels[HISTORY_NUM_DAYS] = {
    "Hoy",
    "Ayer",
    "Anteayer",
};

typedef struct {
  int32_t timestamp;
  uint8_t source;
} HistoryRow;

typedef struct {
  Window *window;
  MenuLayer *menu_layer;
  HistoryRow rows[HISTORY_NUM_DAYS][PILL_LOG_MAX];
  uint8_t counts[HISTORY_NUM_DAYS];
} HistoryWindowData;

static HistoryWindowData *s_active_history = NULL;

static void prv_rebuild_history(HistoryWindowData *data) {
  if (!data) {
    return;
  }

  AppContext *ctx = app_ctx_get();
  PillLocalTime now = pill_time_now();

  int32_t day_keys[HISTORY_NUM_DAYS] = {
      pill_day_key_offset(now.utc_ts, 0),
      pill_day_key_offset(now.utc_ts, -1),
      pill_day_key_offset(now.utc_ts, -2),
  };

  for (int d = 0; d < HISTORY_NUM_DAYS; d++) {
    data->counts[d] = 0;
  }

  uint8_t limit = (ctx->log.count > PILL_LOG_MAX) ? PILL_LOG_MAX : ctx->log.count;
  // Iterate newest-first so the most recent dose appears at the top of each day.
  for (int i = (int)limit - 1; i >= 0; i--) {
    const PillLogEntry *entry = &ctx->log.entries[i];
    for (int d = 0; d < HISTORY_NUM_DAYS; d++) {
      if (entry->day_key == day_keys[d] && data->counts[d] < PILL_LOG_MAX) {
        uint8_t idx = data->counts[d]++;
        data->rows[d][idx].timestamp = entry->timestamp;
        data->rows[d][idx].source = entry->source;
        break;
      }
    }
  }
}

static void prv_refresh_ui(HistoryWindowData *data) {
  if (!data) {
    return;
  }
  prv_rebuild_history(data);
  if (data->menu_layer) {
    menu_layer_reload_data(data->menu_layer);
  }
}

static void prv_on_ctx_change(void) {
  prv_refresh_ui(s_active_history);
}

static uint16_t prv_get_num_sections(MenuLayer *menu_layer, void *context) {
  (void)menu_layer;
  (void)context;
  return HISTORY_NUM_DAYS;
}

static uint16_t prv_get_num_rows(MenuLayer *menu_layer, uint16_t section_index, void *context) {
  (void)menu_layer;
  HistoryWindowData *data = (HistoryWindowData *)context;
  if (!data || section_index >= HISTORY_NUM_DAYS) {
    return 0;
  }
  return (data->counts[section_index] > 0) ? data->counts[section_index] : 1;
}

static int16_t prv_get_header_height(MenuLayer *menu_layer, uint16_t section_index, void *context) {
  (void)menu_layer;
  (void)section_index;
  (void)context;
  return PBL_IF_ROUND_ELSE(30, 24);
}

static int16_t prv_get_cell_height(MenuLayer *menu_layer, MenuIndex *cell_index, void *context) {
  (void)context;
  return PBL_IF_ROUND_ELSE(menu_layer_is_index_selected(menu_layer, cell_index)
                               ? MENU_CELL_ROUND_FOCUSED_SHORT_CELL_HEIGHT
                               : MENU_CELL_ROUND_UNFOCUSED_SHORT_CELL_HEIGHT,
                           52);
}

static void prv_draw_header(GContext *ctx, const Layer *cell_layer, uint16_t section_index,
                            void *context) {
  HistoryWindowData *data = (HistoryWindowData *)context;
  if (!data || section_index >= HISTORY_NUM_DAYS) {
    return;
  }

  AppContext *app_ctx = app_ctx_get();
  GRect bounds = layer_get_bounds(cell_layer);

  char title[32];
  snprintf(title, sizeof(title), "%s (%u/%u)", k_day_labels[section_index],
           (unsigned)data->counts[section_index], (unsigned)app_ctx->cfg.doses_per_day);

  graphics_context_set_fill_color(ctx, GColorOxfordBlue);
  graphics_fill_rect(ctx, bounds, 0, GCornerNone);

  const int16_t pad_x = PBL_IF_ROUND_ELSE(28, 8);
  graphics_context_set_text_color(ctx, GColorWhite);
  graphics_draw_text(ctx, title, fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD),
                     GRect(pad_x, PBL_IF_ROUND_ELSE(6, 3), bounds.size.w - 2 * pad_x,
                           bounds.size.h - 6),
                     GTextOverflowModeTrailingEllipsis,
                     PBL_IF_ROUND_ELSE(GTextAlignmentCenter, GTextAlignmentLeft), NULL);
}

static void prv_draw_row(GContext *ctx, const Layer *cell_layer, MenuIndex *cell_index,
                         void *context) {
  HistoryWindowData *data = (HistoryWindowData *)context;
  if (!data || cell_index->section >= HISTORY_NUM_DAYS) {
    return;
  }

  uint8_t count = data->counts[cell_index->section];
  if (count == 0) {
    menu_cell_basic_draw(ctx, cell_layer, "Sin tomas", NULL, NULL);
    return;
  }

  if (cell_index->row >= count) {
    return;
  }

  const HistoryRow *row = &data->rows[cell_index->section][cell_index->row];
  char hm[8];
  pill_format_time_hm(row->timestamp, hm, sizeof(hm));
  const char *subtitle = (row->source == PILL_SOURCE_ALERT) ? "Desde aviso" : "Manual";

  menu_cell_basic_draw(ctx, cell_layer, hm, subtitle, NULL);
}

static void prv_window_load(Window *window) {
  HistoryWindowData *data = (HistoryWindowData *)window_get_user_data(window);
  Layer *root = window_get_root_layer(window);
  GRect bounds = layer_get_bounds(root);

  prv_rebuild_history(data);

  data->menu_layer = menu_layer_create(bounds);
  menu_layer_set_normal_colors(data->menu_layer, GColorWhite, GColorBlack);
  menu_layer_set_highlight_colors(data->menu_layer, GColorCobaltBlue, GColorWhite);
  menu_layer_set_callbacks(data->menu_layer, data,
                           (MenuLayerCallbacks){
                               .get_num_sections = prv_get_num_sections,
                               .get_num_rows = prv_get_num_rows,
                               .get_header_height = prv_get_header_height,
                               .get_cell_height = prv_get_cell_height,
                               .draw_header = prv_draw_header,
                               .draw_row = prv_draw_row,
                           });
  menu_layer_set_click_config_onto_window(data->menu_layer, window);
  layer_add_child(root, menu_layer_get_layer(data->menu_layer));
}

static void prv_window_appear(Window *window) {
  HistoryWindowData *data = (HistoryWindowData *)window_get_user_data(window);
  s_active_history = data;
  app_ctx_set_change_cb(prv_on_ctx_change);
  prv_refresh_ui(data);
}

static void prv_window_disappear(Window *window) {
  HistoryWindowData *data = (HistoryWindowData *)window_get_user_data(window);
  if (s_active_history == data) {
    s_active_history = NULL;
    if (app_ctx_get()->on_change == prv_on_ctx_change) {
      app_ctx_set_change_cb(NULL);
    }
  }
}

static void prv_window_unload(Window *window) {
  HistoryWindowData *data = (HistoryWindowData *)window_get_user_data(window);
  if (data) {
    if (s_active_history == data) {
      s_active_history = NULL;
      if (app_ctx_get()->on_change == prv_on_ctx_change) {
        app_ctx_set_change_cb(NULL);
      }
    }
    if (data->menu_layer) {
      menu_layer_destroy(data->menu_layer);
    }
    free(data);
  }
  window_destroy(window);
}

void win_history_push(void) {
  HistoryWindowData *data = calloc(1, sizeof(HistoryWindowData));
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
