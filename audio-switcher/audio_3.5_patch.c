#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static volatile sig_atomic_t stop_requested;

static void on_stop(int sig) {
    (void)sig;
    stop_requested = 1;
}

static void init_signals(void) {
    struct sigaction sa;

    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = on_stop;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGINT, &sa, NULL);
}

static void init_gpio(void) {
    system("pinctrl set 11 op");
    system("pinctrl set 10 ip pn");
}

static void check_3_5(char *out, size_t len) {
    FILE *fp = popen("pinctrl 10", "r");
    if (!fp) {
        out[0] = '\0';
        return;
    }
    if (!fgets(out, len, fp)) {
        out[0] = '\0';
    }
    pclose(fp);
    out[strcspn(out, "\n")] = '\0';
}

static void enable_speaker_gpio(void) {
    system("pinctrl set 11 op dh");
}

static void disable_speaker_gpio(void) {
    system("pinctrl set 11 op dl");
}

int main(void) {
    char line[256];

    init_signals();
    init_gpio();

    while (!stop_requested) {
        check_3_5(line, sizeof(line));

        if (stop_requested) {
            break;
        }

        if (strcmp(line, "10: ip    pn | lo // GPIO10 = input") == 0) {
            enable_speaker_gpio();
        } else if (strcmp(line, "10: ip    pn | hi // GPIO10 = input") == 0) {
            disable_speaker_gpio();
        }

        sleep(1);
    }

    disable_speaker_gpio();

    return 0;
}
