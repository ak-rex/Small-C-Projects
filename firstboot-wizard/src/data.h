#ifndef FIRSTBOOT_DATA_H
#define FIRSTBOOT_DATA_H

#include <stddef.h>

typedef struct {
    char * key;
    char * text;
    char * detail;
    char * search;
    char * extra;
    int    num;
    int    flag;
} item_t;

typedef struct {
    item_t * v;
    int n, cap;
} items_t;

item_t * items_add(items_t * l, const char * key, const char * text, const char * detail);
void items_free(items_t * l);

const char * zoneinfo_dir(void);

int data_countries(items_t * out);

const char * data_country_name(const items_t * countries, const char * code);

int data_zones_for_country(items_t * out, const char * code);

int data_all_zones(items_t * out);

void text_fold(const char * in, char * out, size_t n);

void wifi_add_line(items_t * nets, const char * line);

void wifi_sort(items_t * nets);

#endif
