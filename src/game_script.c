// The behaviour scripts in scripts/: Lua decides, the C structs keep every bit of state, so a reload loses nothing.
#include "game_internal.h"

#include "animals_lua.h" // scripts/*.lua as bytes, made by the Makefile
#include "dog_lua.h"
#include "main_lua.h"
#include "wander_lua.h"

#include <lauxlib.h>
#include <lua.h>
#include <lualib.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

enum {
    budget = 20000000, // VM instructions one call may run: a tick of sixty animals takes about a hundredth of this
    pollEvery = 30,    // ticks between looks at the files' dates
    // ponytail: a loop that first runs away later than this still hangs; watch always if 1.6x slower is affordable
    guardCalls = 600,
    maxKind = 128,
    maxScript = 1 << 20,
    maxHerd = 3, // wake has this many places for companions
    nFiles = 4,
    theAnimals = 1, // the file that path names; the others sit beside it under their own names
};
enum { chAnimals, chDog, chWander, nChars };
#define whole nChars // the error slot for a failure outside any one character

static const char *const charName[nChars] = {"animals", "dog", "wander"};

// One state for the process: characters are only ever stepped from the main thread, and tests step with no Game.
static lua_State *L;
static char path[256] = "scripts/animals.lua";
static char loadErr[128], runErr[nChars + 1][128];
static bool tried;
static int calls, guard;
static unsigned met; // characters stepped since the load: a newcomer's first ticks are watched for endless loops
static time_t seenAt[nFiles];
static off_t seenSize[nFiles];
static gameSpecies cache[maxKind];
static int dogStay = 15 * 60 * 60, dogBye = 90;
static int refWorld, refWalker, refChar[nChars], refCanStand;
static World *curW;
static Game *curG;
static GameActor *const *cur;
static int curN;
static GameDog *curDog;
static GameWander *curWander;

// keep records an error, and says it on stderr the first time.
static void keep(char *into, size_t n, const char *m) {
    m = m == NULL ? "script error" : m;
    if (strncmp(into, m, n - 1) != 0) {
        fprintf(stderr, "script: %s\n", m);
    }
    snprintf(into, n, "%s", m);
}

static void fileName(int i, const char **name, const unsigned char **src, unsigned *len) {
    static const char *const names[nFiles] = {"main.lua", "animals.lua", "dog.lua", "wander.lua"};
    const unsigned char *const srcs[nFiles] = {main_lua, animals_lua, dog_lua, wander_lua};
    const unsigned lens[nFiles] = {main_lua_len, animals_lua_len, dog_lua_len, wander_lua_len};
    name[0] = names[i];
    src[0] = srcs[i];
    len[0] = lens[i];
}

static void filePath(int i, char *out, size_t n) {
    const char *name, *slash = strrchr(path, '/');
    const unsigned char *src;
    unsigned len;
    fileName(i, &name, &src, &len);
    if (i == theAnimals) {
        snprintf(out, n, "%s", path);
    } else {
        snprintf(out, n, "%.*s%s", slash ? (int)(slash - path) + 1 : 0, path, name);
    }
}

// ponytail: a browser has no file, so it always runs the built-in copy; fetch one there if people must edit on the web
static bool loadFile(lua_State *s, int i) {
    char at[512], chunk[64];
    const char *name;
    const unsigned char *src;
    unsigned len;
    fileName(i, &name, &src, &len);
    filePath(i, at, sizeof at);
    FILE *f = fopen(at, "rb");
    if (f == NULL) {
        snprintf(chunk, sizeof chunk, "@%s", name);
        return luaL_loadbuffer(s, (const char *)src, len, chunk) == LUA_OK;
    }
    char *buf = xcalloc(1, maxScript);
    size_t got = fread(buf, 1, maxScript, f);
    fclose(f);
    const char *slash = strrchr(at, '/');
    snprintf(chunk, sizeof chunk, "@%s", slash ? slash + 1 : at); // the bare name: the card for errors is 63 wide
    bool ok = got < maxScript && luaL_loadbuffer(s, buf, got, chunk) == LUA_OK;
    if (got >= maxScript) {
        lua_pushstring(s, "script too big");
    }
    free(buf);
    return ok;
}

static void tooLong(lua_State *s, lua_Debug *ar) {
    (void)ar;
    luaL_error(s, "ran too long: does a loop never end?");
}

