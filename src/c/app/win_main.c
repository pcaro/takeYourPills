#include "win_main.h"

#include <pebble.h>
#include <stdio.h>
#include <stdlib.h>

#include "app_context.h"
#include "pill_scheduler.h"
#include "pill_storage.h"

typedef struct {
  Window *window;
  TextLayer *title_layer;
  TextLayer *status_layer;
  char status_buf[96];
} MainStubData;

static void prv_window_load(Window *window) {
  MainStubData *data = (MainStubData *)window_get_user_data(window);
  Layer *root = window_get_root_layer(window);
  GRect bounds = layer_get_bounds(root);

  window_set_background_color(window, GColorWhite);

  const int16_t pad_x = PBL_IF_ROUND_ELSE(24, 10);
  const int16_t title_y = PBL_IF_ROUND_ELSE(54, 42);

  data->title_layer = text_layer_create(GRect(pad_x, title_y, bounds.size.w - 2 * pad_x, 34));
  text_layer_set_background_color(data->title_layer, GColorClear);
  text_layer_set_text_color(data->title_layer, GColorOxfordBlue);
  text_layer_set_font(data->title_layer, fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD));
  text_layer_set_text_alignment(data->title_layer, GTextAlignmentCenter);
  text_layer_set_text(data->title_layer, "Take Your Pills");
#if defined(PBL_ROUND)
  text_layer_enable_screen_text_flow_and_paging(data->title_layer, 8);
#endif
  layer_add_child(root, text_layer_get_layer(data->title_layer));

  AppContext *ctx = app_ctx_get();
  PillLocalTime now = pill_time_now();
  int32_t day_key = (now.day_key > 0) ? now.day_key : ctx->st.current_day_key;
  uint8_t taken = pill_count_doses_for_day(&ctx->log, day_key);

  snprintf(data->status_buf, sizeof(data->status_buf), "Tomas hoy: %u/%u\nBlister: %u/%u",
           (unsigned)taken, (unsigned)ctx->cfg.doses_per_day,
           (unsigned)ctx->st.blister_remaining, (unsigned)ctx->cfg.blister_size);

  data->status_layer =
      text_layer_create(GRect(pad_x, title_y + 44, bounds.size.w - 2 * pad_x, 72));
  text_layer_set_background_color(data->status_layer, GColorClear);
  text_layer_set_text_color(data->status_layer, GColorBlack);
  text_layer_set_font(data->status_layer, fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD));
  text_layer_set_text_alignment(data->status_layer, GTextAlignmentCenter);
  text_layer_set_text(data->status_layer, data->status_buf);
#if defined(PBL_ROUND)
  text_layer_enable_screen_text_flow_and_paging(data->status_layer, 10);
#endif
  layer_add_child(root, text_layer_get_layer(data->status_layer));
}

static void prv_window_unload(Window *window) {
  MainStubData *data = (MainStubData *)window_get_user_data(window);
  if (data) {
    if (data->status_layer) {
      text_layer_destroy(data->status_layer);
    }
    if (data->title_layer) {
      text_layer_destroy(data->title_layer);
    }
    free(data);
  }
  window_destroy(window);
}

void win_main_push(void) {
  MainStubData *data = calloc(1, sizeof(MainStubData));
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
                                               .unload = prv_window_unload,
                                           });
  window_stack_push(data->window, true);
}
