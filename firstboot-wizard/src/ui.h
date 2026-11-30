#ifndef FIRSTBOOT_UI_H
#define FIRSTBOOT_UI_H

#include "lvgl.h"
#include "config.h"

#include <stdio.h>

void ui_start(lv_display_t * disp, lv_group_t * group, const config_t * cfg, int dry_run);

int ui_done(void);

int ui_wants_reboot(void);

void ui_print_answers(FILE * f);

void ui_shutdown(void);

#endif
