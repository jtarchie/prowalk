#include "game_internal.h"

#include <errno.h>
#include <inttypes.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

// Snapshot records where the walk is; out on the water it records the nearest dry ground, so a resume never starts in a
// lake.
static void nearestDry(Game *g, double x0, double y0, double *ox, double *oy) {
    for (int ri = 4; ri < 4000; ri += 4) {
        double r = (double)ri;
        for (int ai = 0; (double)ai * (4 / r) < 2 * M_PI; ai++) {
            double a = (double)ai * (4 / r);
            double x = r * cos(a) + x0, y = r * sin(a) + y0;
            if (world_World_Depth(g->World, x, y) < 0) {
                ox[0] = x;
                oy[0] = y;
                return;
            }
        }
    }
    ox[0] = x0;
    oy[0] = y0;
}

GameSave game_Game_Snapshot(Game *g) {
    double x = g->Player.X, y = g->Player.Y;
    if (world_World_Depth(g->World, x, y) > 0) {
        nearestDry(g, x, y, &x, &y);
    }
    GameSave s = {
        .Seed = g->World->Seed, .X = x, .Y = y, .Day = g->Sky->Day, .Weather = g->Sky->Target, .View = g->View};
    s.Moment = g->Moments.Seen;
    s.MomentCool = g->Moments.Cool;
    if (g->boat != NULL) {
        const GameBoat *b = g->boat;
        s.HasBoat = true;
        s.Boat = (GameKept){.HomeX = b->home.WX, .HomeY = b->home.WY, .HomeVar = b->home.Var, .X = b->X, .Y = b->Y};
    }
    s.NDogs = g->nknown;
    for (int i = 0; i < g->nknown; i++) {
        s.Dogs[i] = (GameKept){.HomeX = g->known[i].WX, .HomeY = g->known[i].WY, .HomeVar = g->known[i].Var};
    }
    if (g->dog != NULL && !g->dog->homeward && !g->dog->greet) {
        const GameDog *d = g->dog;
        s.HasDog = true;
        s.Dog = (GameKept){.HomeX = d->home.WX, .HomeY = d->home.WY, .HomeVar = d->home.Var, .T = d->t};
    }
    return s;
}

// nearestWater is the closest spot a boat floats to (x,y), for beaching it beside the walker.
static void nearestWater(Game *g, double x0, double y0, double *ox, double *oy) {
    for (int ri = 4; ri < 400; ri += 2) {
        double r = (double)ri;
        for (int ai = 0; (double)ai * (2 / r) < 2 * M_PI; ai++) {
            double a = (double)ai * (2 / r);
            double x = r * cos(a) + x0, y = r * sin(a) + y0;
            if (world_World_Depth(g->World, x, y) > game_shoreDepth + 0.3) {
                ox[0] = x;
                oy[0] = y;
                return;
            }
        }
    }
    ox[0] = x0;
    oy[0] = y0;
}

// stranded reports a walker with no way to walk or wade far in any direction.
bool game_Game_stranded(Game *g) {
    const GamePlayer *p = &g->Player;
    for (int ai = 0; (double)ai * (M_PI / 4) < 2 * M_PI; ai++) {
        double a = (double)ai * (M_PI / 4);
        gameXY *path = NULL;
        int n = game_planDetour(g->World, p->X, p->Y, cos(a), sin(a), game_stepDeep, &path, NULL);
        free(path);
        if (n >= 0) {
            return false;
        }
    }
    return true;
}

