#include "win_settings.h"

#include <pebble.h>
#include <stdio.h>
#include <stdlib.h>

#include "app_context.h"
#include "win_alert.h"
#include "win_confirm.h"

#define SETTINGS_WORKER_REFRESH_MS 500

typedef enum {
  SETTINGS_ROW_PAUSE_TODAY = 0,
  SETTINGS_ROW_BLISTER_INC = 1,
  SETTINGS_ROW_BLISTER_DEC = 2,
  SETTINGS_ROW_ADD_PACK = 3,
  SETTINGS_ROW_WORKER = 4,
  SETTINGS_ROW_TEST_ALERT = 5,
  SETTINGS_ROW_COUNT = 6,
} SettingsRow;

typedef struct {
  Window *window;
  MenuLayer *menu_layer;
  AppTimer *worker_timer;
} SettingsWindowData;

static SettingsWindowData *s_active_settings = NULL;

static void prv_cancel_worker_timer(SettingsWindowData *data) {
  if (data && data->worker_timer) {
    app_timer_cancel(data->worker_timer);
    data->worker_timer = NULL;
  }
}

static void prv_refresh_ui(SettingsWindowData *data) {
  if (data && data->menu_layer) {
    menu_layer_reload_data(data->menu_layer);
  }
}

static void prv_on_ctx_change(void) {
  prv_refresh_ui(s_active_settings);
}

static void prv_worker_timer_cb(void *context) {
  SettingsWindowData *data = (SettingsWindowData *)context;
  if (!data) {
    return;
  }
  data->worker_timer = NULL;
  prv_refresh_ui(data);
}

static void prv_confirm_add_pack_cb(void *context) {
  (void)context;
  app_ctx_refill_blister(true);
  vibes_short_pulse();
}

static uint16_t prv_get_num_sections(MenuLayer *menu_layer, void *context) {
  (void)menu_layer;
  (void)context;
  return 1;
}

static uint16_t prv_get_num_rows(MenuLayer *menu_layer, uint16_t section_index, void *context) {
  (void)menu_layer;
  (void)section_index;
  (void)context;
  return SETTINGS_ROW_COUNT;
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
  (void)section_index;
  (void)context;
  GRect bounds = layer_get_bounds(cell_layer);

  graphics_context_set_fill_color(ctx, GColorOxfordBlue);
  graphics_fill_rect(ctx, bounds, 0, GCornerNone);

  const int16_t pad_x = PBL_IF_ROUND_ELSE(28, 8);
  graphics_context_set_text_color(ctx, GColorWhite);
  graphics_draw_text(ctx, "Ajustes rápidos", fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD),
                     GRect(pad_x, PBL_IF_ROUND_ELSE(6, 3), bounds.size.w - 2 * pad_x,
                           bounds.size.h - 6),
                     GTextOverflowModeTrailingEllipsis,
                     PBL_IF_ROUND_ELSE(GTextAlignmentCenter, GTextAlignmentLeft), NULL);
}

