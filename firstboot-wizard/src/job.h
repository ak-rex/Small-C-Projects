#ifndef FIRSTBOOT_JOB_H
#define FIRSTBOOT_JOB_H

typedef void (*job_line_cb)(const char * line, void * user);
typedef void (*job_done_cb)(int status, void * user);

int job_start(char * const argv[], const char * input, job_line_cb on_line, job_done_cb on_done, void * user);

int job_running(void);

void job_cancel(void);

#endif
