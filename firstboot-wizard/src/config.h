#ifndef FIRSTBOOT_CONFIG_H
#define FIRSTBOOT_CONFIG_H

#define CONFIG_DEFAULT_PATH "/etc/firstboot-wizard.conf"
#define HELPER_DEFAULT_PATH "/usr/libexec/firstboot-wizard/firstboot-wizard-helper"

enum {
    STEP_COUNTRY   = 1 << 0,
    STEP_TIMEZONE  = 1 << 1,
    STEP_WIFI      = 1 << 2,
    STEP_AUTOLOGIN = 1 << 3,
    STEP_SSH       = 1 << 4,
};

typedef struct {
    char name[64];
    char fb[128];
    int  rotation;
    char logo[256];
    char country[3];
    int  steps;
    int  autologin;
    int  reboot;
    char helper[256];
} config_t;

int config_load(config_t * c, const char * path, int required);

int config_parse_steps(const char * list);

#endif
