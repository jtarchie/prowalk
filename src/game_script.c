// The behaviour scripts in scripts/: Lua decides, the C structs keep every bit of state, so a reload loses nothing.
#include "game_internal.h"

#include "animals_lua.h" // scripts/animals.lua as bytes, made by the Makefile

#include <lauxlib.h>
#include <lua.h>
#include <lualib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

enum {
    budget = 20000000, // VM instructions one call may run: a tick of sixty animals takes about a hundredth of this
    pollEvery = 30,    // ticks between looks at the file's date
    // ponytail: a loop that first runs away later than this still hangs; watch always if 1.6x slower is affordable
    guardCalls = 600,
    maxKind = 128,
    maxScript = 1 << 20,
    maxHerd = 3, // wake has this many places for companions
};

// One state for the process: animals are only ever stepped from the main thread, and tests step them with no Game.
static lua_State *L;
static char path[256] = "scripts/animals.lua";
static char loadErr[128], runErr[128];
static bool tried;
static int calls, guard;
static time_t seenAt;
static off_t seenSize;
static gameSpecies cache[maxKind];
static World *curW;
static GameActor *const *cur;
static int curN;

// keep records an error, and says it on stderr the first time.
static void keep(char *into, size_t n, const char *m) {
    m = m == NULL ? "script error" : m;
    if (strncmp(into, m, n - 1) != 0) {
        fprintf(stderr, "script: %s\n", m);
    }
    snprintf(into, n, "%s", m);
}

