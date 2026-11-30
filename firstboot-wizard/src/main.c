#define _GNU_SOURCE
#include "lvgl.h"
#include "config.h"
#include "input_tty.h"
#include "ui.h"

#include <errno.h>
#include <fcntl.h>
#include <linux/kd.h>
#include <linux/vt.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

#ifndef VERSION
#define VERSION "dev"
#endif

static volatile sig_atomic_t stop_sig;
static volatile sig_atomic_t shot_req;
static int console_fd = -1;
static int saved_out = -1, saved_err = -1;

#define LOG_DEFAULT_PATH "/var/log/firstboot-wizard.log"

static int hl_w, hl_h;
static uint32_t * hl_screen;
static uint8_t * hl_rot;

static void headless_flush(lv_display_t * disp, const lv_area_t * area, uint8_t * px_map)
{
    lv_area_t a = *area;
    lv_display_rotation_t rot = lv_display_get_rotation(disp);
    const uint8_t * src = px_map;
    if(rot != LV_DISPLAY_ROTATION_0) {
        int32_t sw = lv_area_get_width(area), sh = lv_area_get_height(area);
        lv_display_rotate_area(disp, &a);
        uint32_t dst_stride = (uint32_t)lv_area_get_width(&a) * 4;
        lv_draw_rotate(px_map, hl_rot, sw, sh, sw * 4, (int32_t)dst_stride, rot, LV_COLOR_FORMAT_XRGB8888);
        src = hl_rot;
    }
    int32_t w = lv_area_get_width(&a);
    for(int32_t y = a.y1; y <= a.y2; y++)
        memcpy(&hl_screen[y * hl_w + a.x1], src + (size_t)(y - a.y1) * w * 4, (size_t)w * 4);
    lv_display_flush_ready(disp);
}

static lv_display_t * headless_create(int w, int h)
{
    hl_w = w;
    hl_h = h;
    hl_screen = calloc((size_t)w * h, 4);
    hl_rot = malloc((size_t)w * h * 4);
    size_t buf_size = (size_t)w * h * 4 / 4 + (size_t)(w > h ? w : h) * 4;
    void * buf = malloc(buf_size);
    if(!hl_screen || !hl_rot || !buf)
        return NULL;
    lv_display_t * disp = lv_display_create(w, h);
    lv_display_set_color_format(disp, LV_COLOR_FORMAT_XRGB8888);
    lv_display_set_flush_cb(disp, headless_flush);
    lv_display_set_buffers(disp, buf, NULL, (uint32_t)buf_size, LV_DISPLAY_RENDER_MODE_PARTIAL);
    return disp;
}

static int headless_save(const char * path)
{
    FILE * f = fopen(path, "wb");
    if(!f) {
        perror(path);
        return -1;
    }
    fprintf(f, "P6\n%d %d\n255\n", hl_w, hl_h);
    for(int i = 0; i < hl_w * hl_h; i++) {
        uint32_t p = hl_screen[i];
        unsigned char rgb[3] = { (p >> 16) & 0xff, (p >> 8) & 0xff, p & 0xff };
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
    return 0;
}

static void numbered(const char * path, int n, char * out, size_t len)
{
    const char * dot = strrchr(path, '.');
    if(!dot || strchr(dot, '/'))
        dot = path + strlen(path);
    snprintf(out, len, "%.*s-%02d%s", (int)(dot - path), path, n, dot);
}

static uint32_t tick_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)(ts.tv_sec * 1000 + ts.tv_nsec / 1000000);
}

static void on_signal(int sig)
{
    stop_sig = sig;
}

static void on_usr1(int sig)
{
    (void)sig;
    shot_req = 1;
}

static const char * log_start(const char * path, int dry_run)
{
    int fd = open(path, O_WRONLY | O_CREAT | O_APPEND | O_NOFOLLOW | O_CLOEXEC, 0600);
    const char * used = path;
    if(fd < 0) {
        fd = open("/dev/null", O_WRONLY | O_CLOEXEC);
        used = NULL;
        if(fd < 0)
            return NULL;
    }
    fflush(stdout);
    fflush(stderr);
    saved_out = dup(1);
    saved_err = dup(2);
    dup2(fd, 1);
    dup2(fd, 2);
    close(fd);
    setvbuf(stdout, NULL, _IOLBF, 0);
    time_t now = time(NULL);
    char when[64];
    strftime(when, sizeof(when), "%Y-%m-%d %H:%M:%S", localtime(&now));
    fprintf(stderr, "=== firstboot-wizard %s started %s%s\n", VERSION, when, dry_run ? " (dry run)" : "");
    return used;
}

static void log_stop(void)
{
    fflush(stdout);
    fflush(stderr);
    if(saved_out >= 0) {
        dup2(saved_out, 1);
        close(saved_out);
        saved_out = -1;
    }
    if(saved_err >= 0) {
        dup2(saved_err, 2);
        close(saved_err);
        saved_err = -1;
    }
}

