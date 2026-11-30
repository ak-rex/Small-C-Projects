#define _GNU_SOURCE
#include "input_tty.h"

#include <fcntl.h>
#include <string.h>
#include <termios.h>
#include <unistd.h>

static int in_fd = -1;
static int raw_set;
static struct termios saved;

static unsigned char pend[64];
static int pend_len;
static int esc_waits;

static uint32_t keyq[64];
static int kq_head, kq_tail;

static int key_pressed;
static uint32_t last_key;

static void push_key(uint32_t k)
{
    int next = (kq_tail + 1) % (int)(sizeof(keyq) / sizeof(keyq[0]));
    if(next == kq_head)
        return;
    keyq[kq_tail] = k;
    kq_tail = next;
}

static void drop(int n)
{
    memmove(pend, pend + n, (size_t)(pend_len - n));
    pend_len -= n;
}

static void parse(void)
{
    while(pend_len > 0) {
        unsigned char c = pend[0];

        if(c == 0x1b) {
            if(pend_len == 1) {
                if(++esc_waits >= 3) {
                    push_key(LV_KEY_ESC);
                    drop(1);
                    esc_waits = 0;
                }
                return;
            }
            if(pend[1] != '[' && pend[1] != 'O') {
                push_key(LV_KEY_ESC);
                drop(1);
                esc_waits = 0;
                continue;
            }
            int end = -1;
            for(int i = 2; i < pend_len; i++) {
                if(pend[i] >= 0x40 && pend[i] <= 0x7e) {
                    end = i;
                    break;
                }
            }
            if(end < 0) {
                if(pend_len >= 16 || ++esc_waits >= 3) {
                    drop(pend_len);
                    esc_waits = 0;
                }
                return;
            }
            esc_waits = 0;
            int num = 0;
            for(int i = 2; i < end; i++)
                if(pend[i] >= '0' && pend[i] <= '9')
                    num = num * 10 + (pend[i] - '0');

            switch(pend[end]) {
                case 'A': push_key(LV_KEY_UP); break;
                case 'B': push_key(LV_KEY_DOWN); break;
                case 'C': push_key(LV_KEY_RIGHT); break;
                case 'D': push_key(LV_KEY_LEFT); break;
                case 'H': push_key(LV_KEY_HOME); break;
                case 'F': push_key(LV_KEY_END); break;
                case 'Z': push_key(LV_KEY_PREV); break;
                case '~':
                    if(num == 3) push_key(LV_KEY_DEL);
                    else if(num == 1 || num == 7) push_key(LV_KEY_HOME);
                    else if(num == 4 || num == 8) push_key(LV_KEY_END);
                    else if(num == 5) push_key(TTY_KEY_PGUP);
                    else if(num == 6) push_key(TTY_KEY_PGDN);
                    break;
                default: break;
            }
            drop(end + 1);
            continue;
        }

        esc_waits = 0;
        if(c == '\r' || c == '\n') push_key(LV_KEY_ENTER);
        else if(c == '\t') push_key(LV_KEY_NEXT);
        else if(c == 0x7f || c == 0x08) push_key(LV_KEY_BACKSPACE);
        else if(c >= 0x20 && c < 0x7f) push_key(c);
        drop(1);
    }
}

static void read_cb(lv_indev_t * indev, lv_indev_data_t * data)
{
    (void)indev;

    if(key_pressed) {
        data->key = last_key;
        data->state = LV_INDEV_STATE_RELEASED;
        key_pressed = 0;
        data->continue_reading = kq_head != kq_tail;
        return;
    }

    if(in_fd >= 0 && pend_len < (int)sizeof(pend)) {
        ssize_t n = read(in_fd, pend + pend_len, sizeof(pend) - (size_t)pend_len);
        if(n > 0)
            pend_len += (int)n;
    }
    parse();

    if(kq_head != kq_tail) {
        last_key = keyq[kq_head];
        kq_head = (kq_head + 1) % (int)(sizeof(keyq) / sizeof(keyq[0]));
        data->key = last_key;
        data->state = LV_INDEV_STATE_PRESSED;
        key_pressed = 1;
        data->continue_reading = true;
    }
    else {
        data->key = last_key;
        data->state = LV_INDEV_STATE_RELEASED;
    }
}

int tty_input_init(int fd, int allow_quit)
{
    in_fd = fd;
    if(isatty(fd) && tcgetattr(fd, &saved) == 0) {
        struct termios t = saved;
        t.c_lflag &= ~(tcflag_t)(ICANON | ECHO);
        if(!allow_quit)
            t.c_lflag &= ~(tcflag_t)ISIG;
        t.c_iflag &= ~(tcflag_t)(IXON | ICRNL);
        t.c_cc[VMIN] = 0;
        t.c_cc[VTIME] = 0;
        if(tcsetattr(fd, TCSANOW, &t) == 0)
            raw_set = 1;
    }
    int fl = fcntl(fd, F_GETFL);
    if(fl >= 0)
        fcntl(fd, F_SETFL, fl | O_NONBLOCK);
    return 0;
}

void tty_input_restore(void)
{
    if(raw_set) {
        tcsetattr(in_fd, TCSANOW, &saved);
        raw_set = 0;
    }
}

lv_indev_t * tty_input_create_indev(void)
{
    lv_indev_t * indev = lv_indev_create();
    lv_indev_set_type(indev, LV_INDEV_TYPE_KEYPAD);
    lv_indev_set_read_cb(indev, read_cb);
    return indev;
}
