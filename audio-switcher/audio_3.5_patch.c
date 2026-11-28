#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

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

    init_gpio();

    for (;;) {
        check_3_5(line, sizeof(line));

        if (strcmp(line, "10: ip    pn | lo // GPIO10 = input") == 0) {
            enable_speaker_gpio();
        } else if (strcmp(line, "10: ip    pn | hi // GPIO10 = input") == 0) {
            disable_speaker_gpio();
        }

        sleep(1);
    }

    return 0;
}
