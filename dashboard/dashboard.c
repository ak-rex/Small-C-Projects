#include <stdio.h>
#include <stdint.h>
#include <fcntl.h>
#include <unistd.h>
#include <string.h>
#include <sys/statvfs.h>
#include <dirent.h>
#include <signal.h>
#include "font.h"

#define WIDTH 320
#define HEIGHT 170

static uint16_t fb[WIDTH * HEIGHT];

/* set by SIGTERM/SIGINT/SIGHUP (hdmi-monitor stops us with pkill): finish up and blank the panel */
static volatile sig_atomic_t stop;

static void on_stop(int sig)
{
    (void)sig;
    stop = 1;
}

/* tty1's blinking cursor would draw over the dashboard when no desktop has the console
 * (same /dev/tty1 the applaunch and hdmi-monitor scripts use) */
static void console_cursor(int on)
{
    const char *seq = on ? "\033[?25h" : "\033[?25l";
    int t = open("/dev/tty1", O_WRONLY | O_NOCTTY);

    if (t < 0)
        return;
    if (write(t, seq, strlen(seq)) < 0) {
        /* nothing to do: the cursor just stays as it was */
    }
    close(t);
}

static uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b)
{
    return ((r & 0xf8) << 8)
         | ((g & 0xfc) << 3)
         | (b >> 3);
}

static void clear(uint16_t color)
{
    for (int i = 0; i < WIDTH * HEIGHT; i++)
        fb[i] = color;
}

static void putpixel(int x, int y, uint16_t color)
{
    if (x < 0 || x >= WIDTH || y < 0 || y >= HEIGHT)
        return;

    fb[y * WIDTH + x] = color;
}

static const glyph_t *find_glyph(char c)
{
    for (unsigned i = 0; i < sizeof(font)/sizeof(font[0]); i++)
        if (font[i].c == c)
            return &font[i];

    return &font[0];
}

void draw_char(int x, int y, char c, uint16_t color)
{
    const glyph_t *g = find_glyph(c);

    for (int row = 0; row < 8; row++) {
        for (int col = 0; col < 8; col++) {
            if (g->b[row] & (1 << (7 - col)))
                putpixel(x + col, y + row, color);
        }
    }
}

void draw_string(int x, int y, const char *s, uint16_t color)
{
    while (*s) {
        draw_char(x, y, *s++, color);
        x += 8;
    }
}

void draw_raw_image(int x, int y, int w, int h, const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return;

    uint16_t pixel;

    for (int iy = 0; iy < h; iy++) {
        for (int ix = 0; ix < w; ix++) {

            if (fread(&pixel, sizeof(pixel), 1, f) != 1) {
                fclose(f);
                return;
            }

            putpixel(x + ix, y + iy, pixel);
        }
    }

    fclose(f);
}

/* First power supply whose type is "Battery" (the bq27220 fuel gauge): capacity in %, status text.
 * *cap stays -1 if there is none. */
static void read_battery(int *cap, char *status, size_t n)
{
    DIR *d = opendir("/sys/class/power_supply");
    struct dirent *e;
    char path[512], type[32];
    FILE *f;

    *cap = -1;
    status[0] = 0;
    if (!d)
        return;

    while ((e = readdir(d))) {
        if (e->d_name[0] == '.')
            continue;

        snprintf(path, sizeof(path), "/sys/class/power_supply/%s/type", e->d_name);
        f = fopen(path, "r");
        if (!f)
            continue;
        if (!fgets(type, sizeof(type), f))
            type[0] = 0;
        fclose(f);
        if (strncmp(type, "Battery", 7))
            continue;

        snprintf(path, sizeof(path), "/sys/class/power_supply/%s/capacity", e->d_name);
        f = fopen(path, "r");
        if (f) {
            if (fscanf(f, "%d", cap) != 1 || *cap < 0 || *cap > 100)
                *cap = -1;
            fclose(f);
        }

        snprintf(path, sizeof(path), "/sys/class/power_supply/%s/status", e->d_name);
        f = fopen(path, "r");
        if (f) {
            if (fgets(status, n, f))
                status[strcspn(status, "\r\n")] = 0;
            fclose(f);
        }
        break;
    }
    closedir(d);
}

