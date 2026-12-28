#pragma once

typedef void (*WinConfirmCallback)(void *ctx);

void win_confirm_push(const char *title, const char *body, const char *confirm_label,
                      WinConfirmCallback on_confirm, void *ctx);
