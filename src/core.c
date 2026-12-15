#include "core.h"

#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

void *xmalloc(size_t n) {
    void *p = malloc(n ? n : 1);
    if (!p) {
        fputs("prowalk: out of memory\n", stderr);
        abort();
    }
    return p;
}

void *xcalloc(size_t count, size_t size) {
    void *p = calloc(count ? count : 1, size ? size : 1);
    if (!p) {
        fputs("prowalk: out of memory\n", stderr);
        abort();
    }
    return p;
}

void *xrealloc(void *p, size_t n) {
    void *q = realloc(p, n ? n : 1);
    if (!q) {
        fputs("prowalk: out of memory\n", stderr);
        abort();
    }
    return q;
}

char *xstrdup(const char *s) {
    size_t n = strlen(s) + 1;
    char *d = xmalloc(n);
    memcpy(d, s, n);
    return d;
}

int f2i(double v) {
    if (v != v) {
        return 0;
    }
    if (v >= 2147483647.0) {
        return 2147483647;
    }
    if (v <= -2147483648.0) {
        return -2147483647 - 1;
    }
    return (int)v;
}

uint8_t f2u8(double v) {
    if (!(v > 0)) {
        return 0;
    }
    if (v >= 255.0) {
        return 255;
    }
    return (uint8_t)v;
}

Image *image_new(Rect r) {
    Image *img = xmalloc(sizeof *img);
    img->rect = r;
    img->stride = 4 * rect_dx(r);
    img->pix = xcalloc((size_t)img->stride * (size_t)rect_dy(r), 1);
    return img;
}

void image_free(Image *img) {
    if (img) {
        free(img->pix);
        free(img);
    }
}

void image_clear(Image *img, Color c) {
    size_t n = (size_t)rect_dx(img->rect) * (size_t)rect_dy(img->rect);
    for (size_t i = 0; i < n; i++) {
        memcpy(img->pix + i * 4, &c, 4);
    }
}

// ---------- PCG-DXSM exactly as math/rand/v2 ----------

static inline void mul64(uint64_t a, uint64_t b, uint64_t *hi, uint64_t *lo) {
    __uint128_t p = (__uint128_t)a * b;
    hi[0] = (uint64_t)(p >> 64);
    lo[0] = (uint64_t)p;
}

uint64_t rand_uint64(Rand *r) {
    const uint64_t mulHi = 2549297995355413924ULL, mulLo = 4865540595714422341ULL;
    const uint64_t incHi = 6364136223846793005ULL, incLo = 1442695040888963407ULL;
    uint64_t hi, lo;
    mul64(r->lo, mulLo, &hi, &lo);
    hi += r->hi * mulLo + r->lo * mulHi;
    uint64_t nlo = lo + incLo;
    uint64_t c = nlo < lo;
    hi = hi + incHi + c;
    r->lo = nlo;
    r->hi = hi;
    lo = nlo;
    const uint64_t cheapMul = 0xda942042e4dd58b5ULL;
    hi ^= hi >> 32;
    hi *= cheapMul;
    hi ^= hi >> 48;
    hi *= (lo | 1);
    return hi;
}

double rand_float64(Rand *r) { return (double)(rand_uint64(r) << 11 >> 11) / 9007199254740992.0; }

int rand_intn(Rand *r, int n) {
    if (n <= 0) {
        fputs("prowalk: invalid argument to rand_intn\n", stderr);
        abort();
    }
    uint64_t un = (uint64_t)n;
    if ((un & (un - 1)) == 0) {
        return (int)(rand_uint64(r) & (un - 1));
    }
    uint64_t hi, lo;
    mul64(rand_uint64(r), un, &hi, &lo);
    if (lo < un) {
        uint64_t thresh = (0 - un) % un;
        while (lo < thresh) {
            mul64(rand_uint64(r), un, &hi, &lo);
        }
    }
    return (int)hi;
}

// ---------- map: linear probing with backward-shift deletion, so no tombstones pile up ----------

static size_t align8(size_t n) { return (n + 7) & ~(size_t)7; }
static size_t slot_size(const Map *m) { return 8 + align8(m->ksize) + align8(m->vsize); }
static uint8_t *slot(const Map *m, size_t i) { return m->slots + i * slot_size(m); }

