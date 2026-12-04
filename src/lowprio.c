/* lowprio.c: per-thread nice and ioprio (Linux). */
#define _GNU_SOURCE
#include "lowprio.h"

#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>

#define IOPRIO_WHO_PROCESS 1 /* on Linux a "process" here is a thread id */
#define IOPRIO_CLASS_BE    2
#define IOPRIO_CLASS_IDLE  3
#define IOPRIO_SHIFT       13

/* Lower this thread. */
void lowprio_thread(int idle_io)
{
    pid_t tid = (pid_t)syscall(SYS_gettid);
    setpriority(PRIO_PROCESS, tid, 19);
#ifdef SYS_ioprio_set
    int val = idle_io ? (IOPRIO_CLASS_IDLE << IOPRIO_SHIFT) : ((IOPRIO_CLASS_BE << IOPRIO_SHIFT) | 7);
    syscall(SYS_ioprio_set, IOPRIO_WHO_PROCESS, tid, val);
#endif
}