// Resume starts a game from a save.
Game *game_Resume(GameSave s) {
    Game *g = game_New(s.Seed);
    g->Player.X = s.X;
    g->Player.Y = s.Y;
    g->camX = s.X;
    g->camY = s.Y;
    g->camZ = world_World_Surface(g->World, s.X, s.Y);
    g->Sky->Day = s.Day;
    if (s.View > 0 && s.View < 4) {
        g->View = s.View;
        g->yaw = (double)s.View * M_PI / 2;
    }
    game_Game_settleCamera(g);
    g->Moments.Seen = imax(0, s.Moment);
    g->Moments.Cool = imax(0, imin(game_momentGap, s.MomentCool));
    if (s.Weather >= 0 && s.Weather < game_nweathers) {
        g->Sky->Target = s.Weather;
        g->Sky->Now = game_weathers[s.Weather];
    }
    if (s.HasBoat) {
        g->boat = xcalloc(1, sizeof *g->boat);
        g->boat->home = (WorldThing){.Kind = world_Boat, .WX = s.Boat.HomeX, .WY = s.Boat.HomeY, .Var = s.Boat.HomeVar};
        g->boat->X = s.Boat.X;
        g->boat->Y = s.Boat.Y;
        // ponytail: the heading is not saved; a loaded boat lies bow-right as a moored one does
        g->boat->turn = art_Turns / 4;
    }
    if (g->boat == NULL && game_Game_stranded(g)) {
        // an island with no boat (an older save, say): one is pulled up on the shore, so the walk can go on
        g->boat = xcalloc(1, sizeof *g->boat);
        g->boat->home = (WorldThing){.Kind = world_Boat, .WX = (int)s.X, .WY = (int)s.Y};
        g->boat->turn = art_Turns / 4;
    }
    GameBoat *b = g->boat;
    if (b != NULL && hypot(b->X - s.X, b->Y - s.Y) > game_boatReach - 8) {
        nearestWater(g, s.X, s.Y, &b->X, &b->Y); // we stepped ashore from it, so it is beached beside us
    }
    g->nknown = imax(0, imin(s.NDogs, game_knownDogs));
    for (int i = 0; i < g->nknown; i++) {
        g->known[i] =
            (WorldThing){.Kind = world_Dog, .WX = s.Dogs[i].HomeX, .WY = s.Dogs[i].HomeY, .Var = s.Dogs[i].HomeVar};
    }
    if (s.HasDog) {
        game_Game_adopt(g, (WorldThing){.Kind = world_Dog, .WX = s.Dog.HomeX, .WY = s.Dog.HomeY, .Var = s.Dog.HomeVar});
        g->dog->X = s.X - 20;
        g->dog->Y = s.Y + 4;
        g->dog->t = s.Dog.T;
    }
    return g;
}

// ---------- JSON: Go's encoding/json bytes for this one schema, by hand ----------

// goFloat writes v the way encoding/json does: the shortest round-tripping digits, %f between 1e-6 and 1e21, else %e
// with a bare exponent.
static void goFloat(char *out, size_t n, double v) {
    if (v == 0) {
        snprintf(out, n, "%s", signbit(v) ? "-0" : "0");
        return;
    }
    char e[40];
    for (int p = 1; p <= 17; p++) {
        snprintf(e, sizeof e, "%.*e", p - 1, v);
        if (strtod(e, NULL) == v) {
            break;
        }
    }
    // e is "[-]d.ddde±XX": pull the digits and the decimal exponent
    char digits[24];
    int nd = 0;
    const char *c = e;
    bool neg = c[0] == '-';
    if (neg) {
        c++;
    }
    for (; c[0] != 'e'; c++) {
        if (c[0] != '.') {
            digits[nd++] = c[0];
        }
    }
    int exp10 = (int)strtol(c + 1, NULL, 10);
    while (nd > 1 && digits[nd - 1] == '0') {
        nd--;
    }
    digits[nd] = 0;
    double a = fabs(v);
    char *o = out;
    size_t left = n;
#define EMIT(...)                                                                                                      \
    do {                                                                                                               \
        int w_ = snprintf(o, left, __VA_ARGS__);                                                                       \
        o += w_;                                                                                                       \
        left -= (size_t)w_;                                                                                            \
    } while (0)
    if (neg) {
        EMIT("-");
    }
    if (a < 1e-6 || a >= 1e21) {
        EMIT("%c", digits[0]);
        if (nd > 1) {
            EMIT(".%s", digits + 1);
        }
        EMIT("e%c%d", exp10 < 0 ? '-' : '+', abs(exp10));
        return;
    }
    if (exp10 < 0) {
        EMIT("0.");
        for (int i = 0; i < -exp10 - 1; i++) {
            EMIT("0");
        }
        EMIT("%s", digits);
        return;
    }
    for (int i = 0; i <= exp10; i++) {
        EMIT("%c", i < nd ? digits[i] : '0');
    }
    if (nd > exp10 + 1) {
        EMIT(".%s", digits + exp10 + 1);
    }
#undef EMIT
}

