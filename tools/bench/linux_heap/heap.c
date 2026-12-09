// SPDX-License-Identifier: MIT
//
// LD_PRELOAD heap profiler for hosts without valgrind/heaptrack. Hooks malloc, calloc, realloc,
// posix_memalign and aligned_alloc, records the call stack (backtrace(), DEPTH frames) of every live
// block and, on exit, writes per-stack live/peak/total bytes and counts to $HEAP_OUT. Symbolise and
// fold them with report.py. It is slow (about 5x: one unwind per allocation) and it measures only
// what the process allocates through malloc, not mapped files or stacks. Build the target with
// -g -fno-omit-frame-pointer for readable stacks.
//
//   cc -O1 -g -fno-omit-frame-pointer -shared -fPIC -o libheap.so heap.c -ldl -lpthread
//   HEAP_OUT=run.heap LD_PRELOAD=./libheap.so ./app ...
//   python3 report.py run.heap 30
//   HEAP_SNAP=live.heap ... ; kill -USR1 <pid>; python3 report.py live.heap 30 --live   (live now)

#define _GNU_SOURCE
#include <dlfcn.h>
#include <execinfo.h>
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#define DEPTH 14
#define PTAB (1u << 23)
#define STAB (1u << 16)
typedef struct { void* p; uint32_t size; uint32_t stack; } Ent;
typedef struct { uint64_t f[DEPTH]; uint64_t live, live_n, total, total_n, peak; uint64_t used; } Stack;
static Ent* ptab; static Stack* stab;
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static __thread int busy;
static void* (*real_malloc)(size_t); static void (*real_free)(void*);
static void* (*real_calloc)(size_t, size_t); static void* (*real_realloc)(void*, size_t);
static int (*real_pm)(void**, size_t, size_t);
static void* (*real_ma)(size_t, size_t);
static int ready;
static uint64_t live_total, peak_total;
static char boot[1 << 16]; static size_t bootn;