// A script fresh from its file runs on a budget, so a loop that never ends becomes an error on a card, not a hang.
static bool run(lua_State *s, int nargs, int nres) {
    if (guard > 0) {
        guard--;
        lua_sethook(s, tooLong, LUA_MASKCOUNT, budget);
    } else {
        lua_sethook(s, NULL, 0, 0);
    }
    return lua_pcall(s, nargs, nres, 0) == LUA_OK; // on failure the message is left on the stack
}

// ---------- what the scripts may ask of the game ----------

static World *world(lua_State *s) {
    if (curW == NULL) {
        luaL_error(s, "the world can only be asked from a tick or can_stand");
    }
    return curW;
}

// num is an argument that must be a real number: the world's lookups turn these into array places.
static double num(lua_State *s, int i) {
    double v = luaL_checknumber(s, i);
    if (!isfinite(v)) {
        luaL_error(s, "argument %d is not a number the game can use (it is %f)", i, v);
    }
    return v;
}

// cell is a landmark's place on the trail grid, which the world hashes: keep it far inside an int.
static int cell(lua_State *s, int i) {
    lua_Integer v = luaL_checkinteger(s, i);
    luaL_argcheck(s, v > -(1 << 24) && v < 1 << 24, i, "is not a place on the trail grid");
    return (int)v;
}

static int l_depth(lua_State *s) {
    double x = num(s, 1), y = num(s, 2);
    lua_pushnumber(s, world_World_Depth(world(s), x, y));
    return 1;
}

static int l_height(lua_State *s) {
    double x = num(s, 1), y = num(s, 2);
    lua_pushnumber(s, world_World_AtF(world(s), x, y, NULL).H);
    return 1;
}

static int l_surface(lua_State *s) {
    double x = num(s, 1), y = num(s, 2);
    lua_pushnumber(s, world_World_Surface(world(s), x, y));
    return 1;
}

static int l_depthSurface(lua_State *s) {
    double x = num(s, 1), y = num(s, 2), surf = 0;
    lua_pushnumber(s, world_World_DepthSurface(world(s), x, y, &surf));
    lua_pushnumber(s, surf);
    return 2;
}

static int l_hypot(lua_State *s) {
    lua_pushnumber(s, hypot(luaL_checknumber(s, 1), luaL_checknumber(s, 2)));
    return 1;
}

static int l_remainder(lua_State *s) {
    lua_pushnumber(s, remainder(luaL_checknumber(s, 1), luaL_checknumber(s, 2)));
    return 1;
}

static int l_noise(lua_State *s) {
    lua_Integer seed = luaL_checkinteger(s, 1);
    lua_pushnumber(s, art_Noise((uint64_t)seed, num(s, 2), num(s, 3)));
    return 1;
}

static int l_pace(lua_State *s) {
    lua_pushnumber(s, game_Pace(num(s, 1)));
    return 1;
}

// dice is a character's own generator, which stays in C so a seed plays out the same whatever the script does.
static Rand *dice(lua_State *s) {
    luaL_checktype(s, 1, LUA_TTABLE);
    lua_pushstring(s, "i");
    lua_rawget(s, 1);
    lua_Integer i = lua_tointeger(s, -1);
    lua_pop(s, 1);
    if (i == 0 && curDog != NULL) {
        return &curDog->rng;
    }
    if (i < 1 || i > curN) {
        luaL_error(s, "random needs one of this tick's animals, or the dog");
        return NULL;
    }
    return &cur[i - 1]->rng;
}

static int l_random(lua_State *s) {
    Rand *r = dice(s);
    lua_pushnumber(s, r ? rand_float64(r) : 0);
    return 1;
}

static int l_randomInt(lua_State *s) {
    Rand *r = dice(s);
    lua_Integer n = luaL_checkinteger(s, 2);
    luaL_argcheck(s, n >= 1 && n <= 1 << 30, 2, "must be 1 or more");
    lua_pushinteger(s, r ? rand_intn(r, (int)n) : 0);
    return 1;
}

static GameDog *theDog(lua_State *s) {
    if (curDog == NULL || curG == NULL) {
        luaL_error(s, "this can only be asked from the dog's tick");
    }
    return curDog;
}

static int l_face(lua_State *s) {
    double x = num(s, 1), y = num(s, 2);
    GameDog *d = theDog(s);
    if (d != NULL) {
        game_Dog_face(d, x, y);
    }
    return 0;
}

