#ifndef FIRSTBOOT_INPUT_TTY_H
#define FIRSTBOOT_INPUT_TTY_H

#include "lvgl.h"

#define TTY_KEY_PGUP 0x110001u
#define TTY_KEY_PGDN 0x110002u

int tty_input_init(int fd, int allow_quit);

void tty_input_restore(void);

lv_indev_t * tty_input_create_indev(void);

#endif
