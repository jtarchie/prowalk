// The Go runtime pieces the port leans on, so ported code reads like the Go it came from.
#ifndef PROWALK_CORE_H
#define PROWALK_CORE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// ---------- geometry and pixels (Go's image.Point, image.Rectangle, color.RGBA, *image.RGBA) ----------

typedef struct {
    uint8_t r, g, b, a;
} Color;

typedef struct {
    int x, y;
} Point;

typedef struct {
    Point min, max; // half-open, like Go
} Rect;

static inline Point pt(int x, int y) { return (Point){x, y}; }
static inline Rect rect(int x0, int y0, int x1, int y1) { return (Rect){{x0, y0}, {x1, y1}}; }
static inline int rect_dx(Rect r) { return r.max.x - r.min.x; }
static inline int rect_dy(Rect r) { return r.max.y - r.min.y; }
static inline bool pt_in(Point p, Rect r) { return r.min.x <= p.x && p.x < r.max.x && r.min.y <= p.y && p.y < r.max.y; }

// Image is Go's *image.RGBA: 4 bytes a pixel, row-major, stride in bytes.
typedef struct {
    uint8_t *pix;
    int stride;
    Rect rect;
} Image;

Image *image_new(Rect r); // zeroed (transparent black)
void image_free(Image *img);
static inline size_t image_off(const Image *img, int x, int y) {
    return (size_t)(y - img->rect.min.y) * (size_t)img->stride + (size_t)(x - img->rect.min.x) * 4;
}
static inline Color image_at(const Image *img, int x, int y) { // RGBAAt: out of bounds is transparent
    if (!pt_in(pt(x, y), img->rect)) {
        return (Color){0, 0, 0, 0};
    }
    const uint8_t *p = img->pix + image_off(img, x, y);
    return (Color){p[0], p[1], p[2], p[3]};
}
static inline void image_set(Image *img, int x, int y, Color c) { // SetRGBA: out of bounds is ignored
    if (!pt_in(pt(x, y), img->rect)) {
        return;
    }
    uint8_t *p = img->pix + image_off(img, x, y);
    p[0] = c.r;
    p[1] = c.g;
    p[2] = c.b;
    p[3] = c.a;
}
void image_clear(Image *img, Color c);

// ---------- Go-isms ----------

static inline int imin(int a, int b) { return a < b ? a : b; }
static inline int imax(int a, int b) { return a > b ? a : b; }
static inline int iabs(int a) { return a < 0 ? -a : a; }
static inline int iclamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static inline double fmin2(double a, double b) { return a < b ? a : b; } // Go's min(a, b) for non-NaN floats
static inline double fmax2(double a, double b) { return a > b ? a : b; }
static inline double fclamp(double v, double lo, double hi) { return v < lo ? lo : v > hi ? hi : v; }
// Go's float→int conversion truncates toward zero; C does too, but out-of-range is UB in C, so saturate.
int f2i(double v);
// uint8(float) the way Go on arm64 does it: truncate, then saturate into 0..255.
uint8_t f2u8(double v);
static inline int floor_div(int a, int b) { return (a >= 0) ? a / b : -((-a + b - 1) / b); }

void *xmalloc(size_t n); // aborts on out-of-memory: losing the walk to a NULL deref is worse
void *xcalloc(size_t count, size_t size);
void *xrealloc(void *p, size_t n);
char *xstrdup(const char *s);

// ---------- random numbers: bit-for-bit Go math/rand/v2 rand.New(rand.NewPCG(s1, s2)) ----------

typedef struct {
    uint64_t hi, lo;
} Rand;

static inline Rand rand_pcg(uint64_t seed1, uint64_t seed2) { return (Rand){seed1, seed2}; }
uint64_t rand_uint64(Rand *r);
double rand_float64(Rand *r);  // [0,1)
int rand_intn(Rand *r, int n); // [0,n); n must be > 0

// ---------- vectors: VEC(T) is Go's []T ----------

#define VEC(T)                                                                                                         \
    struct {                                                                                                           \
        T *data;                                                                                                       \
        int len, cap;                                                                                                  \
    }
#define vec_reserve(v, n)                                                                                              \
    do {                                                                                                               \
        if ((n) > (v)->cap) {                                                                                          \
            int nc_ = (v)->cap ? (v)->cap * 2 : 8;                                                                     \
            while (nc_ < (n))                                                                                          \
                nc_ *= 2;                                                                                              \
            (v)->data = xrealloc((v)->data, (size_t)nc_ * sizeof(*(v)->data));                                         \
            (v)->cap = nc_;                                                                                            \
        }                                                                                                              \
    } while (0)
#define vec_push(v, x)                                                                                                 \
    do {                                                                                                               \
        vec_reserve((v), (v)->len + 1);                                                                                \
        (v)->data[(v)->len++] = (x);                                                                                   \
    } while (0)
#define vec_clear(v) ((v)->len = 0)
#define vec_free(v)                                                                                                    \
    do {                                                                                                               \
        free((v)->data);                                                                                               \
        (v)->data = NULL;                                                                                              \
        (v)->len = (v)->cap = 0;                                                                                       \
    } while (0)

// Go's map[K]V; keys compare by memcmp, so zero any padding in a key struct before use.

typedef struct {
    size_t ksize, vsize, cap, len;
    uint8_t *slots; // per slot: 1 used byte, then key, then value (each aligned to 8)
} Map;

void map_init(Map *m, size_t ksize, size_t vsize);
void map_free(Map *m);
void *map_get(const Map *m, const void *key);         // value, or NULL
void *map_put(Map *m, const void *key, bool *is_new); // value slot (zeroed when new); is_new may be NULL
bool map_del(Map *m, const void *key);
void map_clear(Map *m);
bool map_used(const Map *m, size_t i);
void *map_key(const Map *m, size_t i);
void *map_val(const Map *m, size_t i);

// ---------- threads ----------

int num_cpu(void);
// A WaitGroup over goroutines; with one CPU or a single-threaded web build it runs inline.
void parallel_for(int n, void (*fn)(void *ctx, int i), void *ctx);
// go_spawn starts a detached thread running fn(ctx) for the life of the program (Go's `go func()`).
void go_spawn(void (*fn)(void *ctx), void *ctx);
bool threads_available(void);

// Chan is a bounded channel of fixed-size items: Go's make(chan T, cap).
typedef struct Chan Chan;
Chan *chan_new(size_t item_size, int cap);
void chan_free(Chan *c);                       // only once no thread can still touch it
bool chan_try_send(Chan *c, const void *item); // select { case c <- x: default: }
void chan_send(Chan *c, const void *item);     // blocks while full
bool chan_try_recv(Chan *c, void *item);       // select { case x := <-c: default: }
void chan_recv(Chan *c, void *item);           // blocks while empty

// Mutex is sync.Mutex.
typedef struct Mutex Mutex;
Mutex *mutex_new(void);
void mutex_free(Mutex *m);
void mutex_lock(Mutex *m);
void mutex_unlock(Mutex *m);

// ---------- clock ----------
double now_seconds(void); // monotonic

#endif