static int l_dryNear(lua_State *s) {
    double x = num(s, 1), y = num(s, 2), r = num(s, 3), ox = x, oy = y;
    bool found = theDog(s) != NULL && game_Game_dryNear(curG, x, y, fmin(r, 400), &ox, &oy);
    lua_pushboolean(s, found);
    lua_pushnumber(s, ox);
    lua_pushnumber(s, oy);
    return 3;
}

static int l_pawPrint(lua_State *s) {
    double x = num(s, 1), y = num(s, 2);
    if (theDog(s) != NULL) {
        game_Game_stamp(curG, x, y, 1);
    }
    return 0;
}

static int l_say(lua_State *s) {
    const char *text = luaL_checkstring(s, 1);
    if (theDog(s) != NULL) {
        game_Game_say(curG, text);
    }
    return 0;
}

static int l_trailCount(lua_State *s) {
    const GameDog *d = theDog(s);
    lua_pushinteger(s, d ? d->trail.len : 0);
    return 1;
}

static int l_trailAt(lua_State *s) {
    const GameDog *d = theDog(s);
    lua_Integer i = luaL_checkinteger(s, 1);
    if (d == NULL || i < 1 || i > d->trail.len) {
        return luaL_error(s, "trail_at: the trail has no step %d", (int)i);
    }
    lua_pushnumber(s, d->trail.data[i - 1].x);
    lua_pushnumber(s, d->trail.data[i - 1].y);
    return 2;
}

static int l_trailClear(lua_State *s) {
    GameDog *d = theDog(s);
    if (d != NULL) {
        vec_clear(&d->trail);
    }
    return 0;
}

static GameWander *theWander(lua_State *s) {
    if (curWander == NULL) {
        luaL_error(s, "this can only be asked from the wanderer's tick");
    }
    return curWander;
}

static int l_visited(lua_State *s) {
    int cx = cell(s, 1), cy = cell(s, 2);
    const GameWander *wd = theWander(s);
    lua_pushboolean(s, wd != NULL && game_Wander_seen(wd, cx, cy));
    return 1;
}

static int l_remember(lua_State *s) {
    int cx = cell(s, 1), cy = cell(s, 2);
    GameWander *wd = theWander(s);
    if (wd != NULL) {
        game_Wander_remember(wd, cx, cy);
    }
    return 0;
}

static int l_nearestTrail(lua_State *s) {
    double x = num(s, 1), y = num(s, 2), r = num(s, 3);
    int c[4], seg;
    if (!world_World_NearestTrail(world(s), x, y, fmin(r, 400), c, &seg)) {
        return 0;
    }
    for (int i = 0; i < 4; i++) {
        lua_pushinteger(s, c[i]);
    }
    lua_pushinteger(s, seg);
    return 5;
}

// trail_points fills the table given with x, y, x, y along the trail between two landmarks; 0 means there is none.
static int l_trailPoints(lua_State *s) {
    int ax = cell(s, 1), ay = cell(s, 2), bx = cell(s, 3), by = cell(s, 4);
    luaL_checktype(s, 5, LUA_TTABLE);
    double pts[world_TrailN + 1][2];
    int n = world_World_TrailFrom(world(s), ax, ay, bx, by, pts);
    for (int i = 0; n > 0 && i <= world_TrailN; i++) {
        lua_pushnumber(s, pts[i][0]);
        lua_rawseti(s, 5, i * 2 + 1);
        lua_pushnumber(s, pts[i][1]);
        lua_rawseti(s, 5, i * 2 + 2);
    }
    lua_pushinteger(s, n);
    return 1;
}

static void provide(lua_State *s) {
    static const luaL_Reg fns[] = {
        {"depth", l_depth},
        {"height", l_height},
        {"surface", l_surface},
        {"depth_surface", l_depthSurface},
        {"hypot", l_hypot},
        {"remainder", l_remainder},
        {"noise", l_noise},
        {"pace", l_pace},
        {"random", l_random},
        {"random_int", l_randomInt},
        {"face", l_face},
        {"dry_near", l_dryNear},
        {"paw_print", l_pawPrint},
        {"say", l_say},
        {"trail_count", l_trailCount},
        {"trail_at", l_trailAt},
        {"trail_clear", l_trailClear},
        {"visited", l_visited},
        {"remember", l_remember},
        {"nearest_trail", l_nearestTrail},
        {"trail_points", l_trailPoints},
    };
    for (size_t i = 0; i < sizeof fns / sizeof fns[0]; i++) {
        lua_register(s, fns[i].name, fns[i].func);
    }
    lua_pushnumber(s, game_stepDeep);
    lua_setglobal(s, "step_deep");
    lua_pushinteger(s, world_TrailN);
    lua_setglobal(s, "trail_stretches");
}

