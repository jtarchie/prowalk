// Unexported pieces of package game shared between its files.
#ifndef PROWALK_GAME_INTERNAL_H
#define PROWALK_GAME_INTERNAL_H

#include "game.h"

#include <math.h>

static inline double game_copysign1(double x) { return copysign(1, x); }

// gameKey is Go's [2]int map key.
typedef struct {
    int x, y;
} gameKey;

int game_floorDiv(int a, int b);
static inline uint8_t game_lerp8(uint8_t a, uint8_t b, double k) {
    return f2u8(((double)b - (double)a) * k + (double)a);
}
static inline Color game_lerpC(Color a, Color b, double k) {
    return (Color){game_lerp8(a.r, b.r, k), game_lerp8(a.g, b.g, k), game_lerp8(a.b, b.b, k), 255};
}
uint8_t game_clampByte(double v);
double game_angDiff(double a, double b);

// ---------- player.go ----------

#define game_stepDeep (world_WadeDepth - 0.3) // the deepest water a step goes into; wander plans to the same limit
void game_Player_face(GamePlayer *p, double ux, double uy);
void game_Player_settle(GamePlayer *p, double x, double y);
void game_Player_easeSlide(GamePlayer *p);
void game_Player_easeTurn(GamePlayer *p);
int game_easeTurn(double *ex, double *ey, double hx, double hy, int turn);
const ArtSprite *game_Actor_Sprite(const GameActor *a);

extern const int game_sectorSide[8];

// ---------- chunks.go ----------

gameChunk *game_Chunks_get(GameChunks *c, int cx, int cy);
gameChunk *game_Chunks_peek(const GameChunks *c, int cx, int cy);
gameChunk *game_Chunks_at(GameChunks *c, int wx, int wy, int *i);
gameChunk *game_bake(World *w, int cx, int cy);
void game_Chunks_ageDead(GameChunks *c);
void game_chunk_free(gameChunk *ch);

// ---------- render.go ----------

#define game_maxRise 270 // tallest ground in screen px; bounds how far below the frame terrain can rise into view
const ArtSprite *game_spriteCache_get(gameSpriteCache *c, WorldThing t, const char *frame);
gameSpriteCache *game_newSpriteCache(void);
void game_spriteCache_free(gameSpriteCache *c);
void game_spriteCache_age(gameSpriteCache *c);
bool game_same(WorldThing a, WorldThing b);
void game_inRows(int n, void (*f)(void *ctx, int y0, int y1), void *ctx);

// ---------- the game's own methods, file by file ----------

void game_Game_say(Game *g, const char *s);
// gameSpecies is what C still needs to know of a kind of animal; scripts/animals.lua holds the rest.
typedef struct {
    double shy, bolt;
    int herd;
    bool tree; // hides behind a trunk, so it needs one found for it when it wakes
    bool friendly, burrow;
} gameSpecies;
gameSpecies game_Script_species(WorldKind k);
bool game_Script_canStand(World *w, WorldKind k, double x, double y);
// gameTick is everything one tick of the scripts needs; a character left NULL (or animals false) sits the tick out.
typedef struct {
    World *w;
    Game *g; // NULL when a test steps animals with no game round them
    const GamePlayer *p;
    int still;
    double night, rain;
    GameActor *const *actors;
    int n;
    bool animals;
    GameDog *dog;
    GameWander *wander;
    bool dogGone; // out: the dog has gone home
} gameTick;
void game_Script_tick(gameTick *t);
bool game_Wander_seen(const GameWander *wd, int cx, int cy);
void game_Wander_remember(GameWander *wd, int cx, int cy);
bool game_Game_dogBefore(Game *g);
void game_Game_dropDog(Game *g);
bool game_Script_Load(const char *path); // C only: tests point it at other files
const char *game_Script_Error(void);     // "" while the script is healthy
int game_Script_dogStay(void);
int game_Script_dogBye(void);
bool game_Game_animalComing(Game *g);
bool game_isAnimal(WorldKind k);
void game_Game_updateCharacters(Game *g);
void game_Game_updateFlock(Game *g);

bool game_Game_reachableBoat(Game *g, WorldThing *t);
bool game_Game_board(Game *g);
void game_Game_row(Game *g, double dx, double dy);
bool game_Game_updateBoat(Game *g, GameInput in);
void game_dockShore(WorldThing t, double *x, double *y, double *ux, double *uy);
bool game_Game_wanderToDock(Game *g, double *dx, double *dy);
#define game_boatReach 40
#define game_boatAgain (4 * 60 * 60) // the idle walker waits this long before taking another boat
#define game_shoreDepth 0.4          // shallower than this and the boat grounds

