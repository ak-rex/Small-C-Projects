#define _GNU_SOURCE
#include "data.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

static char * xstrdup(const char * s)
{
    char * d = strdup(s ? s : "");
    if(!d) {
        fprintf(stderr, "firstboot-wizard: out of memory\n");
        exit(1);
    }
    return d;
}

static void make_search(item_t * it)
{
    char buf[512];
    snprintf(buf, sizeof(buf), "%s %s %s", it->text, it->detail, it->key);
    char folded[512];
    text_fold(buf, folded, sizeof(folded));
    for(char * p = folded; *p; p++) {
        *p = (char)tolower((unsigned char)*p);
        if(*p == '_' || *p == '/')
            *p = ' ';
    }
    it->search = xstrdup(folded);
}

item_t * items_add(items_t * l, const char * key, const char * text, const char * detail)
{
    if(l->n == l->cap) {
        l->cap = l->cap ? l->cap * 2 : 64;
        item_t * v = realloc(l->v, (size_t)l->cap * sizeof(*v));
        if(!v) {
            fprintf(stderr, "firstboot-wizard: out of memory\n");
            exit(1);
        }
        l->v = v;
    }
    item_t * it = &l->v[l->n++];
    memset(it, 0, sizeof(*it));
    char shown[256];
    text_fold(text, shown, sizeof(shown));
    it->key = xstrdup(key);
    it->text = xstrdup(shown);
    text_fold(detail ? detail : "", shown, sizeof(shown));
    it->detail = xstrdup(shown);
    it->extra = xstrdup("");
    it->num = -1;
    make_search(it);
    return it;
}

static void item_free(item_t * it)
{
    free(it->key);
    free(it->text);
    free(it->detail);
    free(it->search);
    free(it->extra);
}

void items_free(items_t * l)
{
    for(int i = 0; i < l->n; i++)
        item_free(&l->v[i]);
    free(l->v);
    memset(l, 0, sizeof(*l));
}

static const char latin1[] = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTs" "aaaaaaaceeeeiiiidnooooo/ouuuuyty";
static const char latin_ext_a[] =
    "AaAaAa" "CcCcCcCc" "DdDd" "EeEeEeEeEe" "GgGgGgGg" "HhHh" "IiIiIiIiIi" "Ii" "Jj" "Kkk"
    "LlLlLlLlLl" "NnNnNnnNn" "OoOoOo" "Oo" "RrRrRr" "SsSsSsSs" "TtTtTt" "UuUuUuUuUuUu" "WwYy" "Y" "ZzZzZz" "s";

void text_fold(const char * in, char * out, size_t n)
{
    size_t o = 0;
    const unsigned char * s = (const unsigned char *)in;
    while(*s && o + 1 < n) {
        unsigned c = *s;
        char r;
        if(c < 0x80) {
            r = (c >= 0x20 && c != 0x7f) ? (char)c : ' ';
            s++;
        }
        else if((c & 0xe0) == 0xc0 && (s[1] & 0xc0) == 0x80) {
            unsigned cp = ((c & 0x1f) << 6) | (s[1] & 0x3f);
            if(cp >= 0xc0 && cp <= 0xff) r = latin1[cp - 0xc0];
            else if(cp >= 0x100 && cp <= 0x17f) r = latin_ext_a[cp - 0x100];
            else if(cp == 0xa0) r = ' ';
            else r = '?';
            s += 2;
        }
        else if((c & 0xf0) == 0xe0 && (s[1] & 0xc0) == 0x80 && (s[2] & 0xc0) == 0x80) {
            unsigned cp = ((c & 0x0f) << 12) | ((s[1] & 0x3f) << 6) | (s[2] & 0x3f);
            if(cp == 0x2018 || cp == 0x2019) r = '\'';
            else if(cp == 0x201c || cp == 0x201d) r = '"';
            else if(cp == 0x2013 || cp == 0x2014) r = '-';
            else r = '?';
            s += 3;
        }
        else {
            r = '?';
            s++;
            while((*s & 0xc0) == 0x80)
                s++;
        }
        out[o++] = r;
    }
    out[o] = 0;
}

const char * zoneinfo_dir(void)
{
    const char * d = getenv("FIRSTBOOT_ZONEINFO");
    return d && *d ? d : "/usr/share/zoneinfo";
}

static FILE * open_tab(const char * name)
{
    char path[512];
    snprintf(path, sizeof(path), "%s/%s", zoneinfo_dir(), name);
    return fopen(path, "r");
}

static int zone_exists(const char * zone)
{
    char path[512];
    snprintf(path, sizeof(path), "%s/%s", zoneinfo_dir(), zone);
    return access(path, R_OK) == 0;
}

static int split_tabs(char * line, char ** f, int max)
{
    line[strcspn(line, "\r\n")] = 0;
    int n = 0;
    char * p = line;
    while(n < max) {
        f[n++] = p;
        char * t = strchr(p, '\t');
        if(!t)
            break;
        *t = 0;
        p = t + 1;
    }
    return n;
}

