#define _GNU_SOURCE
#include "ui.h"
#include "data.h"
#include "input_tty.h"
#include "job.h"

#include <ctype.h>
#include <grp.h>
#include <pwd.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

extern const lv_image_dsc_t debian_logo;

#define C_BG      lv_color_hex(0x000000)
#define C_RED     lv_color_hex(0xCB0419)
#define C_WHITE   lv_color_hex(0xFFFFFF)
#define C_TEXT2   lv_color_hex(0xD0D0D0)
#define C_MUTED   lv_color_hex(0x8C8C8C)
#define C_FIELD   lv_color_hex(0x161616)
#define C_CYAN    lv_color_hex(0x50C8FF)
#define C_GREEN   lv_color_hex(0x3CC85A)

typedef struct {
    int w, h, s;
    int pad, gap, radius, border;
    int small;
    const lv_font_t * title;
    const lv_font_t * body;
    const lv_font_t * hint;
} metrics_t;

static metrics_t M;
static lv_group_t * G;
static const config_t * CFG;
static int DRY_RUN;

static struct {
    char username[33];
    char password[128];
    char country[3];
    char timezone[64];
    char wifi[256];
    char wifi_country_set[3];
    int  autologin;
    int  ssh;
} A;

static int done, want_reboot;

static items_t countries;
static items_t zones;
static int zones_all;
static char zones_country[3];
static items_t nets;
static items_t yesno;

#define SPECIAL "\x01"

static void metrics_init(lv_display_t * disp)
{
    M.w = lv_display_get_horizontal_resolution(disp);
    M.h = lv_display_get_vertical_resolution(disp);
    M.s = M.w < M.h ? M.w : M.h;
    M.small = M.s <= 240;

    if(M.s <= 240) {
        M.title = &lv_font_montserrat_24; M.body = &lv_font_montserrat_14; M.hint = &lv_font_montserrat_12;
    }
    else if(M.s <= 480) {
        M.title = &lv_font_montserrat_32; M.body = &lv_font_montserrat_20; M.hint = &lv_font_montserrat_16;
    }
    else if(M.s <= 800) {
        M.title = &lv_font_montserrat_48; M.body = &lv_font_montserrat_28; M.hint = &lv_font_montserrat_20;
    }
    else {
        M.title = &lv_font_montserrat_48; M.body = &lv_font_montserrat_32; M.hint = &lv_font_montserrat_24;
    }
    M.pad    = M.s / 28 > 4 ? M.s / 28 : 4;
    M.gap    = M.s / 40 > 3 ? M.s / 40 : 3;
    M.radius = M.s / 20 > 6 ? M.s / 20 : 6;
    M.border = M.s / 120 > 2 ? M.s / 120 : 2;
}

static void plain(lv_obj_t * o)
{
    lv_obj_set_style_bg_opa(o, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(o, 0, 0);
    lv_obj_set_style_pad_all(o, 0, 0);
    lv_obj_set_style_radius(o, 0, 0);
    lv_obj_set_style_outline_width(o, 0, LV_STATE_FOCUS_KEY);
    lv_obj_set_scrollable(o, false);
}

static lv_obj_t * label(lv_obj_t * parent, const char * text, const lv_font_t * font, lv_color_t color)
{
    lv_obj_t * l = lv_label_create(parent);
    lv_label_set_text(l, text);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, color, 0);
    return l;
}

static lv_obj_t * para(lv_obj_t * parent, const char * text, const lv_font_t * font, lv_color_t color)
{
    lv_obj_t * l = label(parent, text, font, color);
    lv_obj_set_width(l, LV_PCT(100));
    lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_WRAP);
    return l;
}

static lv_obj_t * column(lv_obj_t * parent)
{
    lv_obj_t * c = lv_obj_create(parent);
    plain(c);
    lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(c, M.gap, 0);
    return c;
}

static lv_obj_t * hdr_count;