static const char * find_console(void)
{
    static char path[32];
    const char * t = isatty(0) ? ttyname(0) : NULL;
    if(t && !strncmp(t, "/dev/tty", 8) && t[8] >= '1' && t[8] <= '9')
        return t;
    int fd = open("/dev/tty0", O_RDONLY | O_NOCTTY | O_CLOEXEC);
    if(fd < 0)
        return t;
    struct vt_stat st;
    int ok = ioctl(fd, VT_GETSTATE, &st) == 0;
    close(fd);
    if(!ok || st.v_active < 1)
        return t;
    snprintf(path, sizeof(path), "/dev/tty%u", (unsigned)st.v_active);
    return path;
}

static void restore(void)
{
    log_stop();
    if(console_fd >= 0) {
        ioctl(console_fd, KDSETMODE, KD_TEXT);
        close(console_fd);
        console_fd = -1;
    }
    tty_input_restore();
}

static void usage(FILE * f)
{
    fprintf(f,
            "usage: firstboot-wizard [options]\n"
            "  --config FILE     settings file (default " CONFIG_DEFAULT_PATH ")\n"
            "  --dry-run         go through every screen but change nothing\n"
            "  --fb DEV          framebuffer (default /dev/fb0)\n"
            "  --rotate DEG      0, 90, 180 or 270, clockwise like fbcon=rotate:N\n"
            "  --name NAME       device name on the welcome screen\n"
            "  --logo FILE.png   welcome-screen logo instead of the Debian swirl\n"
            "  --steps LIST      optional steps: country,timezone,wifi,autologin,ssh (or none)\n"
            "  --helper PATH     script that makes the system changes\n"
            "  --console TTY     VT to switch to graphics mode (default: stdin's VT, else\n"
            "                    the VT in front, e.g. under sudo)\n"
            "  --log FILE        where output goes while the wizard is on screen\n"
            "                    (default " LOG_DEFAULT_PATH ")\n"
            "  --input FILE      read keys from a file or FIFO instead of stdin (tests)\n"
            "  --timeout SEC     quit after SEC seconds (tests)\n"
            "  --headless WxH    draw into memory instead of a framebuffer (previews, tests)\n"
            "  --shot FILE.ppm   with --headless: save the last frame on exit, and a numbered\n"
            "                    frame (FILE-01.ppm, ...) on every SIGUSR1\n"
            "  --version, --help\n");
}

static lv_display_rotation_t rotation_from_cw(int deg)
{
    switch(deg) {
        case 90:  return LV_DISPLAY_ROTATION_270;
        case 180: return LV_DISPLAY_ROTATION_180;
        case 270: return LV_DISPLAY_ROTATION_90;
        default:  return LV_DISPLAY_ROTATION_0;
    }
}