static int keptJSON(char *out, size_t n, const GameKept *k) {
    char x[40], y[40];
    goFloat(x, sizeof x, k->X);
    goFloat(y, sizeof y, k->Y);
    return snprintf(out, n, "{\"HomeX\":%d,\"HomeY\":%d,\"HomeVar\":%" PRIu64 ",\"X\":%s,\"Y\":%s,\"T\":%d}", k->HomeX,
                    k->HomeY, k->HomeVar, x, y, k->T);
}

bool game_MarshalSave(GameSave s, char *buf, size_t n) {
    char x[40], y[40], day[40], boat[256] = "", dog[256] = "", view[24] = "";
    goFloat(x, sizeof x, s.X);
    goFloat(y, sizeof y, s.Y);
    goFloat(day, sizeof day, s.Day);
    if (!isfinite(s.X) || !isfinite(s.Y) || !isfinite(s.Day)) {
        return false; // json.Marshal refuses NaN and Inf too
    }
    if (s.HasBoat) {
        memcpy(boat, ",\"boat\":", 8);
        keptJSON(boat + 8, sizeof boat - 8, &s.Boat);
    }
    if (s.HasDog) {
        memcpy(dog, ",\"dog\":", 7);
        keptJSON(dog + 7, sizeof dog - 7, &s.Dog);
    }
    if (s.View != 0) { // left out in the original view, so older saves and builds read the same bytes
        snprintf(view, sizeof view, ",\"view\":%d", s.View);
    }
    char dogs[game_knownDogs * 80 + 16] = "";
    for (int i = 0, o = 0; i < s.NDogs && i < game_knownDogs; i++) {
        o += snprintf(dogs + o, sizeof dogs - (size_t)o, "%s{\"HomeX\":%d,\"HomeY\":%d,\"HomeVar\":%" PRIu64 "}",
                      i ? "," : ",\"dogs\":[", s.Dogs[i].HomeX, s.Dogs[i].HomeY, s.Dogs[i].HomeVar);
        if (i == s.NDogs - 1 || i == game_knownDogs - 1) {
            snprintf(dogs + o, sizeof dogs - (size_t)o, "]");
        }
    }
    char at[32] = "", moment[48] = "";
    if (s.At > 0) {
        snprintf(at, sizeof at, ",\"at\":%" PRId64, s.At);
    }
    if (s.Moment != 0 || s.MomentCool != 0) { // left out until a moment is seen, as view and at are
        snprintf(moment, sizeof moment, ",\"moment\":%d,\"cool\":%d", s.Moment, s.MomentCool);
    }
    int w = snprintf(buf, n, "{\"seed\":%" PRIu64 ",\"x\":%s,\"y\":%s,\"day\":%s,\"weather\":%d%s%s%s%s%s%s}", s.Seed,
                     x, y, day, s.Weather, boat, dog, view, at, moment, dogs);
    return w > 0 && (size_t)w < n;
}

// WriteSave writes atomically (temp file then rename), so a crash mid-write never loses the last good save.
bool game_WriteSave(const char *path, GameSave s) {
    char dir[1024];
    snprintf(dir, sizeof dir, "%s", path);
    char *slash = strrchr(dir, '/');
    if (slash != NULL && slash != dir) {
        slash[0] = 0;
        for (char *p = dir + 1; p[0]; p++) { // MkdirAll
            if (p[0] == '/') {
                p[0] = 0;
                if (mkdir(dir, 0755) != 0 && errno != EEXIST) {
                    return false;
                }
                p[0] = '/';
            }
        }
        if (mkdir(dir, 0755) != 0 && errno != EEXIST) {
            return false;
        }
    }
    char b[4096];
    if (!game_MarshalSave(s, b, sizeof b)) {
        return false;
    }
    char tmp[1100];
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *f = fopen(tmp, "wb");
    if (f == NULL) {
        return false;
    }
    size_t len = strlen(b);
    bool ok = fwrite(b, 1, len, f) == len;
    ok = (fclose(f) == 0) && ok;
    return ok && rename(tmp, path) == 0;
}