static void prv_draw_row(GContext *ctx, const Layer *cell_layer, MenuIndex *cell_index,
                         void *context) {
  (void)context;
  AppContext *app_ctx = app_ctx_get();
  char title[32];
  char subtitle[36];

  switch ((SettingsRow)cell_index->row) {
    case SETTINGS_ROW_PAUSE_TODAY:
      menu_cell_basic_draw(ctx, cell_layer, "Pausar avisos hoy",
                           app_ctx->st.paused_today ? "Activado" : "Desactivado", NULL);
      break;

    case SETTINGS_ROW_BLISTER_INC:
      snprintf(subtitle, sizeof(subtitle), "Actual: %u/%u",
               (unsigned)app_ctx->st.blister_remaining, (unsigned)app_ctx->cfg.blister_size);
      menu_cell_basic_draw(ctx, cell_layer, "Blister +1", subtitle, NULL);
      break;

    case SETTINGS_ROW_BLISTER_DEC:
      snprintf(subtitle, sizeof(subtitle), "Actual: %u/%u",
               (unsigned)app_ctx->st.blister_remaining, (unsigned)app_ctx->cfg.blister_size);
      menu_cell_basic_draw(ctx, cell_layer, "Blister -1", subtitle, NULL);
      break;

    case SETTINGS_ROW_ADD_PACK: {
      uint16_t total = (uint16_t)app_ctx->st.blister_remaining + (uint16_t)app_ctx->cfg.blister_size;
      if (total > 255) {
        total = 255;
      }
      snprintf(title, sizeof(title), "Sumar blister (+%u)", (unsigned)app_ctx->cfg.blister_size);
      snprintf(subtitle, sizeof(subtitle), "Actual: %u -> %u",
               (unsigned)app_ctx->st.blister_remaining, (unsigned)total);
      menu_cell_basic_draw(ctx, cell_layer, title, subtitle, NULL);
      break;
    }

    case SETTINGS_ROW_WORKER:
      menu_cell_basic_draw(ctx, cell_layer, "Worker 2º plano",
                           app_worker_is_running() ? "Activo" : "Detenido", NULL);
      break;

    case SETTINGS_ROW_TEST_ALERT:
      menu_cell_basic_draw(ctx, cell_layer, "Probar aviso", "Abrir pantalla de aviso", NULL);
      break;

    default:
      break;
  }
}

static void prv_select_click(MenuLayer *menu_layer, MenuIndex *cell_index, void *context) {
  (void)menu_layer;
  SettingsWindowData *data = (SettingsWindowData *)context;
  if (!data) {
    return;
  }

  AppContext *app_ctx = app_ctx_get();

  switch ((SettingsRow)cell_index->row) {
    case SETTINGS_ROW_PAUSE_TODAY:
      app_ctx_toggle_pause_today();
      vibes_short_pulse();
      prv_refresh_ui(data);
      break;

    case SETTINGS_ROW_BLISTER_INC:
      app_ctx_adjust_blister(+1);
      vibes_short_pulse();
      prv_refresh_ui(data);
      break;

    case SETTINGS_ROW_BLISTER_DEC:
      app_ctx_adjust_blister(-1);
      vibes_short_pulse();
      prv_refresh_ui(data);
      break;

    case SETTINGS_ROW_ADD_PACK: {
      char body[96];
      snprintf(body, sizeof(body), "¿Sumar %u pastillas al blister actual (%u)?",
               (unsigned)app_ctx->cfg.blister_size, (unsigned)app_ctx->st.blister_remaining);
      win_confirm_push("Sumar blister", body, "Sumar", prv_confirm_add_pack_cb, NULL);
      break;
    }

    case SETTINGS_ROW_WORKER:
      app_ctx_restart_worker();
      vibes_short_pulse();
      prv_refresh_ui(data);
      prv_cancel_worker_timer(data);
      data->worker_timer =
          app_timer_register(SETTINGS_WORKER_REFRESH_MS, prv_worker_timer_cb, data);
      break;

    case SETTINGS_ROW_TEST_ALERT:
      win_alert_push(true);
      break;

    default:
      break;
  }
}

static void prv_window_load(Window *window) {
  SettingsWindowData *data = (SettingsWindowData *)window_get_user_data(window);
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

static void prv_window_appear(Window *window) {
  SettingsWindowData *data = (SettingsWindowData *)window_get_user_data(window);
  s_active_settings = data;
  app_ctx_set_change_cb(prv_on_ctx_change);
  prv_refresh_ui(data);
}

static void prv_window_disappear(Window *window) {
  SettingsWindowData *data = (SettingsWindowData *)window_get_user_data(window);
  prv_cancel_worker_timer(data);
  if (s_active_settings == data) {
    s_active_settings = NULL;
    if (app_ctx_get()->on_change == prv_on_ctx_change) {
      app_ctx_set_change_cb(NULL);
    }
  }
}

static void prv_window_unload(Window *window) {
  SettingsWindowData *data = (SettingsWindowData *)window_get_user_data(window);
  if (data) {
    prv_cancel_worker_timer(data);
    if (s_active_settings == data) {
      s_active_settings = NULL;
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

void win_settings_push(void) {
  SettingsWindowData *data = calloc(1, sizeof(SettingsWindowData));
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
