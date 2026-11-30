#define _GNU_SOURCE
#include "config.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static char * trim(char * s)
{
    while(isspace((unsigned char)*s))
        s++;
    char * e = s + strlen(s);
    while(e > s && isspace((unsigned char)e[-1]))
        *--e = 0;
    size_t n = strlen(s);
    if(n >= 2 && ((s[0] == '"' && s[n - 1] == '"') || (s[0] == '\'' && s[n - 1] == '\''))) {
        s[n - 1] = 0;
        s++;
    }
    return s;
}

static int yes(const char * v)
{
    return !strcasecmp(v, "yes") || !strcasecmp(v, "true") || !strcmp(v, "1") || !strcasecmp(v, "on");
}

int config_parse_steps(const char * list)
{
    int steps = 0;
    char buf[256];
    snprintf(buf, sizeof(buf), "%s", list);
    for(char * save = NULL, * t = strtok_r(buf, ", \t", &save); t; t = strtok_r(NULL, ", \t", &save)) {
        if(!strcasecmp(t, "country")) steps |= STEP_COUNTRY;
        else if(!strcasecmp(t, "timezone")) steps |= STEP_TIMEZONE;
        else if(!strcasecmp(t, "wifi")) steps |= STEP_WIFI;
        else if(!strcasecmp(t, "autologin")) steps |= STEP_AUTOLOGIN;
        else if(!strcasecmp(t, "ssh")) steps |= STEP_SSH;
        else if(!strcasecmp(t, "none")) ;
        else return -1;
    }
    return steps;
}

int config_load(config_t * c, const char * path, int required)
{
    memset(c, 0, sizeof(*c));
    snprintf(c->name, sizeof(c->name), "%s", "device");
    snprintf(c->fb, sizeof(c->fb), "%s", "/dev/fb0");
    snprintf(c->helper, sizeof(c->helper), "%s", HELPER_DEFAULT_PATH);
    c->steps = STEP_COUNTRY | STEP_TIMEZONE | STEP_WIFI | STEP_AUTOLOGIN | STEP_SSH;
    c->autologin = 1;
    c->reboot = 1;

    FILE * f = fopen(path, "r");
    if(!f) {
        if(errno == ENOENT && !required)
            return 0;
        fprintf(stderr, "firstboot-wizard: can't read %s: %s\n", path, strerror(errno));
        return -1;
    }

    char line[512];
    int lineno = 0, bad = 0;
    while(fgets(line, sizeof(line), f)) {
        lineno++;
        char * s = trim(line);
        if(!*s || *s == '#')
            continue;
        char * eq = strchr(s, '=');
        if(!eq) {
            fprintf(stderr, "%s:%d: expected KEY=value\n", path, lineno);
            bad = 1;
            continue;
        }
        *eq = 0;
        char * k = trim(s);
        char * v = trim(eq + 1);

        if(!strcasecmp(k, "name")) snprintf(c->name, sizeof(c->name), "%s", v);
        else if(!strcasecmp(k, "fb")) snprintf(c->fb, sizeof(c->fb), "%s", v);
        else if(!strcasecmp(k, "logo")) snprintf(c->logo, sizeof(c->logo), "%s", v);
        else if(!strcasecmp(k, "helper")) snprintf(c->helper, sizeof(c->helper), "%s", v);
        else if(!strcasecmp(k, "rotation")) {
            int r = atoi(v);
            if(r != 0 && r != 90 && r != 180 && r != 270) {
                fprintf(stderr, "%s:%d: rotation must be 0, 90, 180 or 270\n", path, lineno);
                bad = 1;
            }
            else c->rotation = r;
        }
        else if(!strcasecmp(k, "country")) {
            if(*v && !(strlen(v) == 2 && isalpha((unsigned char)v[0]) && isalpha((unsigned char)v[1]))) {
                fprintf(stderr, "%s:%d: country must be a two-letter code like US\n", path, lineno);
                bad = 1;
            }
            else {
                c->country[0] = (char)toupper((unsigned char)v[0]);
                c->country[1] = *v ? (char)toupper((unsigned char)v[1]) : 0;
                c->country[2] = 0;
            }
        }
        else if(!strcasecmp(k, "steps")) {
            int st = config_parse_steps(v);
            if(st < 0) {
                fprintf(stderr, "%s:%d: steps: use country, timezone, wifi, autologin, ssh (or none)\n", path, lineno);
                bad = 1;
            }
            else c->steps = st;
        }
        else if(!strcasecmp(k, "autologin")) c->autologin = yes(v);
        else if(!strcasecmp(k, "finish")) {
            if(!strcasecmp(v, "reboot")) c->reboot = 1;
            else if(!strcasecmp(v, "exit")) c->reboot = 0;
            else {
                fprintf(stderr, "%s:%d: finish must be reboot or exit\n", path, lineno);
                bad = 1;
            }
        }
        else if(!strcasecmp(k, "groups") || !strcasecmp(k, "shell") || !strcasecmp(k, "replace_user")) ;
        else fprintf(stderr, "%s:%d: unknown key '%s' (ignored)\n", path, lineno, k);
    }
    fclose(f);
    return bad ? -1 : 0;
}