static lv_obj_t * new_screen(const char * header, const char * footer, lv_obj_t ** scr_out)
{
    lv_obj_t * scr = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(scr, C_BG, 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_set_scrollable(scr, false);

    lv_obj_t * frame = lv_obj_create(scr);
    lv_obj_set_size(frame, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_opa(frame, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_color(frame, C_RED, 0);
    lv_obj_set_style_border_width(frame, M.border, 0);
    lv_obj_set_style_radius(frame, M.radius, 0);
    lv_obj_set_style_pad_all(frame, M.pad, 0);
    lv_obj_set_style_pad_row(frame, M.gap, 0);
    lv_obj_set_flex_flow(frame, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scrollable(frame, false);

    hdr_count = NULL;
    if(header) {
        lv_obj_t * row = lv_obj_create(frame);
        plain(row);
        lv_obj_set_size(row, LV_PCT(100), LV_SIZE_CONTENT);
        lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_t * h = label(row, header, M.hint, C_RED);
        lv_obj_set_style_text_letter_space(h, 1, 0);
        hdr_count = label(row, "", M.hint, C_MUTED);
    }

    lv_obj_t * content = column(frame);
    lv_obj_set_width(content, LV_PCT(100));
    lv_obj_set_flex_grow(content, 1);

    if(footer)
        label(frame, footer, M.hint, C_MUTED);

    *scr_out = scr;
    return content;
}

static void show_group(lv_obj_t * scr, lv_obj_t * const * objs, int n, lv_obj_t * focus)
{
    lv_indev_t * in = lv_indev_active();
    if(in && lv_indev_get_state(in) == LV_INDEV_STATE_PRESSED)
        lv_indev_wait_release(in);

    lv_group_remove_all_objs(G);
    for(int i = 0; i < n; i++)
        lv_group_add_obj(G, objs[i]);
    if(focus)
        lv_group_focus_obj(focus);
    lv_screen_load_anim(scr, LV_SCREEN_LOAD_ANIM_FADE_IN, 120, 0, true);
}

static void show(lv_obj_t * scr, lv_obj_t * focus)
{
    show_group(scr, &focus, focus ? 1 : 0, focus);
}

typedef int (*key_fn)(uint32_t key);

static void key_event(lv_event_t * e)
{
    key_fn fn = (key_fn)lv_event_get_user_data(e);
    uint32_t key = lv_event_get_key(e);
    if(fn && fn(key))
        lv_event_stop_processing(e);
    else if(key == TTY_KEY_PGUP || key == TTY_KEY_PGDN)
        lv_event_stop_processing(e);
}

static void on_keys(lv_obj_t * obj, key_fn fn)
{
    lv_obj_add_event_cb(obj, key_event, (lv_event_code_t)(LV_EVENT_KEY | LV_EVENT_PREPROCESS), (void *)fn);
}

static lv_obj_t * key_sink(lv_obj_t * parent, key_fn fn)
{
    lv_obj_t * o = lv_obj_create(parent);
    plain(o);
    lv_obj_set_size(o, 1, 1);
    lv_obj_set_ignore_layout(o, true);
    on_keys(o, fn);
    return o;
}

static lv_obj_t * logo_box(lv_obj_t * parent, int w, int h)
{
    lv_obj_t * box = lv_obj_create(parent);
    lv_obj_set_size(box, w, h);
    lv_obj_set_style_bg_opa(box, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_color(box, C_RED, 0);
    lv_obj_set_style_border_width(box, M.border, 0);
    lv_obj_set_style_radius(box, M.radius, 0);
    lv_obj_set_style_pad_all(box, M.pad + M.gap, 0);
    lv_obj_set_scrollable(box, false);

    lv_obj_t * img = lv_image_create(box);
    static char logo_src[300];
    static int logo_ok = -1;
    if(CFG->logo[0] && logo_ok != 0) {
        snprintf(logo_src, sizeof(logo_src), "A:%s", CFG->logo);
        lv_image_header_t hd;
        logo_ok = lv_image_decoder_get_info(logo_src, &hd) == LV_RESULT_OK;
        if(!logo_ok)
            fprintf(stderr, "firstboot-wizard: can't load logo %s, using the built-in one\n", CFG->logo);
    }
    if(CFG->logo[0] && logo_ok == 1)
        lv_image_set_src(img, logo_src);
    else
        lv_image_set_src(img, &debian_logo);
    lv_obj_set_size(img, LV_PCT(100), LV_PCT(100));
    lv_image_set_inner_align(img, LV_IMAGE_ALIGN_CONTAIN);
    lv_obj_center(img);
    return box;
}

static lv_obj_t * button(lv_obj_t * parent, const char * text, key_fn fn)
{
    lv_obj_t * b = lv_button_create(parent);
    lv_obj_set_style_bg_color(b, C_BG, 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(b, C_RED, 0);
    lv_obj_set_style_border_width(b, M.border, 0);
    lv_obj_set_style_radius(b, M.radius, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_set_style_pad_hor(b, M.pad * 2, 0);
    lv_obj_set_style_pad_ver(b, M.gap + 1, 0);
    lv_obj_set_style_bg_color(b, C_RED, LV_STATE_FOCUSED);
    lv_obj_set_style_outline_width(b, 0, LV_STATE_FOCUSED);
    lv_obj_set_style_outline_width(b, 0, LV_STATE_FOCUS_KEY);
    label(b, text, M.body, C_WHITE);
    on_keys(b, fn);
    return b;
}

static lv_obj_t * text_field(lv_obj_t * parent, const char * placeholder, int max_len, key_fn fn)
{
    lv_obj_t * ta = lv_textarea_create(parent);
    lv_textarea_set_one_line(ta, true);
    lv_textarea_set_max_length(ta, (uint32_t)max_len);
    lv_textarea_set_placeholder_text(ta, placeholder);
    lv_obj_set_width(ta, LV_PCT(100));
    lv_obj_set_style_text_font(ta, M.body, 0);
    lv_obj_set_style_text_color(ta, C_WHITE, 0);
    lv_obj_set_style_text_color(ta, C_MUTED, LV_PART_TEXTAREA_PLACEHOLDER);
    lv_obj_set_style_bg_color(ta, C_FIELD, 0);
    lv_obj_set_style_border_color(ta, C_MUTED, 0);
    lv_obj_set_style_border_width(ta, M.border, 0);
    lv_obj_set_style_radius(ta, M.radius / 2, 0);
    lv_obj_set_style_pad_all(ta, M.gap + 1, 0);
    lv_obj_set_style_border_color(ta, C_RED, LV_STATE_FOCUSED);
    lv_obj_set_style_outline_width(ta, 0, LV_STATE_FOCUS_KEY);
    lv_obj_set_style_bg_color(ta, C_CYAN, LV_PART_CURSOR | LV_STATE_FOCUSED);
    lv_obj_set_scrollbar_mode(ta, LV_SCROLLBAR_MODE_OFF);
    on_keys(ta, fn);
    return ta;
}

static lv_obj_t * secret_field(lv_obj_t * parent, const char * placeholder, int max_len, key_fn fn)
{
    lv_obj_t * ta = text_field(parent, placeholder, max_len, fn);
    lv_textarea_set_password_mode(ta, true);
    lv_textarea_set_password_bullet(ta, "*");
    lv_textarea_set_password_show_time(ta, 600);
    return ta;
}

static void wipe_field(lv_obj_t * ta)
{
    if(!ta)
        return;
    const char * t = lv_textarea_get_text(ta);
    if(t && *t) {
        explicit_bzero((char *)t, strlen(t));
        lv_textarea_set_text(ta, "");
    }
}

typedef enum { S_USER, S_PASS, S_COUNTRY, S_TZ, S_WIFI, S_LOGIN, S_SSH, S_CONFIRM, S_COUNT } step_t;

static const char * step_names[S_COUNT] = {
    "USERNAME", "PASSWORD", "COUNTRY", "TIMEZONE", "WI-FI", "LOGIN", "SSH", "CONFIRM"
};

static int step_on(step_t s)
{
    switch(s) {
        case S_COUNTRY: return CFG->steps & STEP_COUNTRY;
        case S_TZ:      return CFG->steps & STEP_TIMEZONE;
        case S_WIFI:    return CFG->steps & STEP_WIFI;
        case S_LOGIN:   return CFG->steps & STEP_AUTOLOGIN;
        case S_SSH:     return CFG->steps & STEP_SSH;
        default:        return 1;
    }
}

static char hdr_buf[64];

static const char * step_header(step_t s)
{
    int n = 0, i = 0;
    for(int k = 0; k < S_COUNT; k++)
        if(step_on((step_t)k)) {
            n++;
            if(k == (int)s)
                i = n;
        }
    snprintf(hdr_buf, sizeof(hdr_buf), "STEP %d/%d  " LV_SYMBOL_RIGHT "  %s", i, n, step_names[s]);
    return hdr_buf;
}

static void screen_welcome(void);
static void screen_user(void);
static void screen_pass(void);
static void screen_country(void);
static void screen_tz(int dir);
static void screen_wifi(int dir);
static void screen_login(void);
static void screen_ssh(void);
static void screen_confirm(void);
static void screen_apply(void);

static void go(int s, int dir)
{
    for(;;) {
        if(s < 0) {
            screen_welcome();
            return;
        }
        if(s >= S_COUNT) {
            screen_apply();
            return;
        }
        if(step_on((step_t)s))
            break;
        s += dir;
    }
    switch((step_t)s) {
        case S_USER:    screen_user(); break;
        case S_PASS:    screen_pass(); break;
        case S_COUNTRY: screen_country(); break;
        case S_TZ:      screen_tz(dir); break;
        case S_WIFI:    screen_wifi(dir); break;
        case S_LOGIN:   screen_login(); break;
        case S_SSH:     screen_ssh(); break;
        case S_CONFIRM: screen_confirm(); break;
        default: break;
    }
}

static void step_leave(step_t s, int dir)
{
    go((int)s + dir, dir);
}

static void (*msg_enter)(void);
static void (*msg_esc)(void);

static int msg_key(uint32_t key)
{
    if(key == LV_KEY_ENTER && msg_enter) {
        msg_enter();
        return 1;
    }
    if(key == LV_KEY_ESC && msg_esc) {
        msg_esc();
        return 1;
    }
    return 0;
}

static void screen_message(const char * header, const char * title, lv_color_t title_color, const char * body,
                           const char * footer, void (*on_enter)(void), void (*on_esc)(void))
{
    lv_obj_t * scr;
    lv_obj_t * c = new_screen(header, footer, &scr);
    lv_obj_set_flex_align(c, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    label(c, title, M.title, title_color);
    if(body)
        para(c, body, M.small ? M.hint : M.body, C_TEXT2);
    msg_enter = on_enter;
    msg_esc = on_esc;
    show(scr, key_sink(c, msg_key));
}

static void screen_busy(const char * header, const char * text, void (*on_esc)(void))
{
    lv_obj_t * scr;
    lv_obj_t * c = new_screen(header, on_esc ? "ESC  cancel" : NULL, &scr);
    lv_obj_set_flex_flow(c, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(c, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(c, M.pad, 0);

    int sz = M.s / 5;
    lv_obj_t * sp = lv_spinner_create(c);
    lv_obj_set_size(sp, sz, sz);
    lv_obj_set_style_arc_width(sp, M.border + 1, 0);
    lv_obj_set_style_arc_width(sp, M.border + 1, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(sp, C_FIELD, 0);
    lv_obj_set_style_arc_color(sp, C_RED, LV_PART_INDICATOR);

    lv_obj_t * t = label(c, text, M.body, C_TEXT2);
    lv_obj_set_flex_grow(t, 1);
    lv_obj_set_width(t, 1);
    lv_label_set_long_mode(t, LV_LABEL_LONG_MODE_WRAP);

    msg_enter = NULL;
    msg_esc = on_esc;
    show(scr, key_sink(c, msg_key));
}

#define MAX_ROWS 32

static struct {
    items_t * items;
    int * shown;
    int nshown;
    int sel, top;
    int nrows;
    lv_obj_t * rows[MAX_ROWS];
    lv_obj_t * row_text[MAX_ROWS];
    lv_obj_t * row_detail[MAX_ROWS];
    lv_obj_t * filter;
    lv_obj_t * list;
    lv_obj_t * empty;
    lv_obj_t * count;
    void (*on_pick)(item_t * it);
    void (*on_back)(void);
} P;

static int is_special(const item_t * it)
{
    return it->key[0] == SPECIAL[0];
}

static void picker_draw(void)
{
    if(P.sel >= P.nshown) P.sel = P.nshown - 1;
    if(P.sel < 0) P.sel = 0;
    if(P.sel < P.top) P.top = P.sel;
    if(P.sel >= P.top + P.nrows) P.top = P.sel - P.nrows + 1;
    if(P.top > P.nshown - P.nrows) P.top = P.nshown - P.nrows;
    if(P.top < 0) P.top = 0;

    for(int r = 0; r < P.nrows; r++) {
        int i = P.top + r;
        if(i >= P.nshown) {
            lv_obj_set_hidden(P.rows[r], true);
            continue;
        }
        item_t * it = &P.items->v[P.shown[i]];
        lv_obj_set_hidden(P.rows[r], false);
        if(it->flag)
            lv_label_set_text_fmt(P.row_text[r], LV_SYMBOL_OK " %s", it->text);
        else
            lv_label_set_text(P.row_text[r], it->text);

        if(it->extra[0])
            lv_label_set_text_fmt(P.row_detail[r], "%s " LV_SYMBOL_EYE_CLOSE, it->detail);
        else
            lv_label_set_text(P.row_detail[r], it->detail);

        lv_obj_set_style_text_color(P.row_text[r], is_special(it) ? C_CYAN : C_WHITE, 0);
        if(i == P.sel) lv_obj_add_state(P.rows[r], LV_STATE_CHECKED);
        else lv_obj_remove_state(P.rows[r], LV_STATE_CHECKED);
    }
    if(P.nshown) lv_obj_set_hidden(P.empty, true);
    else lv_obj_set_hidden(P.empty, false);

    if(P.count) {
        int data = 0, pos = 0;
        for(int i = 0; i < P.nshown; i++)
            if(!is_special(&P.items->v[P.shown[i]])) {
                data++;
                if(i <= P.sel)
                    pos++;
            }
        if(data > P.nrows)
            lv_label_set_text_fmt(P.count, "%d/%d", pos, data);
        else
            lv_label_set_text(P.count, "");
    }
}

static void picker_filter(void)
{
    char q[128];
    snprintf(q, sizeof(q), "%s", P.filter ? lv_textarea_get_text(P.filter) : "");
    for(char * p = q; *p; p++)
        *p = (char)tolower((unsigned char)*p);

    int keep = (P.nshown > 0 && P.sel < P.nshown) ? P.shown[P.sel] : -1;
    P.nshown = 0;
    for(int pass = 0; pass < 2; pass++)
        for(int i = 0; i < P.items->n; i++) {
            item_t * it = &P.items->v[i];
            if(is_special(it) != pass)
                continue;
            int ok = 1;
            if(!pass && q[0]) {
                char words[128];
                snprintf(words, sizeof(words), "%s", q);
                for(char * save = NULL, * w = strtok_r(words, " ", &save); w && ok; w = strtok_r(NULL, " ", &save))
                    ok = strstr(it->search, w) != NULL;
            }
            if(ok)
                P.shown[P.nshown++] = i;
        }
    P.sel = 0;
    if(!q[0])
        for(int i = 0; i < P.nshown; i++)
            if(P.shown[i] == keep) {
                P.sel = i;
                break;
            }
    P.top = P.sel - P.nrows / 2;
    picker_draw();
}

static void filter_changed(lv_event_t * e)
{
    (void)e;
    picker_filter();
}

static int picker_key(uint32_t key)
{
    switch(key) {
        case LV_KEY_UP:    P.sel = P.sel > 0 ? P.sel - 1 : P.nshown - 1; picker_draw(); return 1;
        case LV_KEY_DOWN:  P.sel = P.sel < P.nshown - 1 ? P.sel + 1 : 0; picker_draw(); return 1;
        case TTY_KEY_PGUP: P.sel -= P.nrows; if(P.sel < 0) P.sel = 0; picker_draw(); return 1;
        case TTY_KEY_PGDN: P.sel += P.nrows; if(P.sel >= P.nshown) P.sel = P.nshown - 1; picker_draw(); return 1;
        case LV_KEY_HOME:  if(P.filter) return 0; P.sel = 0; picker_draw(); return 1;
        case LV_KEY_END:   if(P.filter) return 0; P.sel = P.nshown - 1; picker_draw(); return 1;
        case LV_KEY_ENTER:
            if(P.nshown && P.on_pick)
                P.on_pick(&P.items->v[P.shown[P.sel]]);
            return 1;
        case LV_KEY_ESC:
            if(P.filter && lv_textarea_get_text(P.filter)[0]) {
                lv_textarea_set_text(P.filter, "");
                return 1;
            }
            if(P.on_back)
                P.on_back();
            return 1;
        default:
            return 0;
    }
}

static void picker_screen(const char * header, const char * title, items_t * items, const char * select_key,
                          int filterable, void (*on_pick)(item_t *), void (*on_back)(void))
{
    const char * footer;
    if(M.small)
        footer = filterable ? "type to filter  ENTER pick  ESC back" : "ENTER  pick     ESC  back";
    else
        footer = filterable ? "type to filter     " LV_SYMBOL_UP " " LV_SYMBOL_DOWN "  move     ENTER  pick     ESC  back"
                            : LV_SYMBOL_UP " " LV_SYMBOL_DOWN "  move     ENTER  pick     ESC  back";
    lv_obj_t * scr;
    lv_obj_t * c = new_screen(header, footer, &scr);

    free(P.shown);
    memset(&P, 0, sizeof(P));
    P.items = items;
    P.on_pick = on_pick;
    P.on_back = on_back;
    P.count = hdr_count;
    P.shown = calloc((size_t)(items->n ? items->n : 1), sizeof(int));

    if(title && !M.small)
        label(c, title, M.title, C_WHITE);

    if(filterable) {
        P.filter = text_field(c, "Type to search", 40, picker_key);
        lv_obj_add_event_cb(P.filter, filter_changed, LV_EVENT_VALUE_CHANGED, NULL);
    }

    P.list = lv_obj_create(c);
    plain(P.list);
    lv_obj_set_width(P.list, LV_PCT(100));
    lv_obj_set_flex_grow(P.list, 1);
    lv_obj_set_flex_flow(P.list, LV_FLEX_FLOW_COLUMN);

    lv_obj_update_layout(scr);
    int vpad = M.gap / 2 + 1;
    int row_h = lv_font_get_line_height(M.body) + 2 * vpad;
    int list_h = lv_obj_get_content_height(P.list);
    P.nrows = list_h / row_h;
    if(P.nrows < 1) P.nrows = 1;
    if(P.nrows > MAX_ROWS) P.nrows = MAX_ROWS;

    for(int r = 0; r < P.nrows; r++) {
        lv_obj_t * row = lv_obj_create(P.list);
        plain(row);
        lv_obj_set_size(row, LV_PCT(100), row_h);
        lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_hor(row, M.gap * 2, 0);
        lv_obj_set_style_pad_column(row, M.gap * 2, 0);
        lv_obj_set_style_radius(row, M.radius / 2, 0);
        lv_obj_set_style_bg_color(row, C_RED, LV_STATE_CHECKED);
        lv_obj_set_style_bg_opa(row, LV_OPA_COVER, LV_STATE_CHECKED);

        lv_obj_t * t = label(row, "", M.body, C_WHITE);
        lv_obj_set_width(t, 1);
        lv_obj_set_height(t, lv_font_get_line_height(M.body));
        lv_obj_set_flex_grow(t, 1);
        lv_label_set_long_mode(t, LV_LABEL_LONG_MODE_DOTS);

        const lv_font_t * df = M.small ? M.hint : M.body;
        lv_obj_t * d = label(row, "", df, C_MUTED);
        lv_obj_set_height(d, lv_font_get_line_height(df));
        lv_obj_set_style_max_width(d, LV_PCT(40), 0);
        lv_label_set_long_mode(d, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_style_text_color(d, C_TEXT2, LV_STATE_CHECKED);

        P.rows[r] = row;
        P.row_text[r] = t;
        P.row_detail[r] = d;
    }
    P.empty = label(P.list, "No matches", M.body, C_MUTED);
    lv_obj_set_ignore_layout(P.empty, true);
    lv_obj_align(P.empty, LV_ALIGN_TOP_LEFT, M.gap * 2, vpad);

    picker_filter();
    if(select_key)
        for(int i = 0; i < P.nshown; i++)
            if(!strcmp(P.items->v[P.shown[i]].key, select_key)) {
                P.sel = i;
                P.top = i - P.nrows / 2;
                break;
            }
    picker_draw();

    show(scr, P.filter ? P.filter : key_sink(P.list, picker_key));
}

static int welcome_key(uint32_t key)
{
    if(key == LV_KEY_ENTER) {
        go(S_USER, +1);
        return 1;
    }
    return 0;
}

static void screen_welcome(void)
{
    lv_obj_t * scr;
    lv_obj_t * c = new_screen(NULL, NULL, &scr);
    int landscape = M.w >= M.h;
    lv_obj_set_flex_flow(c, landscape ? LV_FLEX_FLOW_ROW : LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(c, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(c, M.pad, 0);
    lv_obj_set_style_pad_row(c, M.pad, 0);

    int in_w = M.w - 2 * (M.pad + M.border);
    int in_h = M.h - 2 * (M.pad + M.border);

    if(!landscape)
        logo_box(c, in_w, in_h * 2 / 5);

    lv_obj_t * text = column(c);
    lv_obj_set_flex_grow(text, 1);
    if(landscape) {
        lv_obj_set_width(text, 1);
        lv_obj_set_height(text, LV_PCT(100));
    }
    else
        lv_obj_set_width(text, LV_PCT(100));

    lv_obj_t * mid = column(text);
    lv_obj_set_width(mid, LV_PCT(100));
    lv_obj_set_flex_grow(mid, 1);
    lv_obj_set_flex_align(mid, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);

    label(mid, "Welcome", M.title, C_WHITE);
    char sub[160];
    snprintf(sub, sizeof(sub), "Let's set up your\n%s.", CFG->name);
    para(mid, sub, M.body, C_TEXT2);
    lv_obj_t * start = button(mid, "Start  " LV_SYMBOL_RIGHT, welcome_key);

    label(text, DRY_RUN ? "ENTER  start   (dry run)" : "ENTER  start", M.hint, DRY_RUN ? C_CYAN : C_MUTED);

    if(landscape) {
        int bw = in_h * 4 / 5;
        if(bw > in_w * 2 / 5)
            bw = in_w * 2 / 5;
        logo_box(c, bw, in_h);
    }

    show(scr, start);
}

static lv_obj_t * user_ta, * user_err;

static const char * check_username(const char * u)
{
    size_t n = strlen(u);
    if(n == 0)
        return "Username can't be empty.";
    if(n > 32)
        return "32 characters at most.";
    if(u[0] < 'a' || u[0] > 'z')
        return "Start with a lowercase letter.";
    for(size_t i = 1; i < n; i++) {
        char c = u[i];
        if(!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_'))
            return "Only a-z, 0-9, - and _.";
    }
    if(getpwnam(u))
        return "That user already exists.";
    if(getgrnam(u))
        return "That's taken by a system group.";
    return NULL;
}

static int user_key(uint32_t key)
{
    if(key == LV_KEY_ENTER) {
        const char * u = lv_textarea_get_text(user_ta);
        const char * err = check_username(u);
        if(err) {
            lv_label_set_text(user_err, err);
            return 1;
        }
        snprintf(A.username, sizeof(A.username), "%s", u);
        step_leave(S_USER, +1);
        return 1;
    }
    if(key == LV_KEY_ESC) {
        snprintf(A.username, sizeof(A.username), "%s", lv_textarea_get_text(user_ta));
        step_leave(S_USER, -1);
        return 1;
    }
    lv_label_set_text(user_err, "");
    return 0;
}

static void screen_user(void)
{
    lv_obj_t * scr;
    lv_obj_t * c = new_screen(step_header(S_USER), "ENTER  next     ESC  back", &scr);
    lv_obj_set_flex_align(c, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);

    label(c, "Pick a username", M.title, C_WHITE);
    user_ta = text_field(c, "e.g. rex", 32, user_key);
    lv_textarea_set_accepted_chars(user_ta, "abcdefghijklmnopqrstuvwxyz0123456789-_");
    lv_textarea_set_text(user_ta, A.username);
    user_err = label(c, "", M.hint, C_RED);
    label(c, "lowercase a-z, 0-9, - and _", M.hint, C_MUTED);

    show(scr, user_ta);
}

static lv_obj_t * pass_ta, * pass2_ta, * pass_err;

static void pass_leave(int dir)
{
    wipe_field(pass_ta);
    wipe_field(pass2_ta);
    step_leave(S_PASS, dir);
}

static int pass_key(uint32_t key)
{
    lv_obj_t * focused = lv_group_get_focused(G);
    if(key == LV_KEY_ENTER) {
        const char * p1 = lv_textarea_get_text(pass_ta);
        const char * p2 = lv_textarea_get_text(pass2_ta);
        if(!p1[0]) {
            lv_label_set_text(pass_err, "Password can't be empty.");
            lv_group_focus_obj(pass_ta);
            return 1;
        }
        if(focused == pass_ta && !p2[0]) {
            lv_group_focus_obj(pass2_ta);
            return 1;
        }
        if(strcmp(p1, p2)) {
            lv_label_set_text(pass_err, "Passwords don't match.");
            wipe_field(pass2_ta);
            lv_group_focus_obj(pass2_ta);
            return 1;
        }
        snprintf(A.password, sizeof(A.password), "%s", p1);
        pass_leave(+1);
        return 1;
    }
    if(key == LV_KEY_ESC) {
        pass_leave(-1);
        return 1;
    }
    if(key == LV_KEY_UP && focused == pass2_ta) {
        lv_group_focus_obj(pass_ta);
        return 1;
    }
    if(key == LV_KEY_DOWN && focused == pass_ta) {
        lv_group_focus_obj(pass2_ta);
        return 1;
    }
    lv_label_set_text(pass_err, "");
    return 0;
}

static void screen_pass(void)
{
    lv_obj_t * scr;
    lv_obj_t * c = new_screen(step_header(S_PASS),
                              M.small ? "ENTER next  TAB switch  ESC back" : "ENTER  next     TAB  switch field     ESC  back",
                              &scr);
    lv_obj_set_flex_align(c, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);

    if(!M.small) {
        char t[80];
        snprintf(t, sizeof(t), "Password for %s", A.username);
        label(c, t, M.title, C_WHITE);
    }
    pass_ta = secret_field(c, "Password", (int)sizeof(A.password) - 1, pass_key);
    pass2_ta = secret_field(c, "Type it again", (int)sizeof(A.password) - 1, pass_key);
    if(A.password[0]) {
        lv_textarea_set_text(pass_ta, A.password);
        lv_textarea_set_text(pass2_ta, A.password);
    }
    pass_err = label(c, "", M.hint, C_RED);

    lv_obj_t * objs[2] = { pass_ta, pass2_ta };
    show_group(scr, objs, 2, pass_ta);
}

static void country_pick(item_t * it)
{
    if(strcmp(A.country, it->key)) {
        snprintf(A.country, sizeof(A.country), "%s", it->key);
        A.timezone[0] = 0;
        A.wifi[0] = 0;
    }
    step_leave(S_COUNTRY, +1);
}

static void country_back(void)
{
    step_leave(S_COUNTRY, -1);
}

static void screen_country(void)
{
    if(countries.n == 0 && data_countries(&countries) <= 0) {
        fprintf(stderr, "firstboot-wizard: %s/iso3166.tab missing, skipping the country\n", zoneinfo_dir());
        A.country[0] = 0;
        step_leave(S_COUNTRY, +1);
        return;
    }
    picker_screen(step_header(S_COUNTRY), "Country", &countries, A.country[0] ? A.country : NULL, 1,
                  country_pick, country_back);
}

#define KEY_ALL_ZONES SPECIAL "all"

static void load_zones(int all)
{
    if(all && zones_all)
        return;
    if(!all && !zones_all && zones.n && !strcmp(zones_country, A.country))
        return;
    items_free(&zones);
    zones_all = all;
    snprintf(zones_country, sizeof(zones_country), "%s", all ? "" : A.country);
    if(all)
        data_all_zones(&zones);
    else {
        data_zones_for_country(&zones, A.country);
        if(zones.n > 1)
            items_add(&zones, KEY_ALL_ZONES, "Other timezone...", "");
    }
}

static void tz_pick(item_t * it)
{
    if(!strcmp(it->key, KEY_ALL_ZONES)) {
        load_zones(1);
        screen_tz(0);
        return;
    }
    snprintf(A.timezone, sizeof(A.timezone), "%s", it->key);
    step_leave(S_TZ, +1);
}

static void tz_back(void)
{
    if(zones_all && A.country[0]) {
        load_zones(0);
        if(zones.n > 1) {
            screen_tz(0);
            return;
        }
    }
    step_leave(S_TZ, -1);
}

static void screen_tz(int dir)
{
    if(dir != 0) {
        int in_country = 0;
        load_zones(!A.country[0]);
        for(int i = 0; i < zones.n && A.timezone[0]; i++)
            in_country |= !strcmp(zones.v[i].key, A.timezone);
        if(A.timezone[0] && !in_country)
            load_zones(1);
    }
    if(!zones_all && zones.n == 1) {
        snprintf(A.timezone, sizeof(A.timezone), "%s", zones.v[0].key);
        step_leave(S_TZ, dir < 0 ? -1 : +1);
        return;
    }
    if(!zones_all && zones.n == 0)
        load_zones(1);
    if(zones.n <= 1 && zones_all) {
        fprintf(stderr, "firstboot-wizard: no timezone tables in %s, skipping the timezone\n", zoneinfo_dir());
        step_leave(S_TZ, dir < 0 ? -1 : +1);
        return;
    }
    const char * sel = A.timezone[0] ? A.timezone : zones.v[0].key;
    picker_screen(step_header(S_TZ), "Timezone", &zones, sel, zones_all || zones.n > 8, tz_pick, tz_back);
}

#define KEY_SKIP    SPECIAL "skip"
#define KEY_HIDDEN  SPECIAL "hidden"
#define KEY_RESCAN  SPECIAL "rescan"

static char * helper_argv[3];
static char wifi_ssid[256];
static int wifi_hidden;
static char wifi_sec[64];
static char job_err[256];

static void wifi_list(void);
static void wifi_scan(void);
static void wifi_password(void);

static void run_helper(const char * cmd, const char * input, job_line_cb on_line, job_done_cb on_done)
{
    helper_argv[0] = (char *)CFG->helper;
    helper_argv[1] = (char *)cmd;
    helper_argv[2] = NULL;
    job_err[0] = 0;
    if(job_start(helper_argv, input, on_line, on_done, NULL) < 0) {
        snprintf(job_err, sizeof(job_err), "couldn't start %.200s", CFG->helper);
        on_done(-1, NULL);
    }
}

static void err_line(const char * line, void * u)
{
    (void)u;
    if(!strncmp(line, "ERROR ", 6))
        snprintf(job_err, sizeof(job_err), "%s", line + 6);
}

static void wifi_back(void)
{
    job_cancel();
    step_leave(S_WIFI, -1);
}

static void wifi_skip(void)
{
    job_cancel();
    A.wifi[0] = 0;
    step_leave(S_WIFI, +1);
}

static void scan_line(const char * line, void * u)
{
    (void)u;
    if(!strncmp(line, "ERROR ", 6))
        snprintf(job_err, sizeof(job_err), "%s", line + 6);
    else
        wifi_add_line(&nets, line);
}

static void scan_done(int status, void * u)
{
    (void)u;
    if(status == 3) {
        screen_message(step_header(S_WIFI), "No Wi-Fi", C_WHITE,
                       "No Wi-Fi adapter found (or NetworkManager isn't installed).",
                       "ENTER  continue     ESC  back", wifi_skip, wifi_back);
        return;
    }
    if(status != 0 && nets.n == 0) {
        char body[300];
        snprintf(body, sizeof(body), "The scan failed%s%s", job_err[0] ? ": " : ".", job_err);
        screen_message(step_header(S_WIFI), "Wi-Fi", C_WHITE, body,
                       "ENTER  scan again     ESC  skip", wifi_scan, wifi_skip);
        return;
    }
    wifi_sort(&nets);
    wifi_list();
}

static void wifi_scan(void)
{
    items_free(&nets);
    screen_busy(step_header(S_WIFI), "Looking for networks...", wifi_back);
    run_helper("wifi-scan", NULL, scan_line, scan_done);
}

static void country_done(int status, void * u)
{
    (void)u;
    if(status != 0) {
        char body[300];
        snprintf(body, sizeof(body), "Couldn't set the Wi-Fi country to %s%s%s", A.country, job_err[0] ? ": " : ".",
                 job_err);
        screen_message(step_header(S_WIFI), "Wi-Fi", C_WHITE, body,
                       "ENTER  skip Wi-Fi     ESC  back", wifi_skip, wifi_back);
        return;
    }
    snprintf(A.wifi_country_set, sizeof(A.wifi_country_set), "%s", A.country);
    wifi_scan();
}

static void screen_wifi(int dir)
{
    if(!A.country[0]) {
        A.wifi[0] = 0;
        step_leave(S_WIFI, dir < 0 ? -1 : +1);
        return;
    }
    if(strcmp(A.wifi_country_set, A.country)) {
        screen_busy(step_header(S_WIFI), "Turning on Wi-Fi...", wifi_back);
        char in[8];
        snprintf(in, sizeof(in), "%s\n", A.country);
        run_helper("wifi-country", in, err_line, country_done);
        return;
    }
    if(nets.n == 0 || dir > 0)
        wifi_scan();
    else
        wifi_list();
}

static void connect_done(int status, void * u)
{
    (void)u;
    if(status == 0) {
        snprintf(A.wifi, sizeof(A.wifi), "%s", wifi_ssid);
        for(int i = 0; i < nets.n; i++)
            nets.v[i].flag = !strcmp(nets.v[i].key, wifi_ssid);
        step_leave(S_WIFI, +1);
        return;
    }
    char body[400], shown[256];
    text_fold(wifi_ssid, shown, sizeof(shown));
    snprintf(body, sizeof(body), "Couldn't join %.120s%s%.250s", shown, job_err[0] ? ": " : ".", job_err);
    screen_message(step_header(S_WIFI), "Not connected", C_RED, body, "ENTER  try again     ESC  networks",
                   (wifi_sec[0] || wifi_hidden) ? wifi_password : wifi_list, wifi_list);
}

static void wifi_connect(const char * password)
{
    char shown[256], text[300];
    text_fold(wifi_ssid, shown, sizeof(shown));
    snprintf(text, sizeof(text), "Joining %s...", shown);
    screen_busy(step_header(S_WIFI), text, NULL);

    size_t n = strlen(wifi_ssid) + strlen(password) + 8;
    char * in = malloc(n);
    if(!in) {
        connect_done(-1, NULL);
        return;
    }
    snprintf(in, n, "%s\n%s\n%d\n", wifi_ssid, password, wifi_hidden);
    run_helper("wifi-connect", in, err_line, connect_done);
    explicit_bzero(in, n);
    free(in);
}

static void wifi_pick(item_t * it)
{
    if(!strcmp(it->key, KEY_SKIP)) {
        wifi_skip();
        return;
    }
    if(!strcmp(it->key, KEY_RESCAN)) {
        wifi_scan();
        return;
    }
    wifi_hidden = !strcmp(it->key, KEY_HIDDEN);
    if(wifi_hidden) {
        wifi_ssid[0] = 0;
        wifi_sec[0] = 0;
        wifi_password();
        return;
    }
    snprintf(wifi_ssid, sizeof(wifi_ssid), "%s", it->key);
    snprintf(wifi_sec, sizeof(wifi_sec), "%s", it->extra);
    if(it->flag) {
        snprintf(A.wifi, sizeof(A.wifi), "%s", wifi_ssid);
        step_leave(S_WIFI, +1);
        return;
    }
    if(wifi_sec[0])
        wifi_password();
    else
        wifi_connect("");
}

static void wifi_list(void)
{
    int have_special = 0;
    for(int i = 0; i < nets.n; i++)
        have_special |= is_special(&nets.v[i]);
    if(!have_special) {
        items_add(&nets, KEY_RESCAN, "Scan again", "");
        items_add(&nets, KEY_HIDDEN, "Hidden network...", "");
        items_add(&nets, KEY_SKIP, "Skip Wi-Fi", "");
    }
    const char * sel = A.wifi[0] ? A.wifi : (!is_special(&nets.v[0]) ? nets.v[0].key : KEY_SKIP);
    picker_screen(step_header(S_WIFI), "Wi-Fi", &nets, sel, 0, wifi_pick, wifi_back);
}

static lv_obj_t * wp_ssid, * wp_pass, * wp_err;

static int wp_key(uint32_t key)
{
    lv_obj_t * focused = lv_group_get_focused(G);
    if(key == LV_KEY_ENTER) {
        if(wp_ssid) {
            const char * s = lv_textarea_get_text(wp_ssid);
            if(!s[0]) {
                lv_label_set_text(wp_err, "Type the network name.");
                lv_group_focus_obj(wp_ssid);
                return 1;
            }
            snprintf(wifi_ssid, sizeof(wifi_ssid), "%s", s);
            if(focused == wp_ssid) {
                lv_group_focus_obj(wp_pass);
                return 1;
            }
        }
        const char * p = lv_textarea_get_text(wp_pass);
        size_t n = strlen(p);
        if(!wifi_hidden && !n) {
            lv_label_set_text(wp_err, "Type the Wi-Fi password.");
            return 1;
        }
        int wpa = strstr(wifi_sec, "WPA") || strstr(wifi_sec, "SAE");
        if((wpa || (wifi_hidden && n)) && (n < 8 || n > 64)) {
            lv_label_set_text(wp_err, "Wi-Fi passwords are 8 to 63 characters.");
            return 1;
        }
        char pass[80];
        snprintf(pass, sizeof(pass), "%s", p);
        wipe_field(wp_pass);
        wifi_connect(pass);
        explicit_bzero(pass, sizeof(pass));
        return 1;
    }
    if(key == LV_KEY_ESC) {
        wipe_field(wp_pass);
        wifi_list();
        return 1;
    }
    if(wp_ssid && key == LV_KEY_UP && focused == wp_pass) {
        lv_group_focus_obj(wp_ssid);
        return 1;
    }
    if(wp_ssid && key == LV_KEY_DOWN && focused == wp_ssid) {
        lv_group_focus_obj(wp_pass);
        return 1;
    }
    lv_label_set_text(wp_err, "");
    return 0;
}

static void wifi_password(void)
{
    lv_obj_t * scr;
    lv_obj_t * c = new_screen(step_header(S_WIFI), "ENTER  connect     ESC  networks", &scr);
    lv_obj_set_flex_align(c, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);

    wp_ssid = NULL;
    if(wifi_hidden) {
        if(!M.small)
            label(c, "Hidden network", M.title, C_WHITE);
        wp_ssid = text_field(c, "Network name (SSID)", 32, wp_key);
        lv_textarea_set_text(wp_ssid, wifi_ssid);
    }
    else {
        char shown[256];
        text_fold(wifi_ssid, shown, sizeof(shown));
        lv_obj_t * t = label(c, shown, M.small ? M.body : M.title, C_WHITE);
        lv_obj_set_width(t, LV_PCT(100));
        lv_label_set_long_mode(t, LV_LABEL_LONG_MODE_DOTS);
    }
    wp_pass = secret_field(c, wifi_hidden ? "Password (empty if open)" : "Wi-Fi password", 64, wp_key);
    wp_err = label(c, "", M.hint, C_RED);

    lv_obj_t * objs[2] = { wp_ssid ? wp_ssid : wp_pass, wp_pass };
    show_group(scr, objs, wp_ssid ? 2 : 1, (wp_ssid && !wifi_ssid[0]) ? wp_ssid : wp_pass);
}

static void login_pick(item_t * it)
{
    A.autologin = !strcmp(it->key, "yes");
    step_leave(S_LOGIN, +1);
}

static void login_back(void)
{
    step_leave(S_LOGIN, -1);
}

static void screen_login(void)
{
    if(yesno.n == 0) {
        items_add(&yesno, "yes", "Log in automatically", "");
        items_add(&yesno, "no", "Ask for the password", "");
    }
    picker_screen(step_header(S_LOGIN), "Login", &yesno, A.autologin ? "yes" : "no", 0, login_pick, login_back);
}

static items_t sshopts;

static void ssh_pick(item_t * it)
{
    A.ssh = !strcmp(it->key, "yes");
    step_leave(S_SSH, +1);
}

static void ssh_back(void)
{
    step_leave(S_SSH, -1);
}

static void screen_ssh(void)
{
    if(sshopts.n == 0) {
        items_add(&sshopts, "no", "Keep SSH off", "");
        items_add(&sshopts, "yes", "Turn on SSH", "");
    }
    picker_screen(step_header(S_SSH), "SSH", &sshopts, A.ssh ? "yes" : "no", 0, ssh_pick, ssh_back);
}

static int confirm_key(uint32_t key)
{
    if(key == LV_KEY_ENTER) {
        step_leave(S_CONFIRM, +1);
        return 1;
    }
    if(key == LV_KEY_ESC) {
        step_leave(S_CONFIRM, -1);
        return 1;
    }
    return 0;
}

static void summary_row(lv_obj_t * grid, const char * k, const char * v)
{
    lv_obj_t * row = lv_obj_create(grid);
    plain(row);
    lv_obj_set_size(row, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(row, M.pad, 0);
    lv_obj_t * kl = label(row, k, M.body, C_MUTED);
    lv_obj_set_width(kl, lv_font_get_line_height(M.body) * 5);
    lv_obj_t * vl = label(row, v, M.body, C_WHITE);
    lv_obj_set_flex_grow(vl, 1);
    lv_obj_set_width(vl, 1);
    lv_label_set_long_mode(vl, LV_LABEL_LONG_MODE_DOTS);
}

static void screen_confirm(void)
{
    lv_obj_t * scr;
    lv_obj_t * c = new_screen(step_header(S_CONFIRM), "ENTER  set up     ESC  back", &scr);
    lv_obj_set_flex_align(c, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    if(!M.small)
        label(c, "Ready to set up", M.title, C_WHITE);

    lv_obj_t * grid = column(c);
    lv_obj_set_size(grid, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_style_pad_row(grid, M.small ? 0 : M.gap, 0);

    summary_row(grid, "User", A.username);
    if(step_on(S_COUNTRY) || A.country[0]) {
        char v[96];
        if(A.country[0])
            snprintf(v, sizeof(v), "%s", countries.n ? data_country_name(&countries, A.country) : A.country);
        else
            snprintf(v, sizeof(v), "not set");
        summary_row(grid, "Country", v[0] ? v : A.country);
    }
    if(step_on(S_TZ)) {
        char v[80];
        snprintf(v, sizeof(v), "%s", A.timezone[0] ? A.timezone : "unchanged");
        for(char * p = v; *p; p++)
            if(*p == '_')
                *p = ' ';
        summary_row(grid, "Timezone", v);
    }
    if(step_on(S_WIFI)) {
        char v[256];
        if(A.wifi[0])
            text_fold(A.wifi, v, sizeof(v));
        else
            snprintf(v, sizeof(v), "not set up");
        summary_row(grid, "Wi-Fi", v);
    }
    if(step_on(S_LOGIN))
        summary_row(grid, "Login", A.autologin ? "automatic" : "password");
    if(step_on(S_SSH))
        summary_row(grid, "SSH", A.ssh ? "on" : "off");

    lv_obj_t * focus = M.small ? key_sink(c, confirm_key) : button(c, LV_SYMBOL_OK "  Set up", confirm_key);
    show(scr, focus);
}

static lv_obj_t * ap_bar, * ap_text, * done_label;
static lv_timer_t * countdown_timer;
static int countdown;

static void apply_line(const char * line, void * u)
{
    (void)u;
    int i, n, off = 0;
    if(sscanf(line, "STEP %d %d %n", &i, &n, &off) >= 2 && off > 0 && n > 0) {
        lv_bar_set_range(ap_bar, 0, n);
        lv_bar_set_value(ap_bar, i - 1, LV_ANIM_ON);
        lv_label_set_text(ap_text, line + off);
    }
    else if(!strncmp(line, "ERROR ", 6))
        snprintf(job_err, sizeof(job_err), "%s", line + 6);
}

static void finish(void)
{
    if(countdown_timer) {
        lv_timer_delete(countdown_timer);
        countdown_timer = NULL;
    }
    want_reboot = CFG->reboot && !DRY_RUN;
    done = 1;
}

static void countdown_cb(lv_timer_t * t)
{
    (void)t;
    if(--countdown <= 0) {
        finish();
        return;
    }
    lv_label_set_text_fmt(done_label, "Restarting in %d...", countdown);
}

static int done_key(uint32_t key)
{
    if(key == LV_KEY_ENTER) {
        finish();
        return 1;
    }
    return 0;
}

static void screen_done(void)
{
    lv_obj_t * scr;
    int reboot = CFG->reboot && !DRY_RUN;
    lv_obj_t * c = new_screen(NULL, reboot ? "ENTER  restart now" : "ENTER  finish", &scr);
    lv_obj_set_flex_align(c, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    label(c, LV_SYMBOL_OK "  All set", M.title, C_GREEN);
    char t[120];
    if(DRY_RUN)
        snprintf(t, sizeof(t), "Dry run: nothing was changed.");
    else
        snprintf(t, sizeof(t), "Welcome aboard, %s.", A.username);
    para(c, t, M.body, C_TEXT2);
    done_label = label(c, reboot ? "Restarting in 5..." : "", M.body, C_MUTED);
    if(reboot) {
        countdown = 5;
        countdown_timer = lv_timer_create(countdown_cb, 1000, NULL);
    }
    show(scr, key_sink(c, done_key));
}

static void apply_back(void)
{
    go(S_CONFIRM, -1);
}

static void apply_done(int status, void * u)
{
    (void)u;
    if(status == 0) {
        explicit_bzero(A.password, sizeof(A.password));
        screen_done();
        return;
    }
    char body[400];
    snprintf(body, sizeof(body), "%s\nDetails: journalctl -u firstboot-wizard",
             job_err[0] ? job_err : "The setup script failed.");
    screen_message("SETUP", "Setup failed", C_RED, body, "ENTER  try again     ESC  back", screen_apply, apply_back);
}

static void screen_apply(void)
{
    lv_obj_t * scr;
    lv_obj_t * c = new_screen("SETUP", NULL, &scr);
    lv_obj_set_flex_align(c, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_row(c, M.pad, 0);
    label(c, "Setting up...", M.title, C_WHITE);

    ap_bar = lv_bar_create(c);
    lv_obj_set_size(ap_bar, LV_PCT(100), M.pad + M.gap);
    lv_obj_set_style_bg_color(ap_bar, C_FIELD, 0);
    lv_obj_set_style_bg_opa(ap_bar, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(ap_bar, M.radius / 2, 0);
    lv_obj_set_style_bg_color(ap_bar, C_RED, LV_PART_INDICATOR);
    lv_obj_set_style_radius(ap_bar, M.radius / 2, LV_PART_INDICATOR);
    lv_bar_set_range(ap_bar, 0, 1);
    lv_bar_set_value(ap_bar, 0, LV_ANIM_OFF);
    ap_text = label(c, "Starting...", M.body, C_TEXT2);

    show(scr, NULL);

    char in[1024];
    snprintf(in, sizeof(in),
             "USERNAME=%s\nPASSWORD=%s\nCOUNTRY=%s\nTIMEZONE=%s\nAUTOLOGIN=%s\nLOGIN_STEP=%d\nSSH=%s\nSSH_STEP=%d\n",
             A.username, A.password, A.country, A.timezone, A.autologin ? "yes" : "no", step_on(S_LOGIN) ? 1 : 0,
             A.ssh ? "yes" : "no", step_on(S_SSH) ? 1 : 0);
    run_helper("apply", in, apply_line, apply_done);
    explicit_bzero(in, sizeof(in));
}

void ui_start(lv_display_t * disp, lv_group_t * group, const config_t * cfg, int dry_run)
{
    G = group;
    CFG = cfg;
    DRY_RUN = dry_run;
    metrics_init(disp);

    memset(&A, 0, sizeof(A));
    A.autologin = cfg->autologin;
    snprintf(A.country, sizeof(A.country), "%s", cfg->country);

    lv_theme_t * th = lv_theme_default_init(disp, C_RED, C_CYAN, true, M.body);
    lv_display_set_theme(disp, th);

    screen_welcome();
}

int ui_done(void)
{
    return done;
}

int ui_wants_reboot(void)
{
    return want_reboot;
}

void ui_print_answers(FILE * f)
{
    fprintf(f, "USERNAME=%s\n", A.username);
    fprintf(f, "COUNTRY=%s\n", A.country);
    fprintf(f, "TIMEZONE=%s\n", A.timezone);
    fprintf(f, "WIFI=%s\n", A.wifi);
    fprintf(f, "AUTOLOGIN=%s\n", A.autologin ? "yes" : "no");
    fprintf(f, "SSH=%s\n", A.ssh ? "yes" : "no");
}

void ui_shutdown(void)
{
    job_cancel();
    explicit_bzero(A.password, sizeof(A.password));
}