static int by_text(const void * a, const void * b)
{
    return strcasecmp(((const item_t *)a)->text, ((const item_t *)b)->text);
}

static int by_key(const void * a, const void * b)
{
    return strcmp(((const item_t *)a)->key, ((const item_t *)b)->key);
}

int data_countries(items_t * out)
{
    FILE * f = open_tab("iso3166.tab");
    if(!f)
        return -1;
    char line[512];
    while(fgets(line, sizeof(line), f)) {
        if(line[0] == '#')
            continue;
        char * fl[2];
        if(split_tabs(line, fl, 2) < 2 || strlen(fl[0]) != 2)
            continue;
        items_add(out, fl[0], fl[1], fl[0]);
    }
    fclose(f);
    qsort(out->v, (size_t)out->n, sizeof(item_t), by_text);
    return out->n;
}

const char * data_country_name(const items_t * countries, const char * code)
{
    for(int i = 0; i < countries->n; i++)
        if(!strcmp(countries->v[i].key, code))
            return countries->v[i].text;
    return "";
}

static void pretty_zone(const char * zone, char * out, size_t n)
{
    snprintf(out, n, "%s", zone);
    for(char * p = out; *p; p++)
        if(*p == '_')
            *p = ' ';
}

static int zones_from(items_t * out, const char * tab, const char * code)
{
    FILE * f = open_tab(tab);
    if(!f)
        return -1;
    char line[512];
    while(fgets(line, sizeof(line), f)) {
        if(line[0] == '#')
            continue;
        char * fl[4];
        int nf = split_tabs(line, fl, 4);
        if(nf < 3 || !zone_exists(fl[2]))
            continue;
        if(code) {
            char list[256];
            snprintf(list, sizeof(list), ",%s,", fl[0]);
            char want[8];
            snprintf(want, sizeof(want), ",%s,", code);
            if(!strstr(list, want))
                continue;
        }
        else {
            int seen = 0;
            for(int i = 0; i < out->n && !seen; i++)
                seen = !strcmp(out->v[i].key, fl[2]);
            if(seen)
                continue;
        }
        char shown[256];
        pretty_zone(fl[2], shown, sizeof(shown));
        items_add(out, fl[2], shown, nf > 3 ? fl[3] : "");
    }
    fclose(f);
    return out->n;
}

int data_zones_for_country(items_t * out, const char * code)
{
    int n = zones_from(out, "zone.tab", code);
    if(n <= 0) {
        items_free(out);
        n = zones_from(out, "zone1970.tab", code);
    }
    return n;
}

int data_all_zones(items_t * out)
{
    int n = zones_from(out, "zone.tab", NULL);
    if(n <= 0) {
        items_free(out);
        n = zones_from(out, "zone1970.tab", NULL);
    }
    if(n < 0)
        n = 0;
    qsort(out->v, (size_t)out->n, sizeof(item_t), by_key);
    items_add(out, "Etc/UTC", "UTC", "Coordinated Universal Time");
    return out->n;
}

static const char * next_field(const char * p, char * out, size_t n)
{
    size_t o = 0;
    while(*p && *p != ':') {
        if(*p == '\\' && p[1])
            p++;
        if(o + 1 < n)
            out[o++] = *p;
        p++;
    }
    out[o] = 0;
    return *p == ':' ? p + 1 : p;
}

void wifi_add_line(items_t * nets, const char * line)
{
    char inuse[8], sig[8], sec[64], ssid[256];
    const char * p = line;
    p = next_field(p, inuse, sizeof(inuse));
    p = next_field(p, sig, sizeof(sig));
    p = next_field(p, sec, sizeof(sec));
    size_t o = 0;
    while(*p && o + 1 < sizeof(ssid)) {
        if(*p == '\\' && p[1])
            p++;
        ssid[o++] = *p++;
    }
    ssid[o] = 0;

    if(!ssid[0] || !isdigit((unsigned char)sig[0]))
        return;
    int signal = atoi(sig);
    if(!strcmp(sec, "--"))
        sec[0] = 0;

    for(int i = 0; i < nets->n; i++) {
        item_t * it = &nets->v[i];
        if(strcmp(it->key, ssid))
            continue;
        if(inuse[0] == '*')
            it->flag = 1;
        if(signal > it->num) {
            it->num = signal;
            free(it->extra);
            it->extra = xstrdup(sec);
            char d[32];
            snprintf(d, sizeof(d), "%d%%", signal);
            free(it->detail);
            it->detail = xstrdup(d);
        }
        return;
    }
    char d[32];
    snprintf(d, sizeof(d), "%d%%", signal);
    item_t * it = items_add(nets, ssid, ssid, d);
    it->num = signal;
    it->flag = inuse[0] == '*';
    free(it->extra);
    it->extra = xstrdup(sec);
}

static int by_signal(const void * a, const void * b)
{
    const item_t * x = a, * y = b;
    if(x->flag != y->flag)
        return y->flag - x->flag;
    return y->num - x->num;
}

void wifi_sort(items_t * nets)
{
    qsort(nets->v, (size_t)nets->n, sizeof(item_t), by_signal);
}
