#define _GNU_SOURCE
#include "job.h"
#include "lvgl.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

static pid_t pid = -1;
static int out_fd = -1;
static int in_fd = -1;
static char * in_buf;
static size_t in_len, in_off;
static char line[4096];
static size_t line_len;
static job_line_cb line_cb;
static job_done_cb done_cb;
static void * cb_user;
static lv_timer_t * timer;

static void close_fd(int * fd)
{
    if(*fd >= 0) {
        close(*fd);
        *fd = -1;
    }
}

static void cleanup(void)
{
    close_fd(&out_fd);
    close_fd(&in_fd);
    free(in_buf);
    in_buf = NULL;
    pid = -1;
    line_len = 0;
    if(timer) {
        lv_timer_delete(timer);
        timer = NULL;
    }
}

static void feed_stdin(void)
{
    while(in_fd >= 0 && in_off < in_len) {
        ssize_t n = write(in_fd, in_buf + in_off, in_len - in_off);
        if(n > 0)
            in_off += (size_t)n;
        else if(n < 0 && errno == EAGAIN)
            return;
        else
            break;
    }
    close_fd(&in_fd);
    if(in_buf) {
        explicit_bzero(in_buf, in_len);
        free(in_buf);
        in_buf = NULL;
    }
}

static void read_stdout(void)
{
    char buf[1024];
    for(;;) {
        ssize_t n = read(out_fd, buf, sizeof(buf));
        if(n <= 0) {
            if(n == 0 || errno != EAGAIN)
                close_fd(&out_fd);
            return;
        }
        for(ssize_t i = 0; i < n; i++) {
            if(buf[i] == '\n') {
                line[line_len] = 0;
                if(line_cb)
                    line_cb(line, cb_user);
                line_len = 0;
            }
            else if(line_len < sizeof(line) - 1)
                line[line_len++] = buf[i];
        }
    }
}

static void poll_cb(lv_timer_t * t)
{
    (void)t;
    if(pid < 0)
        return;
    feed_stdin();
    if(out_fd >= 0)
        read_stdout();

    int st;
    pid_t r = waitpid(pid, &st, WNOHANG);
    if(r == 0)
        return;
    if(out_fd >= 0) {
        fcntl(out_fd, F_SETFL, fcntl(out_fd, F_GETFL) & ~O_NONBLOCK);
        read_stdout();
    }
    if(line_len && line_cb) {
        line[line_len] = 0;
        line_cb(line, cb_user);
    }
    int status = (r == pid && WIFEXITED(st)) ? WEXITSTATUS(st) : -1;
    job_done_cb cb = done_cb;
    void * user = cb_user;
    cleanup();
    if(cb)
        cb(status, user);
}

int job_start(char * const argv[], const char * input, job_line_cb on_line, job_done_cb on_done, void * user)
{
    if(pid >= 0)
        return -1;

    int out[2], in[2];
    if(pipe2(out, O_CLOEXEC) < 0)
        return -1;
    if(pipe2(in, O_CLOEXEC) < 0) {
        close(out[0]);
        close(out[1]);
        return -1;
    }

    pid = fork();
    if(pid < 0) {
        close(out[0]); close(out[1]); close(in[0]); close(in[1]);
        return -1;
    }
    if(pid == 0) {
        setpgid(0, 0);
        dup2(in[0], 0);
        dup2(out[1], 1);
        signal(SIGPIPE, SIG_DFL);
        signal(SIGINT, SIG_DFL);
        signal(SIGTERM, SIG_DFL);
        signal(SIGHUP, SIG_DFL);
        execv(argv[0], argv);
        _exit(127);
    }
    close(out[1]);
    close(in[0]);
    out_fd = out[0];
    in_fd = in[1];
    fcntl(out_fd, F_SETFL, fcntl(out_fd, F_GETFL) | O_NONBLOCK);
    fcntl(in_fd, F_SETFL, fcntl(in_fd, F_GETFL) | O_NONBLOCK);

    in_len = input ? strlen(input) : 0;
    in_off = 0;
    in_buf = in_len ? malloc(in_len) : NULL;
    if(in_buf)
        memcpy(in_buf, input, in_len);
    else
        in_len = 0;

    line_cb = on_line;
    done_cb = on_done;
    cb_user = user;
    line_len = 0;
    timer = lv_timer_create(poll_cb, 30, NULL);
    feed_stdin();
    return 0;
}

int job_running(void)
{
    return pid >= 0;
}

void job_cancel(void)
{
    if(pid < 0)
        return;
    kill(-pid, SIGTERM);
    waitpid(pid, NULL, 0);
    if(in_buf)
        explicit_bzero(in_buf, in_len);
    cleanup();
}