// ponytail: a browser has no file, so it always runs the built-in copy; fetch one there if people must edit on the web
static bool loadFile(lua_State *s) {
    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        return luaL_loadbuffer(s, (const char *)animals_lua, animals_lua_len, "@animals.lua") == LUA_OK;
    }
    char *buf = xcalloc(1, maxScript);
    size_t len = fread(buf, 1, maxScript, f);
    fclose(f);
    const char *slash = strrchr(path, '/');
    char name[64];
    snprintf(name, sizeof name, "@%s", slash ? slash + 1 : path); // the bare name: the card for errors is 63 wide
    bool ok = len < maxScript && luaL_loadbuffer(s, buf, len, name) == LUA_OK;
    if (len >= maxScript) {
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

static World *world(lua_State *s) {
    if (curW == NULL) {
        luaL_error(s, "the world can only be asked from step_all or can_stand");
    }
    return curW;
}

static int l_depth(lua_State *s) {
    double x = luaL_checknumber(s, 1), y = luaL_checknumber(s, 2);
    lua_pushnumber(s, world_World_Depth(world(s), x, y));
    return 1;
}

static int l_height(lua_State *s) {
    double x = luaL_checknumber(s, 1), y = luaL_checknumber(s, 2);
    lua_pushnumber(s, world_World_AtF(world(s), x, y, NULL).H);
    return 1;
}

static int l_hypot(lua_State *s) {
    lua_pushnumber(s, hypot(luaL_checknumber(s, 1), luaL_checknumber(s, 2)));
    return 1;
}

// dice is the animal's own generator, which stays in C so a seed plays out the same whatever the script does.
static Rand *dice(lua_State *s) {
    luaL_checktype(s, 1, LUA_TTABLE);
    lua_pushstring(s, "i");
    lua_rawget(s, 1);
    lua_Integer i = lua_tointeger(s, -1);
    lua_pop(s, 1);
    if (i < 1 || i > curN) {
        luaL_error(s, "random needs one of this tick's animals");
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
    double v = lua_tonumber(s, -1);
    if (lua_isnumber(s, -1) && isfinite(v)) {
        out[0] = v;
    }
    lua_pop(s, 1);
}
static void getI(lua_State *s, const char *k, int *out) {
    double v = out[0];
    getN(s, k, &v);
    out[0] = f2i(v);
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

// readSpecies copies what C needs of each kind out of the script's table; false leaves an error message on the stack.
static bool readSpecies(lua_State *s, gameSpecies *out) {
    if (lua_getglobal(s, "species") != LUA_TTABLE) {
        lua_pushstring(s, "species must be a table");
        return false;
    }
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
    lua_pop(s, 1);
    if (lua_getglobal(s, "step_all") != LUA_TFUNCTION || lua_getglobal(s, "can_stand") != LUA_TFUNCTION) {
        lua_pushstring(s, "step_all and can_stand must be functions");
        return false;
    }
    lua_pop(s, 2);
    return true;
}

// A file that fails to load must not take the working script down with it: contributors will save half-typed lines.
static bool load(void) {
    struct stat st;
    bool there = stat(path, &st) == 0;
    seenAt = there ? st.st_mtime : 0;
    seenSize = there ? st.st_size : 0;
    lua_State *s = luaL_newstate();
    luaL_requiref(s, LUA_GNAME, luaopen_base, 1);
    luaL_requiref(s, LUA_MATHLIBNAME, luaopen_math, 1);
    luaL_requiref(s, LUA_STRLIBNAME, luaopen_string, 1);
    luaL_requiref(s, LUA_TABLIBNAME, luaopen_table, 1);
    lua_pop(s, 4);
    lua_register(s, "depth", l_depth);
    lua_register(s, "height", l_height);
    lua_register(s, "hypot", l_hypot);
    lua_register(s, "random", l_random);
    lua_register(s, "random_int", l_randomInt);
    lua_newtable(s);
    lua_setfield(s, LUA_REGISTRYINDEX, "prowalk.actors");
    gameSpecies next[maxKind] = {0};
    World *w = curW;
    curW = NULL; // nothing is being stepped while the file's own top level runs
    guard = guardCalls;
    bool ok = loadFile(s) && run(s, 0, 0) && readSpecies(s, next);
    curW = w;
    if (!ok) {
        keep(loadErr, sizeof loadErr, lua_tostring(s, -1));
        lua_close(s);
        return false;
    }
    if (L != NULL) {
        lua_close(L);
    }
    L = s;
    memcpy(cache, next, sizeof cache);
    loadErr[0] = runErr[0] = 0;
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

const char *game_Script_Error(void) { return loadErr[0] ? loadErr : runErr; }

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
    cur = NULL;
    curN = 0;
    lua_getglobal(L, "can_stand");
    lua_pushstring(L, name);
    lua_pushnumber(L, x);
    lua_pushnumber(L, y);
    if (!run(L, 3, 1)) {
        keep(runErr, sizeof runErr, lua_tostring(L, -1));
        lua_pop(L, 1);
        return false;
    }
    bool ok = lua_toboolean(L, -1);
    lua_pop(L, 1);
    return ok;
}

// pollFile reloads when the file's date or size has changed, which is all the "hot reload" there is.
static void pollFile(void) {
    if (++calls % pollEvery != 0) {
        return;
    }
    struct stat st;
    // ponytail: two saves of the same length within one second look alike; compare nanoseconds if that ever bites
    if (stat(path, &st) == 0 && (st.st_mtime != seenAt || st.st_size != seenSize)) {
        load();
    }
}

bool game_Script_step(GameActor *const *as, int n, World *w, double px, double py, int still, double night,
                      double rain) {
    ensure();
    pollFile();
    if (L == NULL) {
        return false;
    }
    curW = w;
    cur = as;
    curN = n;
    lua_getfield(L, LUA_REGISTRYINDEX, "prowalk.actors");
    for (int i = 0; i < n; i++) {
        const GameActor *a = as[i];
        if (lua_rawgeti(L, -1, i + 1) != LUA_TTABLE) { // the script may have dropped it: make the table again
            lua_pop(L, 1);
            lua_createtable(L, 0, 24);
            lua_pushvalue(L, -1);
            lua_rawseti(L, -3, i + 1);
        }
        // every field every tick: which animal sits at an index changes as they wake and are forgotten
        setI(L, "i", i + 1);
        lua_pushstring(L, "kind");
        lua_pushstring(L, world_Kind_Creature(a->T.Kind));
        lua_rawset(L, -3);
        setI(L, "var", (lua_Integer)a->T.Var);
        setN(L, "hx", a->T.WX), setN(L, "hy", a->T.WY);
        setI(L, "leadX", a->leadX), setI(L, "leadY", a->leadY), setI(L, "slot", a->slot);
        setB(L, "hasCover", a->hasCover), setN(L, "coverX", a->coverX), setN(L, "coverY", a->coverY);
        setN(L, "X", a->X), setN(L, "Y", a->Y), setN(L, "tx", a->tx), setN(L, "ty", a->ty);
        setN(L, "HX", a->HX), setN(L, "HY", a->HY), setN(L, "dist", a->dist);
        setI(L, "wait", a->wait), setI(L, "watch", a->watch);
        setB(L, "moving", a->moving), setB(L, "hiding", a->hiding);
        setB(L, "fleeing", a->fleeing), setB(L, "startled", a->startled);
        lua_pop(L, 1);
    }
    lua_getglobal(L, "step_all");
    lua_pushvalue(L, -2);
    lua_pushinteger(L, n);
    lua_pushnumber(L, px), lua_pushnumber(L, py);
    lua_pushinteger(L, still);
    lua_pushnumber(L, night), lua_pushnumber(L, rain);
    if (!run(L, 7, 0)) {
        keep(runErr, sizeof runErr, lua_tostring(L, -1));
        lua_pop(L, 2);
        return false; // nothing is copied back, so a tick that failed half way leaves every animal as it was
    }
    for (int i = 0; i < n; i++) {
        GameActor *a = as[i];
        if (lua_rawgeti(L, -1, i + 1) == LUA_TTABLE) {
            getN(L, "X", &a->X), getN(L, "Y", &a->Y), getN(L, "tx", &a->tx), getN(L, "ty", &a->ty);
            getN(L, "HX", &a->HX), getN(L, "HY", &a->HY), getN(L, "dist", &a->dist);
            getI(L, "wait", &a->wait), getI(L, "watch", &a->watch);
            a->moving = getB(L, "moving"), a->hiding = getB(L, "hiding");
            a->fleeing = getB(L, "fleeing"), a->startled = getB(L, "startled");
        }
        lua_pop(L, 1);
    }
    lua_pop(L, 1);
    runErr[0] = 0;
    return true;
}