// ---------- copying a struct into a script's table and back ----------

// field is one member of a C struct as a script sees it: n above 1 is a list, read-only ones are never copied back.
typedef struct {
    const char *k;
    size_t off;
    int n;
    char type; // 'n' a real number, 'f' one that may be infinite, 'i' a whole number, 'b' yes or no
    bool readOnly;
} field;
#define RW(T, key, type, member) {key, offsetof(T, member), 1, type, false}
#define RO(T, key, type, member) {key, offsetof(T, member), 1, type, true}
#define ARR(T, key, type, member, n) {key, offsetof(T, member), n, type, false}
#define COUNT(a) ((int)(sizeof(a) / sizeof(a)[0]))

// clang-format off
static const field walkerFields[] = {
    RO(GamePlayer, "X", 'n', X), RO(GamePlayer, "Y", 'n', Y), RO(GamePlayer, "HX", 'n', HX), RO(GamePlayer, "HY", 'n', HY),
    RO(GamePlayer, "facing", 'n', Facing), RO(GamePlayer, "moving", 'b', Moving),
    RO(GamePlayer, "sitting", 'b', Sitting), RO(GamePlayer, "rowing", 'b', Rowing),
};

static const field actorFields[] = {
    RO(GameActor, "leadX", 'i', leadX), RO(GameActor, "leadY", 'i', leadY), RO(GameActor, "slot", 'i', slot),
    RO(GameActor, "hasCover", 'b', hasCover), RO(GameActor, "coverX", 'n', coverX), RO(GameActor, "coverY", 'n', coverY),
    RW(GameActor, "X", 'n', X), RW(GameActor, "Y", 'n', Y), RW(GameActor, "tx", 'n', tx), RW(GameActor, "ty", 'n', ty),
    RW(GameActor, "HX", 'n', HX), RW(GameActor, "HY", 'n', HY), RW(GameActor, "dist", 'n', dist),
    RW(GameActor, "wait", 'i', wait), RW(GameActor, "watch", 'i', watch), RW(GameActor, "moving", 'b', moving),
    RW(GameActor, "hiding", 'b', hiding), RW(GameActor, "fleeing", 'b', fleeing), RW(GameActor, "startled", 'b', startled),
};

static const field dogFields[] = {
    RO(GameDog, "t", 'i', t), RW(GameDog, "X", 'n', X), RW(GameDog, "Y", 'n', Y), RW(GameDog, "tx", 'n', tx),
    RW(GameDog, "ty", 'n', ty), RW(GameDog, "dist", 'n', dist), RW(GameDog, "shoreX", 'n', shore.x),
    RW(GameDog, "shoreY", 'n', shore.y), RW(GameDog, "wait", 'i', wait), RW(GameDog, "shake", 'i', shake),
    RW(GameDog, "swum", 'i', swum), RW(GameDog, "bye", 'i', bye), RW(GameDog, "homeward", 'b', homeward),
    RW(GameDog, "moving", 'b', moving), RW(GameDog, "sniffing", 'b', sniffing), RW(GameDog, "swimming", 'b', Swimming),
    RW(GameDog, "hasShore", 'b', hasShore),
};

static const field wanderFields[] = {
    RW(GameWander, "journey", 'n', Journey), RW(GameWander, "jx", 'n', jx), RW(GameWander, "jy", 'n', jy),
    RW(GameWander, "jTicks", 'i', jTicks), RW(GameWander, "side", 'n', side), RW(GameWander, "heading", 'n', Heading),
    RW(GameWander, "desire", 'n', Desire), RW(GameWander, "t", 'n', t), RW(GameWander, "checkX", 'n', checkX),
    RW(GameWander, "checkY", 'n', checkY), RW(GameWander, "checkTicks", 'i', checkTicks), RW(GameWander, "sx", 'n', sx),
    RW(GameWander, "sy", 'n', sy), RW(GameWander, "sh", 'n', sh), ARR(GameWander, "past", 'n', past, 6),
    RW(GameWander, "pi", 'i', pi), RW(GameWander, "seen", 'i', seen), RW(GameWander, "stallT", 'i', stallT),
    RW(GameWander, "escape", 'i', escape), RW(GameWander, "stalled", 'b', Stalled),
    RW(GameWander, "following", 'b', Following), RW(GameWander, "fromX", 'i', from[0]),
    RW(GameWander, "fromY", 'i', from[1]), RW(GameWander, "toX", 'i', to[0]), RW(GameWander, "toY", 'i', to[1]),
    RW(GameWander, "seg", 'i', seg), RW(GameWander, "lead", 'f', lead), RW(GameWander, "lag", 'i', lag),
    ARR(GameWander, "blocked", 'i', blocked, 16), ARR(GameWander, "blockedT", 'i', blockedT, 4),
    RW(GameWander, "bi", 'i', bi),
};
// clang-format on