void game_Game_detour(Game *g, double *dx, double *dy);
void game_Game_startHug(Game *g, double ang);
// planDetour returns the path's length, or -1 when the water is too wide; *path is the caller's to free.
int game_planDetour(World *w, double x0, double y0, double ux, double uy, double maxDepth, gameXY **path);

bool game_Game_homeDog(Game *g, WorldThing *t);
bool game_Game_invite(Game *g);
void game_Game_adopt(Game *g, WorldThing t);
void game_Dog_free(GameDog *d);
const char *game_Dog_Frame(const GameDog *d, int tick, const GamePlayer *p, bool *left);
void game_Dog_face(GameDog *d, double x, double y);
bool game_Game_dryNear(Game *g, double x, double y, double r, double *ox, double *oy);
#define game_dogStay game_Script_dogStay() // scripts/dog.lua says how long a dog walks with you
#define game_dogBye game_Script_dogBye()   // and how long its goodbye lasts

double game_Game_nearFalls(Game *g, double *dx, bool *ok);
void game_Game_drawFalls(Game *g, Image *img, const ArtDepth *d, WorldThing th, int ox, int oy);

const ArtSprite *game_Game_light(Game *g, WorldThing th, const gameDrawable *e);
void game_Game_windows(Image *img, const gameLight *ls, int n);
double game_Game_nearFire(Game *g);
#define game_lanternR 80 // wide enough to light the path a few steps ahead
#define game_towerWin 42 // a tower's lit window, px above its foot

int game_Game_viewTurn(const Game *g, int turn);
#define game_signTop 23   // a signpost's upper board, px above its foot
#define game_signGap 9    // and how far below it the second hangs
#define game_signReach 14 // how close the walker stands to read it: nearer than where a walk begins

void game_Game_usePointer(Game *g, GameInput *in);
const char *game_Game_pointerPrompt(Game *g);
bool game_actionable(WorldThing t);
void game_Game_drawPointer(Game *g, Image *img, int ox, int oy);
bool game_Game_pick(Game *g, int x, int y, double *wx, double *wy);
// toView and fromView turn world points to the turned camera's frame (x across the screen, y the depth row) and back.
void game_Game_toView(const Game *g, double wx, double wy, double *vx, double *vy);
void game_Game_fromView(const Game *g, double vx, double vy, double *wx, double *wy);
#define game_spinTicks 24        // a quarter turn of the camera: 0.4 s
#define game_cursorRest (3 * 60) // a still cursor fades after this long
#define game_arrive 3.0          // px from a spot that counts as there

void game_Game_updateWet(Game *g);
bool game_Game_inPuddle(Game *g, double x, double y);
void game_Game_drawPuddles(Game *g, Image *img, const ArtDepth *d, int ox, int oy);
#define game_fillTicks (60 * 60)    // a minute of rain fills the puddles
#define game_dryTicks (3 * 60 * 60) // and they dry over about three minutes after

bool game_Game_nearestSeat(Game *g, double r, WorldThing *t);
bool game_Game_nearest(Game *g, double r, bool (*ok)(const WorldThing *t), WorldThing *out);
void game_Game_sit(Game *g);
void game_Game_stand(Game *g);
void game_Game_updateRest(Game *g, GameInput in, bool manual);
void game_Game_footstep(Game *g, double before);
void game_Game_updateView(Game *g);
void game_Game_settleCamera(Game *g);
#define game_wanderRest (30 * 60) // how long the idle walker sits when it finds a seat

bool game_Game_stranded(Game *g);

double game_Game_dawnFrost(Game *g);

void game_Game_stamp(Game *g, double x, double y, uint8_t w);
void game_Game_prunePrints(Game *g, int room);
void game_Game_walkerPrints(Game *g, double before);
void game_Game_drawPrints(Game *g, Image *img, const ArtDepth *d, int ox, int oy);
double game_Game_snowing(Game *g);
void game_Game_snowfall(Game *g, Image *img, double amount);
#define game_printLife (3 * 60 * 60) // a print fills back in over about three minutes

void game_Game_clouds(Game *g, Image *img, const ArtDepth *d, int ox);
void game_Game_rain(Game *g, Image *img);
void game_Game_grade(Game *g, Image *img, const gameLight *lights, int n);
void game_Game_fireflies(Game *g, Image *img, int ox, int oy);

#endif
