// SPDX-License-Identifier: MIT
//
// LD_PRELOAD CPU sampler for hosts where perf is locked down (kernel.perf_event_paranoid=4, no
// valgrind/gdb). ITIMER_PROF fires SIGPROF every TESSERA_SAMPLE_US microseconds of process CPU time;
// the handler stores backtrace() stacks and the exit hook writes them as "module+offset" lines to
// $TESSERA_SAMPLE_OUT. Fold and symbolise them with report.py (addr2line). Build the target with
// -g -fno-omit-frame-pointer for readable stacks.
//
//   cc -O1 -g -shared -fPIC -o libsampler.so sampler.c -ldl
//   LD_PRELOAD=./libsampler.so TESSERA_SAMPLE_OUT=run.samples ./app ...
//   python3 report.py run.samples --top 30

#define _GNU_SOURCE
#include <dlfcn.h>
#include <execinfo.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/time.h>

enum { kMaxFrames = 40, kMaxSamples = 120000 };

static void* g_stacks[kMaxSamples][kMaxFrames];
static int g_depth[kMaxSamples];
static volatile int g_count;

static void on_prof(int sig) {
    (void)sig;
    const int slot = g_count;
    if (slot >= kMaxSamples) {
        return;
    }
    g_depth[slot] = backtrace(g_stacks[slot], kMaxFrames);
    g_count = slot + 1;
}

__attribute__((constructor)) static void sampler_start(void) {
    void* prime[4];
    (void)backtrace(prime, 4); // loads libgcc outside the signal handler
    const char* us_text = getenv("TESSERA_SAMPLE_US");
    const int us = us_text ? atoi(us_text) : 1000;
    signal(SIGPROF, on_prof);
    struct itimerval timer = {{0, us}, {0, us}};
    setitimer(ITIMER_PROF, &timer, NULL);
}

__attribute__((destructor)) static void sampler_stop(void) {
    struct itimerval off = {{0, 0}, {0, 0}};
    setitimer(ITIMER_PROF, &off, NULL);
    const char* path = getenv("TESSERA_SAMPLE_OUT");
    FILE* out = fopen(path ? path : "tessera.samples", "w");
    if (!out) {
        return;
    }
    for (int i = 0; i < g_count; ++i) {
        for (int f = 0; f < g_depth[i]; ++f) {
            Dl_info info;
            if (dladdr(g_stacks[i][f], &info) && info.dli_fname) {
                fprintf(out, "%s+%lx ", info.dli_fname,
                        (unsigned long)((char*)g_stacks[i][f] - (char*)info.dli_fbase));
            } else {
                fprintf(out, "?+0 ");
            }
        }
        fputc('\n', out);
    }
    fclose(out);
}