int main(int argc, char ** argv)
{
    const char * config_path = CONFIG_DEFAULT_PATH;
    int config_required = 0;

    for(int i = 1; i < argc; i++) {
        if(!strcmp(argv[i], "--config") && i + 1 < argc) {
            config_path = argv[i + 1];
            config_required = 1;
        }
        else if(!strcmp(argv[i], "--help") || !strcmp(argv[i], "-h")) {
            usage(stdout);
            return 0;
        }
        else if(!strcmp(argv[i], "--version")) {
            printf("firstboot-wizard %s\n", VERSION);
            return 0;
        }
    }
    static config_t cfg;
    if(config_load(&cfg, config_path, config_required) < 0)
        return 1;

    const char * console = NULL;
    const char * input = NULL;
    const char * shot = NULL;
    const char * log_path = LOG_DEFAULT_PATH;
    int timeout = 0, dry_run = 0;
    int headless_w = 0, headless_h = 0;

    for(int i = 1; i < argc; i++) {
        const char * a = argv[i];
        const char * v = i + 1 < argc ? argv[i + 1] : NULL;
        if(!strcmp(a, "--dry-run")) { dry_run = 1; continue; }
        if(!v) { usage(stderr); return 1; }
        i++;
        if(!strcmp(a, "--config")) ;
        else if(!strcmp(a, "--fb")) snprintf(cfg.fb, sizeof(cfg.fb), "%s", v);
        else if(!strcmp(a, "--name")) snprintf(cfg.name, sizeof(cfg.name), "%s", v);
        else if(!strcmp(a, "--logo")) snprintf(cfg.logo, sizeof(cfg.logo), "%s", v);
        else if(!strcmp(a, "--helper")) snprintf(cfg.helper, sizeof(cfg.helper), "%s", v);
        else if(!strcmp(a, "--console")) console = v;
        else if(!strcmp(a, "--input")) input = v;
        else if(!strcmp(a, "--shot")) shot = v;
        else if(!strcmp(a, "--log")) log_path = v;
        else if(!strcmp(a, "--timeout")) timeout = atoi(v);
        else if(!strcmp(a, "--rotate")) {
            int r = atoi(v);
            if(r != 0 && r != 90 && r != 180 && r != 270) { usage(stderr); return 1; }
            cfg.rotation = r;
        }
        else if(!strcmp(a, "--steps")) {
            int s = config_parse_steps(v);
            if(s < 0) { usage(stderr); return 1; }
            cfg.steps = s;
        }
        else if(!strcmp(a, "--headless")) {
            if(sscanf(v, "%dx%d", &headless_w, &headless_h) != 2 || headless_w < 64 || headless_h < 64) {
                usage(stderr);
                return 1;
            }
        }
        else { usage(stderr); return 1; }
    }

    if(access(cfg.helper, X_OK) < 0) {
        fprintf(stderr, "firstboot-wizard: helper %s: %s\n", cfg.helper, strerror(errno));
        return 1;
    }
    if(!dry_run && !headless_w && geteuid() != 0) {
        fprintf(stderr, "firstboot-wizard: run it as root (or try --dry-run)\n");
        return 1;
    }
    if(dry_run)
        setenv("FIRSTBOOT_DRY_RUN", "1", 1);
    setenv("FIRSTBOOT_CONFIG", config_path, 1);

    int in_fd = 0;
    if(input) {
        in_fd = open(input, O_RDONLY | O_NONBLOCK);
        if(in_fd < 0) {
            perror(input);
            return 1;
        }
    }

    if(!console && !headless_w)
        console = find_console();

    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = on_signal;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGHUP, &sa, NULL);
    sa.sa_handler = on_usr1;
    sigaction(SIGUSR1, &sa, NULL);
    signal(SIGPIPE, SIG_IGN);
    atexit(restore);

    lv_init();
    lv_tick_set_cb(tick_ms);

    lv_display_t * disp;
    if(headless_w) {
        disp = headless_create(headless_w, headless_h);
        if(!disp) {
            fprintf(stderr, "firstboot-wizard: out of memory for a %dx%d screen\n", headless_w, headless_h);
            return 1;
        }
    }
    else {
        disp = lv_linux_fbdev_create();
        if(!disp || lv_linux_fbdev_set_file(disp, cfg.fb) != LV_RESULT_OK) {
            fprintf(stderr, "firstboot-wizard: can't use framebuffer %s\n", cfg.fb);
            return 1;
        }
    }
    lv_display_set_rotation(disp, rotation_from_cw(cfg.rotation));

    if(console) {
        console_fd = open(console, O_RDWR | O_NOCTTY);
        if(console_fd < 0 || ioctl(console_fd, KDSETMODE, KD_GRAPHICS) < 0) {
            fprintf(stderr, "firstboot-wizard: can't switch %s to graphics mode (console text may show through)\n",
                    console);
            if(console_fd >= 0) {
                close(console_fd);
                console_fd = -1;
            }
        }
    }

    const char * log_used = NULL;
    int logging = !headless_w;
    if(logging)
        log_used = log_start(log_path, dry_run);

    tty_input_init(in_fd, dry_run);
    lv_indev_t * kb = tty_input_create_indev();
    lv_group_t * group = lv_group_create();
    lv_group_set_default(group);
    lv_indev_set_group(kb, group);

    ui_start(disp, group, &cfg, dry_run);

    uint32_t started = tick_ms();
    int shots = 0;
    while(!stop_sig && !ui_done()) {
        if(timeout > 0 && tick_ms() - started > (uint32_t)timeout * 1000u)
            break;
        if(shot_req && headless_w && shot) {
            shot_req = 0;
            lv_refr_now(disp);
            char path[512];
            numbered(shot, ++shots, path, sizeof(path));
            headless_save(path);
        }
        uint32_t wait = lv_timer_handler();
        if(wait > 20)
            wait = 20;
        usleep(wait * 1000);
    }

    int finished = ui_done();
    ui_shutdown();
    restore();
    if(headless_w && shot) {
        lv_refr_now(disp);
        headless_save(shot);
    }
    if(logging) {
        if(!finished)
            fprintf(stderr, "firstboot-wizard: stopped before the end%s\n", dry_run ? " (dry run)" : "");
        else if(dry_run)
            fprintf(stderr, "firstboot-wizard: dry run finished, nothing was changed\n");
        else
            fprintf(stderr, "firstboot-wizard: setup finished\n");
        if(log_used)
            fprintf(stderr, "firstboot-wizard: details in %s\n", log_used);
    }
    if(!finished)
        return 2;

    ui_print_answers(stdout);
    fflush(stdout);
    if(!dry_run) {
        char * args[] = { cfg.helper, "finish", ui_wants_reboot() ? "reboot" : "exit", NULL };
        execv(cfg.helper, args);
        perror(cfg.helper);
        return 1;
    }
    return 0;
}
