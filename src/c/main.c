#include <pebble.h>

#include "app/app_context.h"
#include "app/win_alert.h"
#include "app/win_main.h"

static void prv_on_worker_alert(void) {
  if (quiet_time_is_active()) {
    app_ctx_handle_quiet_defer();
    return;
  }
  win_alert_push(false);
}

int main(void) {
  app_ctx_init();
  app_ctx_set_alert_cb(prv_on_worker_alert);

  AppContext *ctx = app_ctx_get();
  if (ctx->st.pending_alert) {
    if (quiet_time_is_active()) {
      app_ctx_handle_quiet_defer();
      if (launch_reason() == APP_LAUNCH_WORKER) {
        app_ctx_deinit();
        return 0;
      }
      win_main_push();
    } else {
      win_alert_push(false);
    }
  } else {
    win_main_push();
  }

  app_event_loop();
  app_ctx_deinit();
  return 0;
}