static uint64_t hash_bytes(const void *key, size_t n) {
    const uint8_t *p = key;
    uint64_t h = 0xcbf29ce484222325ULL;
    for (size_t i = 0; i < n; i++) {
        h = (h ^ p[i]) * 0x100000001b3ULL;
    }
    h ^= h >> 31;
    h *= 0x9e3779b97f4a7c15ULL;
    return h ^ (h >> 29);
}

void map_init(Map *m, size_t ksize, size_t vsize) { *m = (Map){.ksize = ksize, .vsize = vsize}; }

void map_free(Map *m) {
    free(m->slots);
    m->slots = NULL;
    m->cap = m->len = 0;
}

bool map_used(const Map *m, size_t i) { return slot(m, i)[0] != 0; }
void *map_key(const Map *m, size_t i) { return slot(m, i) + 8; }
void *map_val(const Map *m, size_t i) { return slot(m, i) + 8 + align8(m->ksize); }

static size_t find(const Map *m, const void *key, bool *found) {
    size_t i = (size_t)hash_bytes(key, m->ksize) & (m->cap - 1);
    for (;;) {
        uint8_t *s = slot(m, i);
        if (!s[0]) {
            *found = false;
            return i;
        }
        if (memcmp(s + 8, key, m->ksize) == 0) {
            *found = true;
            return i;
        }
        i = (i + 1) & (m->cap - 1);
    }
}

void *map_get(const Map *m, const void *key) {
    if (m->len == 0) {
        return NULL;
    }
    bool found;
    size_t i = find(m, key, &found);
    return found ? map_val(m, i) : NULL;
}

static void grow(Map *m) {
    size_t oc = m->cap;
    uint8_t *old = m->slots;
    m->cap = oc ? oc * 2 : 16;
    m->slots = xcalloc(m->cap, slot_size(m));
    m->len = 0;
    for (size_t i = 0; i < oc; i++) {
        uint8_t *s = old + i * slot_size(m);
        if (s[0]) {
            void *v = map_put(m, s + 8, NULL);
            memcpy(v, s + 8 + align8(m->ksize), m->vsize);
        }
    }
    free(old);
}

void *map_put(Map *m, const void *key, bool *is_new) {
    if ((m->len + 1) * 4 > m->cap * 3) {
        grow(m);
    }
    bool found;
    size_t i = find(m, key, &found);
    uint8_t *s = slot(m, i);
    if (!found) {
        s[0] = 1;
        memcpy(s + 8, key, m->ksize);
        memset(s + 8 + align8(m->ksize), 0, m->vsize);
        m->len++;
    }
    if (is_new) {
        *is_new = !found;
    }
    return s + 8 + align8(m->ksize);
}

bool map_del(Map *m, const void *key) {
    if (m->len == 0) {
        return false;
    }
    bool found;
    size_t i = find(m, key, &found);
    if (!found) {
        return false;
    }
    size_t mask = m->cap - 1, ss = slot_size(m);
    size_t j = i;
    for (;;) {
        j = (j + 1) & mask;
        uint8_t *sj = slot(m, j);
        if (!sj[0]) {
            break;
        }
        size_t home = (size_t)hash_bytes(sj + 8, m->ksize) & mask;
        bool between = (i <= j) ? (i < home && home <= j) : (i < home || home <= j);
        if (!between) {
            memcpy(slot(m, i), sj, ss);
            i = j;
        }
    }
    memset(slot(m, i), 0, ss);
    m->len--;
    return true;
}

void map_clear(Map *m) {
    if (m->slots) {
        memset(m->slots, 0, m->cap * slot_size(m));
    }
    m->len = 0;
}

// ---------- threads ----------

#if defined(__EMSCRIPTEN__) && !defined(__EMSCRIPTEN_PTHREADS__)
#define NO_THREADS 1
#endif