// ---------- a strict little reader: unknown keys are skipped like Go's, anything malformed is refused ----------

typedef struct {
    const char *p, *end;
    int depth;
} parser;

static void ws(parser *ps) {
    while (ps->p < ps->end && (ps->p[0] == ' ' || ps->p[0] == '\t' || ps->p[0] == '\n' || ps->p[0] == '\r')) {
        ps->p++;
    }
}

static bool lit(parser *ps, const char *s) {
    size_t n = strlen(s);
    if ((size_t)(ps->end - ps->p) < n || memcmp(ps->p, s, n) != 0) {
        return false;
    }
    ps->p += n;
    return true;
}

// str reads a string key into out (escapes are refused: no key in this schema needs them, and a skipped one may).
static bool str(parser *ps, char *out, size_t n) {
    if (ps->p >= ps->end || ps->p[0] != '"') {
        return false;
    }
    ps->p++;
    size_t i = 0;
    while (ps->p < ps->end && ps->p[0] != '"') {
        if (ps->p[0] == '\\') {
            if (ps->p + 1 >= ps->end) {
                return false;
            }
            ps->p++;
        } else if ((unsigned char)ps->p[0] < 0x20) {
            return false;
        }
        if (out && i + 1 < n) {
            out[i++] = ps->p[0];
        }
        ps->p++;
    }
    if (ps->p >= ps->end) {
        return false;
    }
    ps->p++;
    if (out) {
        out[i] = 0;
    }
    return true;
}

// number takes a JSON number's text: -?digits(.digits)?([eE][+-]?digits)?
static bool number(parser *ps, char *out, size_t n, bool *integer) {
    const char *s = ps->p;
    if (ps->p < ps->end && ps->p[0] == '-') {
        ps->p++;
    }
    const char *d = ps->p;
    while (ps->p < ps->end && ps->p[0] >= '0' && ps->p[0] <= '9') {
        ps->p++;
    }
    if (ps->p == d || (d[0] == '0' && ps->p - d > 1)) {
        return false;
    }
    integer[0] = true;
    if (ps->p < ps->end && ps->p[0] == '.') {
        integer[0] = false;
        ps->p++;
        const char *f = ps->p;
        while (ps->p < ps->end && ps->p[0] >= '0' && ps->p[0] <= '9') {
            ps->p++;
        }
        if (ps->p == f) {
            return false;
        }
    }
    if (ps->p < ps->end && (ps->p[0] == 'e' || ps->p[0] == 'E')) {
        integer[0] = false;
        ps->p++;
        if (ps->p < ps->end && (ps->p[0] == '+' || ps->p[0] == '-')) {
            ps->p++;
        }
        const char *e = ps->p;
        while (ps->p < ps->end && ps->p[0] >= '0' && ps->p[0] <= '9') {
            ps->p++;
        }
        if (ps->p == e) {
            return false;
        }
    }
    size_t len = (size_t)(ps->p - s);
    if (len + 1 > n) {
        return false;
    }
    memcpy(out, s, len);
    out[len] = 0;
    return true;
}

static bool skipValue(parser *ps) {
    ws(ps);
    if (ps->p >= ps->end || ++ps->depth > 64) {
        return false;
    }
    bool ok = true;
    char c = ps->p[0];
    if (c == '"') {
        ok = str(ps, NULL, 0);
    } else if (c == '{' || c == '[') {
        char close = c == '{' ? '}' : ']';
        ps->p++;
        ws(ps);
        if (ps->p < ps->end && ps->p[0] == close) {
            ps->p++;
        } else {
            for (;;) {
                if (c == '{') {
                    ws(ps);
                    if (!str(ps, NULL, 0)) {
                        return false;
                    }
                    ws(ps);
                    if (!lit(ps, ":")) {
                        return false;
                    }
                }
                if (!skipValue(ps)) {
                    return false;
                }
                ws(ps);
                if (lit(ps, ",")) {
                    continue;
                }
                ok = lit(ps, close == '}' ? "}" : "]");
                break;
            }
        }
    } else if (c == 't' || c == 'f' || c == 'n') {
        ok = lit(ps, "true") || lit(ps, "false") || lit(ps, "null");
    } else {
        char buf[512];
        bool integer;
        ok = number(ps, buf, sizeof buf, &integer);
    }
    ps->depth--;
    return ok;
}

