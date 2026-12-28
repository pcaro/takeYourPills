#include "win_confirm.h"

#include <pebble.h>
#include <stdio.h>
#include <stdlib.h>

#define CONFIRM_TITLE_MAX 48
#define CONFIRM_BODY_MAX  160
#define CONFIRM_LABEL_MAX 32
#define CONFIRM_HINT_MAX  80

typedef struct {
  Window *window;
  Layer *bg_layer;
  TextLayer *title_layer;
  TextLayer *body_layer;
  TextLayer *hint_layer;
  WinConfirmCallback on_confirm;
  void *ctx;
  char title[CONFIRM_TITLE_MAX];
  char body[CONFIRM_BODY_MAX];
  char confirm_label[CONFIRM_LABEL_MAX];
  char hint_text[CONFIRM_HINT_MAX];
} ConfirmWindowData;

static void prv_bg_update_proc(Layer *layer, GContext *ctx) {
  GRect bounds = layer_get_bounds(layer);
  const int16_t header_h = PBL_IF_ROUND_ELSE(66, 44);
  const int16_t footer_h = PBL_IF_ROUND_ELSE(72, 52);

  graphics_context_set_fill_color(ctx, GColorWhite);
  graphics_fill_rect(ctx, bounds, 0, GCornerNone);

  // High-contrast warning header banner
  graphics_context_set_fill_color(ctx, GColorDarkCandyAppleRed);
  graphics_fill_rect(ctx, GRect(0, 0, bounds.size.w, header_h), 0, GCornerNone);

  // Subtle accent line under header
  graphics_context_set_fill_color(ctx, GColorChromeYellow);
  graphics_fill_rect(ctx, GRect(0, header_h - 3, bounds.size.w, 3), 0, GCornerNone);

  // Contrasting action-hint footer
  graphics_context_set_fill_color(ctx, GColorOxfordBlue);
  graphics_fill_rect(ctx, GRect(0, bounds.size.h - footer_h, bounds.size.w, footer_h), 0,
                     GCornerNone);
}

static void prv_select_click_handler(ClickRecognizerRef recognizer, void *context) {
  (void)recognizer;
  ConfirmWindowData *data = (ConfirmWindowData *)context;
  if (!data) {
    return;
  }

  WinConfirmCallback cb = data->on_confirm;
  void *cb_ctx = data->ctx;
  Window *win = data->window;
  data->on_confirm = NULL;
  data->ctx = NULL;

  window_stack_remove(win, true);
  if (cb) {
    cb(cb_ctx);
  }
}

static void prv_click_config_provider(void *context) {
  window_single_click_subscribe(BUTTON_ID_SELECT, prv_select_click_handler);
  (void)context;
}

static void prv_window_load(Window *window) {
  ConfirmWindowData *data = (ConfirmWindowData *)window_get_user_data(window);
  Layer *root = window_get_root_layer(window);
  GRect bounds = layer_get_bounds(root);

  const int16_t header_h = PBL_IF_ROUND_ELSE(66, 44);
  const int16_t footer_h = PBL_IF_ROUND_ELSE(72, 52);

  data->bg_layer = layer_create(bounds);
  layer_set_update_proc(data->bg_layer, prv_bg_update_proc);
  layer_add_child(root, data->bg_layer);

  // Title inside warning header
  GRect title_frame = PBL_IF_ROUND_ELSE(GRect(34, 24, bounds.size.w - 68, 36),
                                        GRect(8, 8, bounds.size.w - 16, 28));
  data->title_layer = text_layer_create(title_frame);
  text_layer_set_background_color(data->title_layer, GColorClear);
  text_layer_set_text_color(data->title_layer, GColorWhite);
  text_layer_set_font(data->title_layer, fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD));
  text_layer_set_text_alignment(data->title_layer, GTextAlignmentCenter);
  text_layer_set_overflow_mode(data->title_layer, GTextOverflowModeWordWrap);
  text_layer_set_text(data->title_layer, data->title);
#if defined(PBL_ROUND)
  text_layer_enable_screen_text_flow_and_paging(data->title_layer, 8);
#endif
  layer_add_child(root, text_layer_get_layer(data->title_layer));

  // Body text in middle area
  const int16_t body_x = PBL_IF_ROUND_ELSE(16, 10);
  const int16_t body_y = header_h + PBL_IF_ROUND_ELSE(8, 10);
  const int16_t body_h = bounds.size.h - header_h - footer_h - PBL_IF_ROUND_ELSE(16, 20);
  data->body_layer = text_layer_create(GRect(body_x, body_y, bounds.size.w - 2 * body_x, body_h));
  text_layer_set_background_color(data->body_layer, GColorClear);
  text_layer_set_text_color(data->body_layer, GColorBlack);
  text_layer_set_font(data->body_layer, fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD));
  text_layer_set_text_alignment(data->body_layer, GTextAlignmentCenter);
  text_layer_set_overflow_mode(data->body_layer, GTextOverflowModeWordWrap);
  text_layer_set_text(data->body_layer, data->body);
#if defined(PBL_ROUND)
  text_layer_enable_screen_text_flow_and_paging(data->body_layer, 10);
#endif
  layer_add_child(root, text_layer_get_layer(data->body_layer));

  // Footer hints: SELECT + BACK
  GRect hint_frame = PBL_IF_ROUND_ELSE(
      GRect(34, bounds.size.h - footer_h + 6, bounds.size.w - 68, footer_h - 18),
      GRect(6, bounds.size.h - footer_h + 6, bounds.size.w - 12, footer_h - 10));
  data->hint_layer = text_layer_create(hint_frame);
  text_layer_set_background_color(data->hint_layer, GColorClear);
  text_layer_set_text_color(data->hint_layer, GColorWhite);
  text_layer_set_font(data->hint_layer, fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD));
  text_layer_set_text_alignment(data->hint_layer, GTextAlignmentCenter);
  text_layer_set_overflow_mode(data->hint_layer, GTextOverflowModeWordWrap);
  text_layer_set_text(data->hint_layer, data->hint_text);
#if defined(PBL_ROUND)
  text_layer_enable_screen_text_flow_and_paging(data->hint_layer, 8);
#endif
  layer_add_child(root, text_layer_get_layer(data->hint_layer));

  window_set_click_config_provider_with_context(window, prv_click_config_provider, data);
}

static void prv_window_unload(Window *window) {
  ConfirmWindowData *data = (ConfirmWindowData *)window_get_user_data(window);
  if (data) {
    if (data->hint_layer) {
      text_layer_destroy(data->hint_layer);
    }
    if (data->body_layer) {
      text_layer_destroy(data->body_layer);
    }
    if (data->title_layer) {
      text_layer_destroy(data->title_layer);
    }
    if (data->bg_layer) {
      layer_destroy(data->bg_layer);
    }
    free(data);
  }
  window_destroy(window);
}

void win_confirm_push(const char *title, const char *body, const char *confirm_label,
                      WinConfirmCallback on_confirm, void *ctx) {
  ConfirmWindowData *data = calloc(1, sizeof(ConfirmWindowData));
  if (!data) {
    return;
  }

  snprintf(data->title, sizeof(data->title), "%s", (title && title[0]) ? title : "Confirmar");
  snprintf(data->body, sizeof(data->body), "%s", body ? body : "");
  snprintf(data->confirm_label, sizeof(data->confirm_label), "%s",
           (confirm_label && confirm_label[0]) ? confirm_label : "Aceptar");
  snprintf(data->hint_text, sizeof(data->hint_text), "SELECT: %s\nBACK: Cancelar",
           data->confirm_label);
  data->on_confirm = on_confirm;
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
