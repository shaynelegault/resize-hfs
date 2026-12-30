// SPDX-License-Identifier: MIT
// The iPhone 5 GSM (N41) profile on saved headers: test-n41 ORIGINAL RELEASED INSTALLED...
#include "n42.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void put_be32(unsigned char *p, uint32_t v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }
static void volume(struct n42_snapshot *s, uint64_t bytes, uint64_t used) {
    unsigned char *h = s->h.hfs;
    memset(h, 0, 512);
    h[0] = 'H'; h[1] = 'X'; h[3] = 5; h[4] = 0x40; h[6] = 0x20; h[104] = 1;
    put_be32(h + 40, N42_BLOCK); put_be32(h + 44, bytes / N42_BLOCK); put_be32(h + 48, (bytes - used) / N42_BLOCK);
    memcpy(s->h.fs_alternate, h, 512); memcpy(s->h.provider_alternate, h, 512);
    s->filesystem_bytes = bytes; s->free_bytes = s->avail_bytes = bytes - used;
}
static void load(struct n42_snapshot *s, const char *path) {
    memset(s, 0, sizeof(*s));
    FILE *f = fopen(path, "rb");
    assert(f && fread(s->h.primary, 1, N42_BLOCK, f) == N42_BLOCK && !fclose(f));
    memcpy(s->h.backup, s->h.primary, N42_BLOCK);
    s->provider_bytes = n42_lwvm_data_bytes(s->h.primary);
    volume(s, s->provider_bytes, UINT64_C(1) << 30);
}
static void seal(struct n42_snapshot *s) {
    n42_put_le(s->h.primary + 44, n42_lwvm_crc(s->h.primary), 4);
    memcpy(s->h.backup, s->h.primary, N42_BLOCK);
}

int main(int argc, char **argv) {
    const uint64_t target = UINT64_C(3) << 30;
    const char *why = NULL;
    assert(argc >= 4);
    struct n42_snapshot original, released, s;
    load(&original, argv[1]); load(&released, argv[2]);
    assert(original.provider_bytes == N42_DATA_BYTES);
    assert(n42_check(&original, target, &why) == N42_ORIGINAL && n42_check_plan(&original, target, &why) == N42_ORIGINAL);
    // What iOS leaves after the shrink, and what the installer writes after it.
    s = original; volume(&s, target, UINT64_C(1) << 30);
    assert(n42_check(&s, target, &why) == N42_SHRUNK && n42_check_plan(&s, target, &why) == N42_SHRUNK);
    unsigned char after[N42_BLOCK];
    assert(n42_release_header(original.h.primary, target, after, &why));
    assert(n42_le(after + 0x280 + 40, 8) == n42_le(released.h.primary + 0x280 + 40, 8));
    assert(n42_check_plan(&released, target, &why) == N42_RELEASED);
    // Room made before: with Linux behind Data, of any size. Only the read-only plan takes it.
    for (int i = 3; i < argc; ++i) {
        load(&s, argv[i]);
        assert(n42_check_plan(&s, target, &why) == N42_RELEASED);
        assert(n42_check(&s, target, &why) == N42_INVALID);
        // Data's filesystem and entry disagree: never "released".
        s.filesystem_bytes += N42_BLOCK;
        assert(n42_check_plan(&s, target, &why) == N42_INVALID);
    }
    // Every single damaged byte of the original table is refused, resealed or not.
    unsigned refused = 0, kept = 0;
    for (size_t i = 0; i < N42_BLOCK; ++i) {
        s = original; s.h.primary[i] ^= 0x41;
        assert(n42_check_plan(&s, target, &why) == N42_INVALID);          // the copies differ
        memcpy(s.h.backup, s.h.primary, N42_BLOCK);
        assert(n42_check_plan(&s, target, &why) == N42_INVALID);          // the checksum differs
        seal(&s);
        if (n42_check(&s, target, &why) == N42_INVALID) ++refused;
        else {                                                            // only identities may change
            assert(i >= 16 && i < 0x2a0 && (i < 32 || (i >= 44 && i < 48) || (i >= 0x210 && i < 0x220) || i >= 0x290));
            ++kept;
        }
    }
    // Too full, and sizes that aren't whole chunks.
    assert(n42_target_ok(target, target - N42_MIN_HEADROOM, &why));
    assert(!n42_target_ok(target, target - N42_MIN_HEADROOM + 1, &why));
    assert(!n42_target_ok(target + N42_BLOCK, 0, &why) && !n42_target_ok(N42_DATA_BYTES, 0, &why));
    printf("N41 saved-header tests passed (%u damaged tables refused, %u identity bytes free)\n", refused, kept);
    return 0;
}
