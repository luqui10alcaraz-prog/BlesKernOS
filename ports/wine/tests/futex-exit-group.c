/* Verify that exit_group stops a thread blocked in an indefinite futex wait. */
#define _GNU_SOURCE
#include <errno.h>
#include <linux/futex.h>
#include <poll.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static _Atomic int waiting;
static _Atomic int futex_word;

static void *wait_for_group_exit(void *argument)
{
    int writer = *(const int *)argument;
    atomic_store(&waiting, 1);
    syscall(SYS_futex, &futex_word, FUTEX_WAIT_PRIVATE, 0, NULL, NULL, 0);

    /* Any return to userspace from this wait is a failure. */
    int result = errno ? errno : -1;
    if (write(writer, &result, sizeof(result)) != (ssize_t)sizeof(result))
        _exit(92);
    return NULL;
}

static void start_group(int writer)
{
    pthread_t waiter;
    if (pthread_create(&waiter, NULL, wait_for_group_exit, &writer) != 0)
        _exit(90);
    while (!atomic_load(&waiting))
        sched_yield();
    const struct timespec delay = {.tv_nsec = 100000000};
    nanosleep(&delay, NULL);
    puts("[FUTEX:EXIT-GROUP] invoking exit_group with a waiting sibling");
    syscall(SYS_exit_group, 37);
    _exit(91);
}

int main(void)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    int channel[2];
    if (pipe(channel) < 0) {
        perror("[FUTEX:EXIT-GROUP] FAIL pipe");
        return 1;
    }
    pid_t child = fork();
    if (child < 0) {
        perror("[FUTEX:EXIT-GROUP] FAIL fork");
        return 1;
    }
    if (!child) {
        close(channel[0]);
        start_group(channel[1]);
    }
    close(channel[1]);

    struct pollfd watched = {.fd = channel[0], .events = POLLIN};
    int notified;
    do {
        notified = poll(&watched, 1, 4000);
    } while (notified < 0 && errno == EINTR);
    if (notified <= 0) {
        printf("[FUTEX:EXIT-GROUP] FAIL waiting for EOF poll=%d errno=%d\n",
               notified, errno);
        return 1;
    }
    int worker_result = 0;
    ssize_t got = read(channel[0], &worker_result, sizeof(worker_result));
    close(channel[0]);
    if (got != 0) {
        printf("[FUTEX:EXIT-GROUP] FAIL bytes=%ld waiter_errno=%d\n",
               (long)got, worker_result);
        return 1;
    }
    int status;
    if (waitpid(child, &status, 0) != child ||
        !WIFEXITED(status) || WEXITSTATUS(status) != 37) {
        puts("[FUTEX:EXIT-GROUP] FAIL exit status");
        return 1;
    }
    puts("[FUTEX:EXIT-GROUP] PASS blocked sibling terminated with process");
    return 0;
}