static void pushOne(lua_State *s, char type, const char *at) {
    if (type == 'i') {
        int v;
        memcpy(&v, at, sizeof v);
        lua_pushinteger(s, v);
    } else if (type == 'b') {
        bool v;
        memcpy(&v, at, sizeof v);
        lua_pushboolean(s, v);
    } else {
        double v;
        memcpy(&v, at, sizeof v);
        lua_pushnumber(s, v);
    }
}

// pullOne takes the value on top back into C; anything that is not the kind expected leaves the member as it was.
static void pullOne(lua_State *s, char type, char *at) {
    if (type == 'b') {
        bool v = lua_toboolean(s, -1);
        memcpy(at, &v, sizeof v);
    } else if (lua_isnumber(s, -1)) {
        double v = lua_tonumber(s, -1);
        if (type == 'i' && isfinite(v)) {
            int i = f2i(v);
            memcpy(at, &i, sizeof i);
        } else if (type == 'n' ? isfinite(v) : type == 'f' && !isnan(v)) {
            memcpy(at, &v, sizeof v);
        }
    }
    lua_pop(s, 1);
}

static size_t width(char type) { return type == 'i' ? sizeof(int) : type == 'b' ? sizeof(bool) : sizeof(double); }

// push copies a struct into the table on top of the stack.
static void push(lua_State *s, const void *from, const field *fs, int n) {
    for (int i = 0; i < n; i++) {
        const char *at = (const char *)from + fs[i].off;
        lua_pushstring(s, fs[i].k);
        if (fs[i].n == 1) {
            pushOne(s, fs[i].type, at);
            lua_rawset(s, -3);
            continue;
        }
        if (lua_rawget(s, -2) != LUA_TTABLE) { // the script may have dropped the list: make it again
            lua_pop(s, 1);
            lua_createtable(s, fs[i].n, 0);
            lua_pushstring(s, fs[i].k);
            lua_pushvalue(s, -2);
            lua_rawset(s, -4);
        }
        for (int j = 0; j < fs[i].n; j++) {
            pushOne(s, fs[i].type, at + (size_t)j * width(fs[i].type));
            lua_rawseti(s, -2, j + 1);
        }
        lua_pop(s, 1);
    }
}

// pull copies the table on top of the stack back into its struct.
static void pull(lua_State *s, void *into, const field *fs, int n) {
    for (int i = 0; i < n; i++) {
        char *at = (char *)into + fs[i].off;
        if (fs[i].readOnly) {
            continue;
        }
        lua_pushstring(s, fs[i].k);
        if (fs[i].n == 1) {
            lua_rawget(s, -2);
            pullOne(s, fs[i].type, at);
            continue;
        }
        if (lua_rawget(s, -2) == LUA_TTABLE) {
            for (int j = 0; j < fs[i].n; j++) {
                lua_rawgeti(s, -1, j + 1);
                pullOne(s, fs[i].type, at + (size_t)j * width(fs[i].type));
            }
        }
        lua_pop(s, 1);
    }
}

static void setN(lua_State *s, const char *k, double v) {
    lua_pushstring(s, k);
    lua_pushnumber(s, v);
    lua_rawset(s, -3);
}
static void setI(lua_State *s, const char *k, lua_Integer v) {
    lua_pushstring(s, k);
    lua_pushinteger(s, v);
    lua_rawset(s, -3);
}
static void setB(lua_State *s, const char *k, bool v) {
    lua_pushstring(s, k);
    lua_pushboolean(s, v);
    lua_rawset(s, -3);
}