static bool readFloat(parser *ps, double *v) {
    char buf[512];
    bool integer;
    if (!number(ps, buf, sizeof buf, &integer)) {
        return false;
    }
    errno = 0;
    v[0] = strtod(buf, NULL);
    return isfinite(v[0]) && errno != ERANGE; // Go refuses out-of-range floats
}

static bool readU64(parser *ps, uint64_t *v) {
    char buf[64];
    bool integer;
    if (!number(ps, buf, sizeof buf, &integer) || !integer || buf[0] == '-') {
        return false;
    }
    errno = 0;
    unsigned long long u = strtoull(buf, NULL, 10);
    if (errno == ERANGE) {
        return false;
    }
    v[0] = (uint64_t)u;
    return true;
}

static bool readInt(parser *ps, int *v) {
    char buf[64];
    bool integer;
    if (!number(ps, buf, sizeof buf, &integer) || !integer) {
        return false;
    }
    errno = 0;
    long long i = strtoll(buf, NULL, 10);
    if (errno == ERANGE || i < INT_MIN || i > INT_MAX) {
        return false;
    }
    v[0] = (int)i;
    return true;
}

// object walks {"key": value, ...}, handing each key to field, which reads the value or returns false to skip it.
static bool object(parser *ps, bool (*field)(parser *ps, const char *key, void *ctx, bool *bad), void *ctx) {
    ws(ps);
    if (!lit(ps, "{")) {
        return false;
    }
    ws(ps);
    if (lit(ps, "}")) {
        return true;
    }
    for (;;) {
        ws(ps);
        char key[32];
        if (!str(ps, key, sizeof key)) {
            return false;
        }
        ws(ps);
        if (!lit(ps, ":")) {
            return false;
        }
        ws(ps);
        bool bad = false;
        if (!field(ps, key, ctx, &bad) && (bad || !skipValue(ps))) {
            return false;
        }
        ws(ps);
        if (lit(ps, ",")) {
            continue;
        }
        return lit(ps, "}");
    }
}

// Go matches JSON keys to fields case-insensitively.
static bool keptField(parser *ps, const char *key, void *ctx, bool *bad) {
    GameKept *k = ctx;
    bool ok;
    if (strcasecmp(key, "HomeX") == 0) {
        ok = readInt(ps, &k->HomeX);
    } else if (strcasecmp(key, "HomeY") == 0) {
        ok = readInt(ps, &k->HomeY);
    } else if (strcasecmp(key, "HomeVar") == 0) {
        ok = readU64(ps, &k->HomeVar);
    } else if (strcasecmp(key, "X") == 0) {
        ok = readFloat(ps, &k->X);
    } else if (strcasecmp(key, "Y") == 0) {
        ok = readFloat(ps, &k->Y);
    } else if (strcasecmp(key, "T") == 0) {
        ok = readInt(ps, &k->T);
    } else {
        return false;
    }
    bad[0] = !ok;
    return ok;
}

static bool readKept(parser *ps, bool *has, GameKept *k) {
    if (lit(ps, "null")) {
        has[0] = false;
        return true;
    }
    has[0] = true;
    k[0] = (GameKept){0};
    return object(ps, keptField, k);
}

// readDogs takes the list of dogs that know us; past the most we keep, the rest are read and dropped.
static bool readDogs(parser *ps, GameSave *s) {
    s->NDogs = 0;
    if (!lit(ps, "[")) {
        return false;
    }
    ws(ps);
    if (lit(ps, "]")) {
        return true;
    }
    for (;;) {
        ws(ps);
        GameKept k = {0};
        if (!object(ps, keptField, &k)) {
            return false;
        }
        if (s->NDogs < game_knownDogs) {
            s->Dogs[s->NDogs++] = k;
        }
        ws(ps);
        if (lit(ps, ",")) {
            continue;
        }
        return lit(ps, "]");
    }
}