int num_cpu(void) {
#ifdef NO_THREADS
    return 1;
#else
    // asked several times a frame, and in a browser each sysconf is a call out to JavaScript
    static _Atomic int known;
    int got = atomic_load_explicit(&known, memory_order_relaxed);
    if (got > 0) {
        return got;
    }
    long n = sysconf(_SC_NPROCESSORS_ONLN);
#ifdef __EMSCRIPTEN__
    // a browser's workers are made before the first frame (PTHREAD_POOL_SIZE), so the count has a ceiling
    n = n > 8 ? 8 : n;
#endif
    got = n < 1 ? 1 : (int)n;
    atomic_store_explicit(&known, got, memory_order_relaxed);
    return got;
#endif
}

bool threads_available(void) {
#ifdef NO_THREADS
    return false;
#else
    return true;
#endif
}

#ifdef NO_THREADS

void parallel_for(int n, void (*fn)(void *ctx, int i), void *ctx) {
    for (int i = 0; i < n; i++) {
        fn(ctx, i);
    }
}

void go_spawn(void (*fn)(void *ctx), void *ctx) {
    (void)fn;
    (void)ctx;
    fputs("prowalk: go_spawn without threads\n", stderr);
    abort();
}

struct Mutex {
    int unused;
};
Mutex *mutex_new(void) { return xcalloc(1, sizeof(Mutex)); }
void mutex_free(Mutex *m) { free(m); }
void mutex_lock(Mutex *m) { (void)m; }
void mutex_unlock(Mutex *m) { (void)m; }

#else

struct Mutex {
    pthread_mutex_t mu;
};
Mutex *mutex_new(void) {
    Mutex *m = xmalloc(sizeof *m);
    pthread_mutex_init(&m->mu, NULL);
    return m;
}
void mutex_free(Mutex *m) {
    if (!m) {
        return;
    }
    pthread_mutex_destroy(&m->mu);
    free(m);
}
void mutex_lock(Mutex *m) { pthread_mutex_lock(&m->mu); }
void mutex_unlock(Mutex *m) { pthread_mutex_unlock(&m->mu); }

// A fixed pool whose workers pull indices off a shared counter, so fast cores take the slack of slow ones.
typedef struct {
    pthread_mutex_t mu;
    pthread_cond_t work, done;
    void (*fn)(void *ctx, int i);
    void *ctx;
    int n, next, finished, gen, nworkers;
} Pool;

static Pool pool;
static pthread_once_t pool_once = PTHREAD_ONCE_INIT;
static _Thread_local bool in_pool;

static void *pool_worker(void *arg) {
    (void)arg;
    in_pool = true;
    int seen = 0;
    pthread_mutex_lock(&pool.mu);
    for (;;) {
        while (pool.gen == seen) {
            pthread_cond_wait(&pool.work, &pool.mu);
        }
        seen = pool.gen;
        while (pool.next < pool.n) {
            int i = pool.next++;
            void (*fn)(void *, int) = pool.fn;
            void *ctx = pool.ctx;
            pthread_mutex_unlock(&pool.mu);
            fn(ctx, i);
            pthread_mutex_lock(&pool.mu);
            if (++pool.finished == pool.n) {
                pthread_cond_signal(&pool.done);
            }
        }
    }
    return NULL;
}

static void pool_start(void) {
    pthread_mutex_init(&pool.mu, NULL);
    pthread_cond_init(&pool.work, NULL);
    pthread_cond_init(&pool.done, NULL);
    pool.nworkers = num_cpu() - 1; // the caller works too
    for (int i = 0; i < pool.nworkers; i++) {
        pthread_t t;
        pthread_create(&t, NULL, pool_worker, NULL);
        pthread_detach(t);
    }
}

static pthread_mutex_t pf_serial = PTHREAD_MUTEX_INITIALIZER;

void parallel_for(int n, void (*fn)(void *ctx, int i), void *ctx) {
    if (n <= 0) {
        return;
    }
    pthread_once(&pool_once, pool_start);
    // nested or concurrent callers (a baker thread, say) run inline rather than queue behind a frame
    if (pool.nworkers == 0 || n == 1 || in_pool || pthread_mutex_trylock(&pf_serial) != 0) {
        for (int i = 0; i < n; i++) {
            fn(ctx, i);
        }
        return;
    }
    pthread_mutex_lock(&pool.mu);
    pool.fn = fn;
    pool.ctx = ctx;
    pool.n = n;
    pool.next = 0;
    pool.finished = 0;
    pool.gen++;
    pthread_cond_broadcast(&pool.work);
    in_pool = true;
    while (pool.next < pool.n) {
        int i = pool.next++;
        pthread_mutex_unlock(&pool.mu);
        fn(ctx, i);
        pthread_mutex_lock(&pool.mu);
        pool.finished++;
    }
    in_pool = false;
    while (pool.finished < pool.n) {
        pthread_cond_wait(&pool.done, &pool.mu);
    }
    pthread_mutex_unlock(&pool.mu);
    pthread_mutex_unlock(&pf_serial);
}