// getN reads a number field of the table on top; anything that is not a finite number leaves *out as it was.
static void getN(lua_State *s, const char *k, double *out) {
    lua_pushstring(s, k);
    lua_rawget(s, -2);
    pullOne(s, 'n', (char *)out);
}
static bool getB(lua_State *s, const char *k) {
    lua_pushstring(s, k);
    lua_rawget(s, -2);
    bool v = lua_toboolean(s, -1);
    lua_pop(s, 1);
    return v;
}
static bool getIs(lua_State *s, const char *k, const char *want) {
    lua_pushstring(s, k);
    lua_rawget(s, -2);
    const char *v = lua_type(s, -1) == LUA_TSTRING ? lua_tostring(s, -1) : NULL;
    bool is = v != NULL && strcmp(v, want) == 0;
    lua_pop(s, 1);
    return is;
}

// ---------- loading ----------

// readSpecies copies what C needs of each kind out of the table on top; false leaves an error message on the stack.
static bool readSpecies(lua_State *s, gameSpecies *out) {
    for (int k = 0; k < maxKind; k++) {
        const char *name = world_Kind_Creature((WorldKind)k);
        if (name == NULL) {
            continue;
        }
        lua_pushstring(s, name);
        if (lua_rawget(s, -2) != LUA_TTABLE) {
            lua_pushfstring(s, "species has no %s", name);
            return false;
        }
        double herd = 0;
        getN(s, "shy", &out[k].shy);
        getN(s, "bolt", &out[k].bolt);
        getN(s, "herd", &herd);
        out[k].herd = f2i(fmin(fmax(herd, 0), maxHerd));
        out[k].tree = getIs(s, "how", "tree");
        out[k].friendly = getB(s, "friendly");
        out[k].burrow = getB(s, "burrow");
        lua_pop(s, 1);
    }
    return true;
}

// readScripts checks the scripts just run left what the game calls; false leaves an error message on the stack.
static bool readScripts(lua_State *s, gameSpecies *out, int *stay, int *bye, int *canStand) {
    if (lua_getglobal(s, "tick") != LUA_TFUNCTION || lua_getglobal(s, "characters") != LUA_TTABLE) {
        lua_pushstring(s, "main.lua must leave a tick function and a characters table");
        return false;
    }
    for (int c = 0; c < nChars; c++) {
        if (lua_getfield(s, -1, charName[c]) != LUA_TTABLE || lua_getfield(s, -1, "tick") != LUA_TFUNCTION) {
            lua_pushfstring(s, "characters.%s must be a table with a tick function", charName[c]);
            return false;
        }
        lua_pop(s, 2);
    }
    lua_getfield(s, -1, "dog");
    double stayN = 0, byeN = 0;
    getN(s, "stay", &stayN);
    getN(s, "bye", &byeN);
    stay[0] = f2i(fmax(stayN, 0));
    bye[0] = f2i(fmax(byeN, 0));
    lua_pop(s, 1);
    lua_getfield(s, -1, "animals");
    if (lua_getfield(s, -1, "species") != LUA_TTABLE) {
        lua_pushstring(s, "characters.animals.species must be a table");
        return false;
    }
    if (!readSpecies(s, out)) {
        return false;
    }
    lua_pop(s, 1);
    if (lua_getfield(s, -1, "can_stand") != LUA_TFUNCTION) {
        lua_pushstring(s, "characters.animals.can_stand must be a function");
        return false;
    }
    canStand[0] = luaL_ref(s, LUA_REGISTRYINDEX);
    lua_pop(s, 3);
    return true;
}

// tables makes the ones C fills each tick, once, so a tick allocates nothing.
static void tables(lua_State *s) {
    lua_newtable(s);
    lua_newtable(s);
    lua_pushvalue(s, -1);
    lua_setfield(s, -3, "walker");
    refWalker = luaL_ref(s, LUA_REGISTRYINDEX);
    refWorld = luaL_ref(s, LUA_REGISTRYINDEX);
    for (int c = 0; c < nChars; c++) {
        lua_newtable(s);
        refChar[c] = luaL_ref(s, LUA_REGISTRYINDEX);
    }
}

