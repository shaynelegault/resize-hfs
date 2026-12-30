// SPDX-License-Identifier: MIT
// The N41 helper's whole shrink on a simulated phone: n42_cli.c itself, with the device in files.
//   test-shrink ORIGINAL_LWVM EMPTY_FOLDER
#define main cli_main
#include "n42_cli.c"
#undef main
#include <assert.h>
#include <sys/file.h>

static char dir_path[512];
static uint64_t get(const char *n, uint64_t d) {
    char p[600]; snprintf(p, sizeof(p), "%s/%s", dir_path, n);
    FILE *f = fopen(p, "r"); unsigned long long v = d;
    if (f) { if (fscanf(f, "%llu", &v) != 1) v = d; fclose(f); }
    return v;
}
static void set(const char *n, uint64_t v) {
    char p[600]; snprintf(p, sizeof(p), "%s/%s", dir_path, n);
    FILE *f = fopen(p, "w"); assert(f); fprintf(f, "%llu", (unsigned long long)v); fclose(f);
}
int n42_open_data_mount(void) { return open(dir_path, O_RDONLY); }
int n42_open_state_directory(void) { return open(dir_path, O_RDONLY); }
int n42_media_size(const char *r, uint32_t *b, uint64_t *c) { (void)r; (void)b; (void)c; return 0; }
int n42_read_gpt(unsigned char g[N42_GPT_BYTES]) { (void)g; return 0; }
int n42_read_effaceable(struct n42_effaceable *e) { memset(e, 0, sizeof(*e)); return 0; }
int n42_effaceable_safe(const struct n42_effaceable *e, const char **w) { (void)e; (void)w; return 0; }
int inspect_mounted(void) { return 1; }
int n42_read_lwvm_pair(unsigned char p[N42_BLOCK], unsigned char b[N42_BLOCK]) {
    char path[600]; snprintf(path, sizeof(path), "%s/table", dir_path);
    int f = open(path, O_RDONLY); int ok = f >= 0 && read(f, p, N42_BLOCK) == N42_BLOCK; if (f >= 0) close(f);
    memcpy(b, p, N42_BLOCK); return ok;
}
static void be32(unsigned char *p, uint32_t v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }
int n42_read_snapshot(int fd, struct n42_snapshot *s) {
    (void)fd; memset(s, 0, sizeof(*s));
    uint64_t bytes = get("fs", N42_DATA_BYTES), used = get("used", UINT64_C(1) << 30);
    unsigned char *h = s->h.hfs;
    h[0] = 'H'; h[1] = 'X'; h[3] = 5; h[4] = 0x40; h[6] = 0x20; h[104] = 1;
    be32(h + 40, N42_BLOCK); be32(h + 44, bytes / N42_BLOCK); be32(h + 48, (bytes - used) / N42_BLOCK);
    memcpy(s->h.fs_alternate, h, 512); memcpy(s->h.provider_alternate, h, 512);
    s->filesystem_bytes = bytes; s->free_bytes = s->avail_bytes = bytes - used; s->provider_bytes = N42_DATA_BYTES;
    return n42_read_lwvm_pair(s->h.primary, s->h.backup);
}
int n42_request_resize(int fd, uint64_t target) {
    (void)fd;
    set("requests", get("requests", 0) + 1);
    uint64_t mode = get("mode", 0);
    if (mode == 1) { errno = EAGAIN; return -1; }        // iOS refuses
    if (mode == 2) kill(getpid(), SIGKILL);              // the phone restarts before the end
    if (mode == 4) sleep(2);                             // slow
    set("fs", target);
    if (mode == 3) kill(getpid(), SIGKILL);              // it restarts after the end
    return 0;
}

static char *self;
static int run(char *out, size_t size, const char *a, const char *b, const char *id) {
    char cmd[1600]; snprintf(cmd, sizeof(cmd), "'%s' '%s' %s %s %s 2>&1", self, dir_path, a, b, id);
    FILE *p = popen(cmd, "r"); size_t n = fread(out, 1, size - 1, p); out[n] = 0;
    return pclose(p);
}
static void field(const char *json, const char *key, char out[80]) {
    char k[64]; snprintf(k, sizeof(k), "\"%s\":\"", key); const char *p = strstr(json, k); assert(p); p += strlen(k);
    size_t n = strcspn(p, "\""); assert(n < 80); memcpy(out, p, n); out[n] = 0;
}