typedef struct {
    void (*fn)(void *ctx);
    void *ctx;
} Spawn;

static void *spawn_main(void *arg) {
    Spawn s = *(Spawn *)arg;
    free(arg);
    s.fn(s.ctx);
    return NULL;
}

void go_spawn(void (*fn)(void *ctx), void *ctx) {
    Spawn *s = xmalloc(sizeof *s);
    *s = (Spawn){fn, ctx};
    pthread_t t;
    if (pthread_create(&t, NULL, spawn_main, s) != 0) {
        fputs("prowalk: could not start a thread\n", stderr);
        abort();
    }
    pthread_detach(t);
}

#endif

// ---------- channels ----------

struct Chan {
    Mutex *mu;
#ifndef NO_THREADS
    pthread_cond_t not_full, not_empty;
#endif
    size_t item;
    int cap, head, len;
    uint8_t *buf;
};

Chan *chan_new(size_t item_size, int cap) {
    Chan *c = xcalloc(1, sizeof *c);
    c->mu = mutex_new();
#ifndef NO_THREADS
    pthread_cond_init(&c->not_full, NULL);
    pthread_cond_init(&c->not_empty, NULL);
#endif
    c->item = item_size;
    c->cap = cap;
    c->buf = xcalloc((size_t)cap, item_size);
    return c;
}

void chan_free(Chan *c) {
    if (!c) {
        return;
    }
#ifndef NO_THREADS
    pthread_cond_destroy(&c->not_full);
    pthread_cond_destroy(&c->not_empty);
#endif
    mutex_free(c->mu);
    free(c->buf);
    free(c);
}

static void put(Chan *c, const void *item) {
    memcpy(c->buf + (size_t)((c->head + c->len) % c->cap) * c->item, item, c->item);
    c->len++;
}

static void take(Chan *c, void *item) {
    memcpy(item, c->buf + (size_t)c->head * c->item, c->item);
    c->head = (c->head + 1) % c->cap;
    c->len--;
}

bool chan_try_send(Chan *c, const void *item) {
    mutex_lock(c->mu);
    bool ok = c->len < c->cap;
    if (ok) {
        put(c, item);
#ifndef NO_THREADS
        pthread_cond_signal(&c->not_empty);
#endif
    }
    mutex_unlock(c->mu);
    return ok;
}

bool chan_try_recv(Chan *c, void *item) {
    mutex_lock(c->mu);
    bool ok = c->len > 0;
    if (ok) {
        take(c, item);
#ifndef NO_THREADS
        pthread_cond_signal(&c->not_full);
#endif
    }
    mutex_unlock(c->mu);
    return ok;
}

#ifndef NO_THREADS
void chan_send(Chan *c, const void *item) {
    mutex_lock(c->mu);
    while (c->len == c->cap) {
        pthread_cond_wait(&c->not_full, &c->mu->mu);
    }
    put(c, item);
    pthread_cond_signal(&c->not_empty);
    mutex_unlock(c->mu);
}

void chan_recv(Chan *c, void *item) {
    mutex_lock(c->mu);
    while (c->len == 0) {
        pthread_cond_wait(&c->not_empty, &c->mu->mu);
    }
    take(c, item);
    pthread_cond_signal(&c->not_full);
    mutex_unlock(c->mu);
}
#else
void chan_send(Chan *c, const void *item) {
    if (!chan_try_send(c, item)) {
        fputs("prowalk: chan_send would block forever without threads\n", stderr);
        abort();
    }
}
void chan_recv(Chan *c, void *item) {
    if (!chan_try_recv(c, item)) {
        fputs("prowalk: chan_recv would block forever without threads\n", stderr);
        abort();
    }
}
#endif

double now_seconds(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}