int main(void)
{
    int fd;
    char cpu[64];
    char ram[64];
    char disk[64];
    char bat[64];
    char lan[64];
    char wan[64];
    char buf[128];

    fd = open("/dev/fb0", O_WRONLY);
    if (fd < 0) {
        perror("open");
        return 1;
    }

    console_cursor(0);

    /* no SA_RESTART: a signal cuts the wait between frames short */
    {
        struct sigaction sa;

        memset(&sa, 0, sizeof(sa));
        sa.sa_handler = on_stop;
        sigemptyset(&sa.sa_mask);
        sigaction(SIGTERM, &sa, NULL);
        sigaction(SIGINT, &sa, NULL);
        sigaction(SIGHUP, &sa, NULL);
    }

    while (!stop) {
        int battery = -1;
        FILE *f;
        FILE *p;
        char buf[128];

        /* CPU usage */
        static unsigned long long last_total = 0;
        static unsigned long long last_idle = 0;

        FILE *sf = fopen("/proc/stat", "r");
        if (sf) {
            unsigned long long user,nice,sys,idle,iowait,irq,softirq,steal;
            fscanf(sf, "cpu %llu %llu %llu %llu %llu %llu %llu %llu",
                   &user,&nice,&sys,&idle,&iowait,&irq,&softirq,&steal);
            fclose(sf);

            unsigned long long total =
                user + nice + sys + idle + iowait + irq + softirq + steal;
            unsigned long long idle_total = idle + iowait;

            if (last_total != 0) {
                unsigned long long total_diff = total - last_total;
                unsigned long long idle_diff  = idle_total - last_idle;

                int usage = 0;
                if (total_diff)
                    usage = (int)(100 * (total_diff - idle_diff) / total_diff);

                snprintf(cpu, sizeof(cpu), "CPU: %d%%", usage);
            } else {
                strcpy(cpu, "CPU: ...");
            }

            last_total = total;
            last_idle = idle_total;
        }

        /* RAM usage */
        FILE *mf = fopen("/proc/meminfo", "r");
        if (mf) {
            long total = 0, available = 0;
            char key[64];
            long value;

            while (fscanf(mf, "%63s %ld", key, &value) == 2) {
                if (!strcmp(key, "MemTotal:"))
                    total = value;
                else if (!strcmp(key, "MemAvailable:"))
                    available = value;

                fgets(buf, sizeof(buf), mf);

                if (total && available)
                    break;
            }

            fclose(mf);

            long total_mb = total / 1024;
            long used_mb  = (total - available) / 1024;

            snprintf(ram, sizeof(ram),
                     "RAM: %ld/%ld MB",
                     used_mb,
                     total_mb);
        }

        /* Disk usage */
        struct statvfs vfs;
        if (statvfs("/", &vfs) == 0) {
            unsigned long long total_bytes =
                (unsigned long long)vfs.f_blocks * vfs.f_frsize;

            unsigned long long free_bytes =
                (unsigned long long)vfs.f_bavail * vfs.f_frsize;

            unsigned long long used_bytes = total_bytes - free_bytes;

            double total_gb = (double)total_bytes / (1024.0 * 1024.0 * 1024.0);
            double used_gb  = (double)used_bytes  / (1024.0 * 1024.0 * 1024.0);

            snprintf(disk, sizeof(disk),
                     "DISK: %.1f/%.1f GB",
                     used_gb, total_gb);
	}

        /* local IP */
        strcpy(lan, "LAN: N/A");
        p = popen("hostname -I | awk '{print $1}'", "r");
        if (p) {
            if (fgets(buf, sizeof(buf), p)) {
                buf[strcspn(buf, "\r\n")] = 0;
                snprintf(lan, sizeof(lan), "LAN: %s", buf);
            }
            pclose(p);
        }

        /* public IP */
        strcpy(wan, "WAN: N/A");
        p = popen("curl -4 -s --max-time 2 ifconfig.me", "r");
        if (p) {
            if (fgets(buf, sizeof(buf), p)) {
                buf[strcspn(buf, "\r\n")] = 0;
                snprintf(wan, sizeof(wan), "WAN: %s", buf);
            }
            pclose(p);
        }



        /* battery: the font has uppercase only, so CHG / FULL */
        {
            char bstat[32];

            read_battery(&battery, bstat, sizeof(bstat));
            if (battery >= 0)
                snprintf(bat, sizeof(bat), "BAT: %d%%%s", battery,
                         !strcmp(bstat, "Charging") ? " CHG" :
                         !strcmp(bstat, "Full") ? " FULL" : "");
        }
        if (battery < 0)
            snprintf(bat, sizeof(bat), "BAT: N/A");

        clear(rgb565(0, 0, 0));

	draw_raw_image(0, 0, 320, 170, "/usr/share/akrex/images/dashboard.raw");

        draw_string(6, 6,   "CARDPUTER ZERO", rgb565(255,255,255));
	draw_string(6, 26,  cpu,  rgb565(80,200,255));
	draw_string(6, 41,  ram,  rgb565(80,255,255));
	draw_string(6, 56,  disk, rgb565(210,100,255));
	draw_string(6, 71,  bat,  rgb565(80,255,120));
	draw_string(6, 86,  lan,  rgb565(255,230,80));
	draw_string(6, 101, wan,  rgb565(255, 80, 80));
        draw_string(6, 121, " DESKTOP ACTIVE:", rgb565(255,255,255));
        draw_string(6, 136, "   UNPLUG HDMI", rgb565(255,255,255));
        draw_string(6, 151, "FOR HANDHELD MODE", rgb565(255,255,255));
        if (stop)
            break;      /* told to quit while gathering stats: don't draw another frame */
        lseek(fd, 0, SEEK_SET);
        write(fd, fb, sizeof(fb));

        /* 5 s between frames, but quit within 0.1 s of a signal */
        for (int i = 0; i < 50 && !stop; i++)
            usleep(100000);
    }

    /* last thing: blank the panel so no dashboard pixels are left behind */
    clear(rgb565(0, 0, 0));
    lseek(fd, 0, SEEK_SET);
    write(fd, fb, sizeof(fb));
    close(fd);
    console_cursor(1);
    return 0;
}