int main(int argc, char **argv, char **env) {
    assert(argc >= 3);
    snprintf(dir_path, sizeof(dir_path), "%s", argv[2]);
    // As the helper itself: test-shrink FOLDER COMMAND... (the worker is started the same way).
    const char *folder = getenv("N41_SIMULATED");
    if (folder) { snprintf(dir_path, sizeof(dir_path), "%s", folder); return cli_main(argc - (strcmp(argv[1], folder) ? 0 : 1), strcmp(argv[1], folder) ? argv : (argv[1] = argv[0], argv + 1), env); }
    self = argv[0]; setenv("N41_SIMULATED", dir_path, 1);
    char out[4096], id[80], table[1200]; const char *size = "--data-size 3GiB";
    snprintf(table, sizeof(table), "cp '%s' '%s/table' && chmod 700 '%s'", argv[1], dir_path, dir_path); assert(!system(table));
#define PLAN() assert(!run(out, sizeof(out), "plan", size, ""))
#define HAS(x) assert(strstr(out, x) || (fprintf(stderr, "line %d wants %s in\n%s", __LINE__, x, out), 0))
    PLAN(); HAS("\"state\":\"original\""); HAS("\"shrinkAvailable\":true"); HAS("\"retryAvailable\":false"); field(out, "shrinkPlanID", id);
    assert(run(out, sizeof(out), "retire-shrink", size, "")); HAS("No shrink is recorded");
    char wrong[80]; strcpy(wrong, id); wrong[0] = wrong[0] == 'a' ? 'b' : 'a';
    assert(run(out, sizeof(out), "shrink", size, wrong)); assert(get("requests", 0) == 0);
    assert(run(out, sizeof(out), "release", size, id)); HAS("does not release");
    // Too full: nothing is asked of iOS.
    set("used", UINT64_C(3) << 30); assert(run(out, sizeof(out), "shrink", size, id)); assert(get("requests", 0) == 0); set("used", UINT64_C(1) << 30);
    // iOS refuses; then the phone restarts in the middle. Each time: no second request by itself, then set aside and tried again.
    for (int mode = 1; mode <= 2; ++mode) {
        set("mode", mode); assert(run(out, sizeof(out), "shrink", size, id)); assert(get("requests", 0) == (uint64_t)mode);
        assert(run(out, sizeof(out), "shrink", size, id)); assert(get("requests", 0) == (uint64_t)mode);
        PLAN(); HAS("\"state\":\"original\""); HAS("\"shrinkAvailable\":false"); HAS("\"shrinkRunning\":false"); HAS("\"retryAvailable\":true");
        if (mode == 1) { char e[32]; snprintf(e, sizeof(e), "\"lastErrno\":%d", EAGAIN); HAS(e); }
        assert(!run(out, sizeof(out), "retire-shrink", size, "")); PLAN(); HAS("\"shrinkAvailable\":true");
    }
    // Slow, and a second try meanwhile: seen as running, never set aside, no second request.
    set("mode", 4); char cmd[1600]; snprintf(cmd, sizeof(cmd), "'%s' '%s' shrink %s %s > '%s/slow' 2>&1 &", self, dir_path, size, id, dir_path); assert(!system(cmd));
    usleep(700000); PLAN(); HAS("\"shrinkRunning\":true"); HAS("\"retryAvailable\":false");
    assert(run(out, sizeof(out), "retire-shrink", size, "")); HAS("still running");
    assert(run(out, sizeof(out), "shrink", size, id)); sleep(2);
    assert(get("requests", 0) == 3); PLAN(); HAS("\"state\":\"shrunk\""); HAS("\"shrinkRunning\":false"); HAS("\"state\":\"verified\"");
    assert(!run(out, sizeof(out), "verify-shrink", size, id)); HAS("\"matches\":true");
    assert(run(out, sizeof(out), "retire-shrink", size, ""));       // a finished one is never set aside
    // The phone restarts right after the shrink: found and verified, without another request.
    set("fs", N42_DATA_BYTES); assert(!run(out, sizeof(out), "retire-shrink", size, "")); set("mode", 3);
    assert(run(out, sizeof(out), "shrink", size, id)); PLAN(); HAS("\"state\":\"shrunk\"");
    assert(!run(out, sizeof(out), "verify-shrink", size, id)); HAS("\"matches\":true"); assert(get("requests", 0) == 4);
    // Three ended tries are the most.
    set("fs", N42_DATA_BYTES); assert(run(out, sizeof(out), "retire-shrink", size, "")); HAS("Three shrinks ended");
    PLAN(); HAS("\"retryAvailable\":false"); HAS("\"endedTries\":3");
    puts("N41 simulated shrinks passed");
    return 0;
}