// A file that fails to load must not take the working scripts down with it: contributors will save half-typed lines.
static bool load(void) {
    for (int i = 0; i < nFiles; i++) {
        char at[512];
        struct stat st;
        filePath(i, at, sizeof at);
        bool there = stat(at, &st) == 0;
        seenAt[i] = there ? st.st_mtime : 0;
        seenSize[i] = there ? st.st_size : 0;
    }
    lua_State *s = luaL_newstate();
    luaL_requiref(s, LUA_GNAME, luaopen_base, 1);
    luaL_requiref(s, LUA_MATHLIBNAME, luaopen_math, 1);
    luaL_requiref(s, LUA_STRLIBNAME, luaopen_string, 1);
    luaL_requiref(s, LUA_TABLIBNAME, luaopen_table, 1);
    lua_pop(s, 4);
    provide(s);
    gameSpecies next[maxKind] = {0};
    int stay = dogStay, bye = dogBye, canStand = 0, guardWas = guard;
    World *w = curW;
    curW = NULL; // nothing is being stepped while the files' own top levels run
    guard = guardCalls;
    bool ok = true;
    for (int i = 0; ok && i < nFiles; i++) {
        ok = loadFile(s, i) && run(s, 0, 0);
    }
    ok = ok && readScripts(s, next, &stay, &bye, &canStand);
    curW = w;
    if (!ok) {
        keep(loadErr, sizeof loadErr, lua_tostring(s, -1));
        lua_close(s);
        guard = guardWas;
        return false;
    }
    if (L != NULL) {
        lua_close(L);
    }
    L = s;
    tables(s);
    refCanStand = canStand;
    memcpy(cache, next, sizeof cache);
    dogStay = stay, dogBye = bye;
    met = 0;
    loadErr[0] = 0;
    memset(runErr, 0, sizeof runErr);
    return true;
}

static void ensure(void) {
    if (!tried) {
        tried = true;
        load();
    }
}

bool game_Script_Load(const char *p) {
    snprintf(path, sizeof path, "%s", p);
    tried = true;
    return load();
}

const char *game_Script_Error(void) {
    if (loadErr[0]) {
        return loadErr;
    }
    for (int i = 0; i <= nChars; i++) {
        if (runErr[i][0]) {
            return runErr[i];
        }
    }
    return "";
}

int game_Script_dogStay(void) {
    ensure();
    return dogStay;
}

int game_Script_dogBye(void) {
    ensure();
    return dogBye;
}

gameSpecies game_Script_species(WorldKind k) {
    ensure();
    return (unsigned)k < maxKind ? cache[k] : (gameSpecies){0};
}

bool game_Script_canStand(World *w, WorldKind k, double x, double y) {
    ensure();
    const char *name = world_Kind_Creature(k);
    if (L == NULL || name == NULL) {
        return false;
    }
    curW = w;
    curG = NULL, cur = NULL, curN = 0, curDog = NULL, curWander = NULL;
    lua_rawgeti(L, LUA_REGISTRYINDEX, refCanStand);
    lua_pushstring(L, name);
    lua_pushnumber(L, x);
    lua_pushnumber(L, y);
    if (!run(L, 3, 1)) {
        keep(runErr[whole], sizeof runErr[0], lua_tostring(L, -1));
        lua_pop(L, 1);
        return false;
    }
    bool ok = lua_toboolean(L, -1);
    lua_pop(L, 1);
    return ok;
}

// pollFiles reloads when a file's date or size has changed, which is all the "hot reload" there is.
static void pollFiles(void) {
    if (++calls % pollEvery != 0) {
        return;
    }
    for (int i = 0; i < nFiles; i++) {
        char at[512];
        struct stat st;
        filePath(i, at, sizeof at);
        // ponytail: two saves of the same length within one second look alike; compare nanoseconds if that ever bites
        if (stat(at, &st) == 0 && (st.st_mtime != seenAt[i] || st.st_size != seenSize[i])) {
            load();
            return;
        }
    }
}

// ---------- the tick ----------

// fillActors copies every animal in: all fields every tick, since which animal sits at an index changes as they wake.
static void fillActors(const gameTick *t) {
    setI(L, "n", t->n);
    for (int i = 0; i < t->n; i++) {
        const GameActor *a = t->actors[i];
        if (lua_rawgeti(L, -1, i + 1) != LUA_TTABLE) { // the script may have dropped it: make the table again
            lua_pop(L, 1);
            lua_createtable(L, 0, 24);
            lua_pushvalue(L, -1);
            lua_rawseti(L, -3, i + 1);
        }
        setI(L, "i", i + 1);
        lua_pushstring(L, "kind");
        lua_pushstring(L, world_Kind_Creature(a->T.Kind));
        lua_rawset(L, -3);
        setI(L, "var", (lua_Integer)a->T.Var);
        setN(L, "hx", a->T.WX), setN(L, "hy", a->T.WY);
        push(L, a, actorFields, COUNT(actorFields));
        lua_pop(L, 1);
    }
}

