#include "core.h"
#include "test.h"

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
    chan_free(c);
}

int main(void) {
    RUN(test_map);
    RUN(test_parallel_for);
    RUN(test_chan);
    return TEST_END();
}