static bool saveField(parser *ps, const char *key, void *ctx, bool *bad) {
    GameSave *s = ctx;
    bool ok;
    if (strcasecmp(key, "seed") == 0) {
        ok = readU64(ps, &s->Seed);
    } else if (strcasecmp(key, "x") == 0) {
        ok = readFloat(ps, &s->X);
    } else if (strcasecmp(key, "y") == 0) {
        ok = readFloat(ps, &s->Y);
    } else if (strcasecmp(key, "day") == 0) {
        ok = readFloat(ps, &s->Day);
    } else if (strcasecmp(key, "weather") == 0) {
        ok = readInt(ps, &s->Weather);
    } else if (strcasecmp(key, "boat") == 0) {
        ok = readKept(ps, &s->HasBoat, &s->Boat);
    } else if (strcasecmp(key, "dog") == 0) {
        ok = readKept(ps, &s->HasDog, &s->Dog);
    } else if (strcasecmp(key, "view") == 0) {
        ok = readInt(ps, &s->View);
    } else if (strcasecmp(key, "moment") == 0) {
        ok = readInt(ps, &s->Moment);
    } else if (strcasecmp(key, "cool") == 0) {
        ok = readInt(ps, &s->MomentCool);
    } else if (strcasecmp(key, "dogs") == 0) {
        ok = readDogs(ps, s);
    } else if (strcasecmp(key, "at") == 0) {
        uint64_t at = 0;
        ok = readU64(ps, &at) && at <= INT64_MAX;
        s->At = (int64_t)at;
    } else {
        return false;
    }
    bad[0] = !ok;
    return ok;
}

bool game_UnmarshalSave(const char *json, size_t len, GameSave *out) {
    parser ps = {json, json + len, 0};
    GameSave s = {0};
    if (!object(&ps, saveField, &s)) {
        return false;
    }
    ws(&ps);
    if (ps.p != ps.end) {
        return false;
    }
    out[0] = s;
    return true;
}

// ReadSave loads a save; a missing or unreadable file just means a fresh walk.
bool game_ReadSave(const char *path, GameSave *out) {
    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        return false;
    }
    char buf[65536]; // a save is a few hundred bytes; anything this big is not one
    size_t n = fread(buf, 1, sizeof buf, f);
    bool whole = feof(f) != 0;
    fclose(f);
    GameSave s;
    if (!whole || !game_UnmarshalSave(buf, n, &s) || s.Seed == 0) {
        return false;
    }
    // positions a walk could never reach would stall Resume's searches; the world is a few million px across at most
    if (fabs(s.X) > 1e9 || fabs(s.Y) > 1e9 || fabs(s.Day) > 1e9 ||
        (s.HasBoat && (fabs(s.Boat.X) > 1e9 || fabs(s.Boat.Y) > 1e9))) {
        return false;
    }
    out[0] = s;
    return true;
}

// SavePath: os.UserConfigDir()/prowalk/save.json, or the page's /save (mirrored to localStorage).
bool game_SavePath(char *buf, size_t n) {
#ifdef __EMSCRIPTEN__
    return snprintf(buf, n, "/save/save.json") < (int)n;
#else
    const char *home = getenv("HOME");
#if defined(__APPLE__)
    if (home == NULL || home[0] == 0) {
        return false;
    }
    int w = snprintf(buf, n, "%s/Library/Application Support/prowalk/save.json", home);
#elif defined(_WIN32)
    const char *app = getenv("AppData");
    if (app == NULL || app[0] == 0) {
        return false;
    }
    int w = snprintf(buf, n, "%s\\prowalk\\save.json", app);
#else
    const char *xdg = getenv("XDG_CONFIG_HOME");
    int w;
    if (xdg != NULL && xdg[0] == '/') {
        w = snprintf(buf, n, "%s/prowalk/save.json", xdg);
    } else if (home != NULL && home[0] != 0) {
        w = snprintf(buf, n, "%s/.config/prowalk/save.json", home);
    } else {
        return false;
    }
#endif
    return w > 0 && (size_t)w < n;
#endif
}
