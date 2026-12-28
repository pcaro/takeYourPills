#include "win_snooze.h"

#include <pebble.h>
#include <stdio.h>
#include <stdlib.h>

#include "app_context.h"
#include "pill_scheduler.h"
#include "pill_storage.h"

typedef struct {
  uint16_t minutes;
  const char *label;
} SnoozeOption;

static const SnoozeOption k_snooze_options[] = {
    {15, "15 min"},
    {30, "30 min"},
    {60, "1 hora"},
    {120, "2 horas"},
};

typedef struct {
  Window *window;
  MenuLayer *menu_layer;
  WinSnoozeDoneCallback on_done;
  void *ctx;
  bool is_preview;
  bool selected;
} SnoozeWindowData;

static uint16_t prv_get_num_sections(MenuLayer *menu_layer, void *context) {
  (void)menu_layer;
  (void)context;
  return 1;
}

static uint16_t prv_get_num_rows(MenuLayer *menu_layer, uint16_t section_index, void *context) {
  (void)menu_layer;
  (void)section_index;
  (void)context;
  return ARRAY_LENGTH(k_snooze_options);
}

static int16_t prv_get_header_height(MenuLayer *menu_layer, uint16_t section_index, void *context) {
  (void)menu_layer;
  (void)section_index;
  (void)context;
  return PBL_IF_ROUND_ELSE(28, 24);
}

static int16_t prv_get_cell_height(MenuLayer *menu_layer, MenuIndex *cell_index, void *context) {
  (void)context;
  return PBL_IF_ROUND_ELSE(menu_layer_is_index_selected(menu_layer, cell_index)
                               ? MENU_CELL_ROUND_FOCUSED_SHORT_CELL_HEIGHT
                               : MENU_CELL_ROUND_UNFOCUSED_SHORT_CELL_HEIGHT,
                           50);
}

static void prv_draw_header(GContext *ctx, const Layer *cell_layer, uint16_t section_index,
                            void *context) {
  (void)section_index;
  (void)context;
  GRect bounds = layer_get_bounds(cell_layer);
  graphics_context_set_fill_color(ctx, GColorOxfordBlue);
  graphics_fill_rect(ctx, bounds, 0, GCornerNone);
  graphics_context_set_text_color(ctx, GColorWhite);
  graphics_draw_text(ctx, "Posponer aviso", fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD),
                     GRect(8, PBL_IF_ROUND_ELSE(6, 3), bounds.size.w - 16, bounds.size.h - 4),
                     GTextOverflowModeTrailingEllipsis,
                     PBL_IF_ROUND_ELSE(GTextAlignmentCenter, GTextAlignmentLeft), NULL);
}

static void prv_draw_row(GContext *ctx, const Layer *cell_layer, MenuIndex *cell_index,
                         void *context) {
  (void)context;
  if (cell_index->row >= ARRAY_LENGTH(k_snooze_options)) {
    return;
  }

  const SnoozeOption *opt = &k_snooze_options[cell_index->row];
  AppContext *app_ctx = app_ctx_get();
  PillLocalTime now = pill_time_now();
  uint16_t target_min = (uint16_t)((now.minute_of_day + opt->minutes) % PILL_MINUTES_PER_DAY);

  char subtitle[28];
  if (pill_is_in_night_window(target_min, app_ctx->cfg.night_start_min,
                              app_ctx->cfg.night_end_min)) {
    snprintf(subtitle, sizeof(subtitle), "Silencio (noche)");
  } else {
    char hm[8];
    pill_format_time_hm(now.utc_ts + (int32_t)opt->minutes * PILL_SECONDS_PER_MINUTE, hm,
                        sizeof(hm));
    snprintf(subtitle, sizeof(subtitle), "A las %s", hm);
  }

  menu_cell_basic_draw(ctx, cell_layer, opt->label, subtitle, NULL);
}

static void prv_select_click(MenuLayer *menu_layer, MenuIndex *cell_index, void *context) {
  (void)menu_layer;
  SnoozeWindowData *data = (SnoozeWindowData *)context;
  if (!data || data->selected || cell_index->row >= ARRAY_LENGTH(k_snooze_options)) {
    return;
  }

  data->selected = true;
  uint16_t minutes = k_snooze_options[cell_index->row].minutes;
  WinSnoozeDoneCallback cb = data->on_done;
  void *cb_ctx = data->ctx;
  bool is_preview = data->is_preview;
  Window *win = data->window;
  data->on_done = NULL;
  data->ctx = NULL;

  if (!is_preview) {
    app_ctx_snooze_manual(minutes);
  }
  window_stack_remove(win, true);

  if (cb) {
    cb(minutes, cb_ctx);
  }
}

static void prv_window_load(Window *window) {
  SnoozeWindowData *data = (SnoozeWindowData *)window_get_user_data(window);
  Layer *root = window_get_root_layer(window);
  GRect bounds = layer_get_bounds(root);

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
                               .select_click = prv_select_click,
                           });
  menu_layer_set_click_config_onto_window(data->menu_layer, window);
  layer_add_child(root, menu_layer_get_layer(data->menu_layer));
}

static void prv_window_unload(Window *window) {
  SnoozeWindowData *data = (SnoozeWindowData *)window_get_user_data(window);
  if (data) {
    if (data->menu_layer) {
      menu_layer_destroy(data->menu_layer);
    }
    free(data);
  }
  window_destroy(window);
}

void win_snooze_push(bool is_preview, WinSnoozeDoneCallback on_done, void *ctx) {
  SnoozeWindowData *data = calloc(1, sizeof(SnoozeWindowData));
  if (!data) {
    return;
  }
  data->is_preview = is_preview;
  data->on_done = on_done;
  data->ctx = ctx;

  data->window = window_create();
  if (!data->window) {
    free(data);
    return;
  }

  window_set_user_data(data->window, data);
  window_set_window_handlers(data->window, (WindowHandlers){
                                               .load = prv_window_load,
                                               .unload = prv_window_unload,
                                           });
  window_stack_push(data->window, true);
}
