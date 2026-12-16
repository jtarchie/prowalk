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
bool game_Actor_Call(GameActor *a, int tick, double night, uint8_t *kind);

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

bool game_Wander_seen(const GameWander *wd, int cx, int cy);
void game_Wander_remember(GameWander *wd, int cx, int cy);
bool game_Game_dogBefore(Game *g);
void game_Game_dropDog(Game *g);
bool game_Game_animalComing(Game *g);
bool game_isAnimal(WorldKind k);
void game_Game_updateCharacters(Game *g);
void game_Wander_tick(GameWander *wd, World *w, const GamePlayer *p);
bool game_Dog_tick(Game *g);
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
bool game_Game_bridgePull(Game *g, double *dx, double *dy);
bool game_Game_bridgeAhead(Game *g, double ux, double uy);
void game_Game_startHug(Game *g, double ang);
// planDetour returns the path's length, or -1 when the water is too wide; *path is the caller's to free.
int game_planDetour(World *w, double x0, double y0, double ux, double uy, double maxDepth, gameXY **path,
                    const gameXY *goal);

bool game_Game_homeDog(Game *g, WorldThing *t);
bool game_Game_invite(Game *g);
bool game_Game_greeting(const Game *g);
void game_Game_adopt(Game *g, WorldThing t);
void game_Dog_free(GameDog *d);
const char *game_Dog_Frame(const GameDog *d, int tick, const GamePlayer *p, bool *left);
void game_Dog_face(GameDog *d, double x, double y);
bool game_Game_dryNear(Game *g, double x, double y, double r, double *ox, double *oy);
#define game_dogStay (15 * 60 * 60) // ticks a dog walks with you before heading home (60 a second)
#define game_dogBye 90              // ticks it stops, looks back and wags before it goes

double game_Game_nearFalls(Game *g, double *dx, bool *ok);
bool game_Game_shoreBeside(Game *g, double *ux, double *uy);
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
void game_Game_heard(Game *g, uint8_t kind, double x, double y);
void game_Game_updateView(Game *g);

// ---------- game_look.c ----------
enum { game_lookStand = 1, game_lookWander };
void game_Game_look(Game *g, GameInput *in); // before anything else reads the input: looking up swallows most of it
void game_Game_lookIdle(Game *g);            // the idle walker has just sat down: it may look up
void game_Game_lookTrace(Game *g, GameRenderer *r, bool all);
void game_Game_drawLook(Game *g, GameRenderer *r);
double game_Game_lookYaw(const Game *g); // the bearing the sky view last faced
void game_Game_drawLand(Game *g, GameRenderer *r);
void game_Game_starsInWater(Game *g, const Image *img, const ArtDepth *d, int ox, int oy, double t);
void game_Game_starsShine(Game *g, Image *img);
void game_look_free(struct gameLook *l);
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

// ---------- game_linger.c ----------
void game_Game_moments(Game *g);
void game_Game_dream(Game *g);
void game_Game_dreamDraw(Game *g, Image *img); // last of all but the pointer: the frame, dreamed
bool game_Game_owlHeard(Game *g, double *pan); // the owl on its tower is in view: where across the frame it sits
void game_Game_lingerSprites(Game *g, int ox, int oy); // the fawn and the owl, among the frame's sprites
void game_Game_lingerLights(Game *g, Image *img, const ArtDepth *d, int ox, int oy); // after the grade: glow, beam

#endif
