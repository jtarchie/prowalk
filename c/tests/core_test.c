#include "core.h"
#include "test.h"

static void test_rand_matches_go(void) {
    FILE *f = golden_open("core/rand.txt");
    const uint64_t seeds[3][2] = {{1, 2}, {42, 77}, {0xdeadbeef, 5}};
    for (int s = 0; s < 3; s++) {
        Rand r = rand_pcg(seeds[s][0], seeds[s][1]);
        for (int i = 0; i < 50; i++) {
            double fv = rand_float64(&r);
            CHECK(fv == golden_f(f), "float64 seed %d step %d", s, i);
            CHECK(rand_intn(&r, 7) == golden_i(f), "intn(7) seed %d step %d", s, i);
            CHECK(rand_intn(&r, 1000003) == golden_i(f), "intn(1000003) seed %d step %d", s, i);
            CHECK(rand_intn(&r, 64) == golden_i(f), "intn(64) seed %d step %d", s, i);
        }
    }
    fclose(f);
}

static void test_map(void) {
    Map m;
    map_init(&m, sizeof(int64_t), sizeof(int));
    for (int64_t k = -500; k < 500; k++) {
        int *v = map_put(&m, &k, NULL);
        v[0] = (int)k * 2;
    }
    CHECK(m.len == 1000, "len %zu", m.len);
    for (int64_t k = -500; k < 500; k += 2) {
        CHECK(map_del(&m, &k), "del %lld", (long long)k);
    }
    for (int64_t k = -500; k < 500; k++) {
        int *v = map_get(&m, &k);
        CHECK((k % 2 == 0) == (v == NULL), "get %lld", (long long)k);
        if (v) {
            CHECK(v[0] == (int)k * 2, "value %lld", (long long)k);
        }
    }
    map_free(&m);
}

typedef struct {
    int hits[1000];
} PF;

static void pf_body(void *ctx, int i) { ((PF *)ctx)->hits[i]++; }

static void test_parallel_for(void) {
    static PF pf;
    parallel_for(1000, pf_body, &pf);
    parallel_for(1000, pf_body, &pf);
    for (int i = 0; i < 1000; i++) {
        CHECK(pf.hits[i] == 2, "index %d ran %d times", i, pf.hits[i]);
    }
}

static void test_chan(void) {
    Chan *c = chan_new(sizeof(int), 2);
    int a = 1, b = 2, x = 3, out = 0;
    CHECK(chan_try_send(c, &a), "send 1");
    CHECK(chan_try_send(c, &b), "send 2");
    CHECK(!chan_try_send(c, &x), "full");
    CHECK(chan_try_recv(c, &out) && out == 1, "fifo %d", out);
    CHECK(chan_try_recv(c, &out) && out == 2, "fifo %d", out);
    CHECK(!chan_try_recv(c, &out), "empty");
}

int main(void) {
    RUN(test_rand_matches_go);
    RUN(test_map);
    RUN(test_parallel_for);
    RUN(test_chan);
    return TEST_END();
}
