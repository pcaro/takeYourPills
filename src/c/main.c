#include <pebble.h>

#include "app/app_context.h"
#include "app/win_alert.h"
#include "app/win_main.h"

int main(void) {
  app_ctx_init();

  AppContext *ctx = app_ctx_get();
  if (ctx->st.pending_alert) {
    if (quiet_time_is_active()) {
      app_ctx_handle_quiet_defer();
      app_ctx_deinit();
      return 0;
    }
    win_alert_push(false);
  } else {
    win_main_push();
  }

  app_event_loop();
  app_ctx_deinit();
  return 0;
}
