/* SPDX-License-Identifier: MIT */
/* run.c - FultaArc: run a command (stdout to /dev/null) and print its peak RSS and CPU time from wait4. MIT.
 *
 *   run COMMAND [ARGS...]      prints "rc=N maxrss_mib=X cpu=Y" on stderr
 *
 * Start it from a small process: Linux carries ru_maxrss across exec, so a large parent sets a floor. */
#include <fcntl.h>
#include <stdio.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: run COMMAND [ARGS...]\n"); return 2; }
    pid_t p = fork();
    if (p < 0) return 2;
    if (!p) {
        int fd = open("/dev/null", O_WRONLY);
        if (fd >= 0) dup2(fd, 1);
        execvp(argv[1], argv + 1);
        _exit(127);
    }
    int st;
    struct rusage r;
    if (wait4(p, &st, 0, &r) < 0) return 2;
    fprintf(stderr, "rc=%d maxrss_mib=%.1f cpu=%.3f\n", WIFEXITED(st) ? WEXITSTATUS(st) : 128,
            (double)r.ru_maxrss / 1024.0,
            (double)(r.ru_utime.tv_sec + r.ru_stime.tv_sec) + (double)(r.ru_utime.tv_usec + r.ru_stime.tv_usec) / 1e6);
    return 0;
}