static void fillDog(const GameDog *d) {
    setI(L, "i", 0);
    setN(L, "homeX", d->home.WX), setN(L, "homeY", d->home.WY);
    setI(L, "next", d->next + 1); // the script counts the trail from 1, as Lua does
    setB(L, "gone", false);
    push(L, d, dogFields, COUNT(dogFields));
}

// takeBack copies one character's table, on top of the stack, into its struct.
static void takeBack(gameTick *t, int c) {
    if (c == chAnimals) {
        for (int i = 0; i < t->n; i++) {
            if (lua_rawgeti(L, -1, i + 1) == LUA_TTABLE) {
                pull(L, t->actors[i], actorFields, COUNT(actorFields));
            }
            lua_pop(L, 1);
        }
    } else if (c == chDog) {
        double next = t->dog->next + 1;
        pull(L, t->dog, dogFields, COUNT(dogFields));
        getN(L, "next", &next);
        t->dog->next = f2i(fmax(next, 1)) - 1;
        t->dogGone = getB(L, "gone");
    } else {
        pull(L, t->wander, wanderFields, COUNT(wanderFields));
    }
}

// tick runs every character present through scripts/main.lua in one call; one that fails is left as it was.
void game_Script_tick(gameTick *t) {
    ensure();
    pollFiles();
    t->dogGone = false;
    if (L == NULL) {
        return;
    }
    const void *who[nChars] = {t->animals ? (const void *)t->actors : NULL, t->dog, t->wander};
    curW = t->w, curG = t->g, cur = t->actors, curN = t->animals ? t->n : 0, curDog = t->dog, curWander = t->wander;
    GameWander was = t->wander ? t->wander[0] : (GameWander){0}; // remember() writes to it while the script runs
    lua_getglobal(L, "tick");
    lua_rawgeti(L, LUA_REGISTRYINDEX, refWorld);
    setN(L, "night", t->night), setN(L, "rain", t->rain);
    setI(L, "still", t->still);
    lua_rawgeti(L, LUA_REGISTRYINDEX, refWalker);
    push(L, t->p, walkerFields, COUNT(walkerFields));
    lua_pop(L, 1);
    for (int c = 0; c < nChars; c++) {
        lua_pushstring(L, charName[c]);
        if (who[c] == NULL) {
            lua_pushboolean(L, false);
            lua_rawset(L, -3);
            continue;
        }
        if ((met & 1u << c) == 0) {
            met |= 1u << c;
            guard = guardCalls;
        }
        lua_rawgeti(L, LUA_REGISTRYINDEX, refChar[c]);
        if (c == chAnimals) {
            fillActors(t);
        } else if (c == chDog) {
            fillDog(t->dog);
        } else {
            push(L, t->wander, wanderFields, COUNT(wanderFields));
        }
        lua_rawset(L, -3);
    }
    bool ok = run(L, 1, 1);
    if (!ok || lua_type(L, -1) != LUA_TTABLE) {
        keep(runErr[whole], sizeof runErr[0], ok ? "tick must hand back the table of who failed" : lua_tostring(L, -1));
        if (t->wander) {
            t->wander[0] = was;
        }
        lua_pop(L, 1);
        curG = NULL, cur = NULL, curN = 0, curDog = NULL, curWander = NULL;
        return;
    }
    runErr[whole][0] = 0;
    for (int c = 0; c < nChars; c++) {
        if (who[c] == NULL) {
            continue;
        }
        if (lua_getfield(L, -1, charName[c]) != LUA_TNIL) {
            keep(runErr[c], sizeof runErr[0], lua_tostring(L, -1));
            if (c == chWander) {
                t->wander[0] = was;
            }
        } else {
            runErr[c][0] = 0;
            lua_rawgeti(L, LUA_REGISTRYINDEX, refChar[c]);
            takeBack(t, c);
            lua_pop(L, 1);
        }
        lua_pop(L, 1);
    }
    lua_pop(L, 1);
    curG = NULL, cur = NULL, curN = 0, curDog = NULL, curWander = NULL;
}