static int initing;
static void init(void) {
  if (ready || initing) return;
  initing = 1;
  real_malloc = dlsym(RTLD_NEXT, "malloc"); real_free = dlsym(RTLD_NEXT, "free");
  real_calloc = dlsym(RTLD_NEXT, "calloc"); real_realloc = dlsym(RTLD_NEXT, "realloc");
  real_pm = dlsym(RTLD_NEXT, "posix_memalign"); real_ma = dlsym(RTLD_NEXT, "aligned_alloc");
  ptab = mmap(0, sizeof(Ent) * PTAB, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
  stab = mmap(0, sizeof(Stack) * STAB, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
  void* b[4]; busy = 1; backtrace(b, 4); busy = 0;
  ready = 1; initing = 0;
}
static uint32_t hp(void* p) { return (uint32_t)(((uintptr_t)p >> 4) * 0x9E3779B97F4A7C15ull >> 41) & (PTAB - 1); }
static uint32_t stack_id(void) {
  void* b[DEPTH + 3]; int n = backtrace(b, DEPTH + 3);
  uint64_t f[DEPTH] = {0}; uint64_t h = 1469598103934665603ull;
  for (int i = 3; i < n && i - 3 < DEPTH; i++) { f[i - 3] = (uint64_t)b[i]; h = (h ^ f[i - 3]) * 1099511628211ull; }
  uint32_t i = (uint32_t)(h >> 20) & (STAB - 1);
  while (stab[i].used && memcmp(stab[i].f, f, sizeof f)) i = (i + 1) & (STAB - 1);
  if (!stab[i].used) { memcpy(stab[i].f, f, sizeof f); stab[i].used = 1; }
  return i;
}
static void record(void* p, size_t sz) {
  if (!p || busy || !ready) return;
  busy = 1; uint32_t s = stack_id();
  pthread_mutex_lock(&mu);
  uint32_t i = hp(p);
  while (ptab[i].p && ptab[i].p != p) i = (i + 1) & (PTAB - 1);
  ptab[i].p = p; ptab[i].size = (uint32_t)sz; ptab[i].stack = s;
  Stack* st = &stab[s]; st->live += sz; st->live_n++; st->total += sz; st->total_n++;
  if (st->live > st->peak) st->peak = st->live;
  live_total += sz; if (live_total > peak_total) peak_total = live_total;
  pthread_mutex_unlock(&mu); busy = 0;
}
static void forget(void* p) {
  if (!p || !ready) return;
  pthread_mutex_lock(&mu);
  uint32_t i = hp(p);
  while (ptab[i].p && ptab[i].p != p) i = (i + 1) & (PTAB - 1);
  if (ptab[i].p == p) {
    Stack* st = &stab[ptab[i].stack]; st->live -= ptab[i].size; st->live_n--; live_total -= ptab[i].size;
    // tombstone-free delete: backshift
    uint32_t j = i; ptab[i].p = 0;
    for (;;) { j = (j + 1) & (PTAB - 1); if (!ptab[j].p) break; Ent e = ptab[j]; ptab[j].p = 0; uint32_t k = hp(e.p); while (ptab[k].p) k = (k + 1) & (PTAB - 1); ptab[k] = e; }
  }
  pthread_mutex_unlock(&mu);
}
void* malloc(size_t n) { init(); if (!real_malloc) { void* r = boot + bootn; bootn += (n + 15) & ~15; return r; } void* p = real_malloc(n); record(p, n); return p; }
void free(void* p) { if ((char*)p >= boot && (char*)p < boot + sizeof boot) return; init(); if (!real_free) return; forget(p); real_free(p); }
void* calloc(size_t a, size_t b) { init(); if (!real_calloc) { void* r = boot + bootn; bootn += (a * b + 15) & ~15; memset(r, 0, a * b); return r; } void* p = real_calloc(a, b); record(p, a * b); return p; }
void* realloc(void* q, size_t n) { init(); if ((char*)q >= boot && (char*)q < boot + sizeof boot) { void* p = malloc(n); memcpy(p, q, n); return p; } forget(q); void* p = real_realloc(q, n); record(p, n); return p; }
int posix_memalign(void** o, size_t al, size_t n) { init(); int r = real_pm(o, al, n); if (!r) record(*o, n); return r; }
void* aligned_alloc(size_t al, size_t n) { init(); void* p = real_ma(al, n); record(p, n); return p; }

static void dump_to(const char* path) {
  if (!path) return;
  FILE* f = fopen(path, "w"); if (!f) return;
  FILE* m = fopen("/proc/self/exe", "r"); (void)m;
  char line[512]; FILE* maps = fopen("/proc/self/maps", "r"); char exe[512]; ssize_t l = readlink("/proc/self/exe", exe, 511); exe[l > 0 ? l : 0] = 0;
  unsigned long base = 0;
  while (maps && fgets(line, sizeof line, maps)) { if (strstr(line, exe)) { sscanf(line, "%lx", &base); break; } }
  fprintf(f, "BASE %lx %s\nPEAK %llu LIVE %llu\n", base, exe, (unsigned long long)peak_total, (unsigned long long)live_total);
  for (uint32_t i = 0; i < STAB; i++) if (stab[i].used) {
    fprintf(f, "S %llu %llu %llu %llu %llu", (unsigned long long)stab[i].live, (unsigned long long)stab[i].live_n, (unsigned long long)stab[i].total, (unsigned long long)stab[i].total_n, (unsigned long long)stab[i].peak);
    for (int d = 0; d < DEPTH && stab[i].f[d]; d++) fprintf(f, " %llx", (unsigned long long)stab[i].f[d]);
    fprintf(f, "\n");
  }
  fclose(f);
}
static void dump(void) { dump_to(getenv("HEAP_OUT")); }
// SIGUSR1 writes the live blocks right now to $HEAP_SNAP, so a steady-state scene can be measured
// without its teardown (the exit dump has nothing live left). Not async-signal-safe; a diagnostic
// tool, run it while the program is idle or between iterations. Read it with report.py --live.
static void on_usr1(int sig) { (void)sig; int was = busy; busy = 1; dump_to(getenv("HEAP_SNAP")); busy = was; }
__attribute__((constructor)) static void arm(void) { signal(SIGUSR1, on_usr1); }
__attribute__((destructor)) static void fin(void) { busy = 1; dump(); }
