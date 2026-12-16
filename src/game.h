// Package game holds the simulation and a pure CPU renderer; it never touches a window, so it runs headless.
#ifndef PROWALK_GAME_H
#define PROWALK_GAME_H

#include "art.h"
#include "core.h"
#include "sound.h"
#include "world.h"

// ---------- game.go ----------

// GameInput is one tick of player intent, decoupled from any keyboard library.
typedef struct {
    double DX, DY;
    bool Run;
    bool ToggleWander;
    bool CycleTime;
    bool NextWeather;
    bool Sit;
    bool Pointer;  // the mouse or a touch is over the frame, and mouse play is on
    int PX, PY;    // where, in frame pixels
    bool Down;     // the button (or a finger) is down
    bool Follow;   // a mouse, not a finger: the walker heads for it whenever it moves, no click needed
    bool HurryFar; // pointer goals far away are hurried to, near ones walked to; the app's choice, not Go's
    double Hurry;  // set by the game from HurryFar: 0 walks, 1 is shift's pace
    int Turn;      // -1 or +1 swings the camera a quarter turn round the walker, clockwise or counter on screen
    bool Look;     // L: sit down if standing and look up at the sky, or look back down
} GameInput;

// ---------- player.go ----------

typedef struct {
    double X, Y;
    double pace;
    double hurry;  // this tick's Hurry; 0 walks, 1 is shift's pace
    double dist;   // distance walked, drives the walk cycle
    double Facing; // -1 left, +1 right
    bool Moving;
    bool Wading;
    double Climb; // current grade, for lean/stride
    bool Sitting;
    int Lift; // pixels raised while sitting on a bench
    int Seat; // the turn the walker faces on a bench or log, at the camera's first view; -1 on the grass or a stone
    bool Rowing;
    double SlideX; // drawn this far from where they are; eases to 0 after sitting or boarding moves them
    double SlideY;
    double ux, uy; // last walking direction, for gliding on ice
    double HX, HY; // heading: the unit direction last walked or rowed
    int sector;    // which of 8 directions they face, 0 = toward the camera, clockwise on screen; steadies Facing
    int turn;      // which of art_Turns the sprite shows, counted the same way
    double tx, ty; // the heading eased over a few ticks, which turn follows
    double yaw;    // the camera's turn: a trunk is kept clear widest across the screen
} GamePlayer;

#define game_baseSpeed 0.8 // world px per tick: about 48 px/s at 60 tps

double game_Pace(double grade);
int game_Sector(double ux, double uy, int prev);
int game_Turn(double ux, double uy, int prev);
void game_Player_Step(GamePlayer *p, World *w, double dx, double dy, bool run);
int game_Player_Pose(const GamePlayer *p); // an art_Walker* pose
bool game_Player_Posed(const GamePlayer *p);
int game_Player_Turn(const GamePlayer *p); // the turn to draw: sideways while seated or stepping across

// ---------- wander.go ----------

enum { game_trailMemory = 64 }; // landmarks remembered, about a quarter hour of walking

// GameWander steers like an unhurried hiker: a slowly drifting goal direction, bent locally around deep water and steep
// ground.
typedef struct {
    double Journey; // the long-range bearing: trails are taken only when they go roughly this way
    double jx, jy;
    int jTicks;
    double side; // -1, 0 or +1: which quarter-turn off the base bearing a stalled journey has taken
    double Heading;
    double Desire;
    double t;
    double checkX;
    double checkY;
    int checkTicks;
    double sx, sy, sh; // where the stall watchdog last looked, and the heading then
    double past[3][2]; // where it was at its last three looks, 10 s apart
    int pi, seen;
    int stallT;
    int escape;                          // ticks left committed to an open way out, ignoring trails
    bool Stalled;                        // the watchdog fired this tick: the game drops any dock it was steering for
    bool Following;                      // walking a trail from one landmark cell to the next; never turns round on it
    int from[2], to[2];                  // the trail's two landmark cells, in the direction walked
    int seg;                             // the stretch of it reached
    double lead;                         // closest yet to the next point on the trail
    int lag;                             // ticks since that last improved
    int recent[game_trailMemory][2], rn; // landmarks lately passed: no trail is taken back to one
    int blocked[4][4];                   // trails given up on (water too deep to wade), as from and to cells
    int blockedT[4];                     // ticks until each may be tried again
    int bi;
    double swing; // which way the heading last turned, kept while a step is blocked so it never dithers
} GameWander;

// ---------- sky.go ----------

typedef struct {
    const char *Name;
    double Cloud, Rain, Fog, Wind;
    int weight;
} gameWeather;

#define game_nweathers 6
extern const gameWeather game_weathers[game_nweathers];
#define game_dayTicks (25 * 60 * 60) // a day lasts 25 real minutes, so light changes are felt, not watched

// GameSky owns time of day, weather and wind; everything eases so nothing ever snaps.
typedef struct {
    double Day; // days elapsed; fraction is time of day
    double Speed;
    double Boost;    // extra speed while resting, eased by the game
    gameWeather Now; // current blended values
    int Target;
    int hold;
    int rush; // ticks left of a fast cross-fade after the player picked the weather
    Rand rng;
    double WindX, WindY; // accumulated drift for clouds
    double WindDir;
    double tick;
} GameSky;

GameSky *game_NewSky(uint64_t seed);
void game_Sky_Update(GameSky *s);
void game_Sky_Next(GameSky *s);
void game_Sky_Pick(GameSky *s);
void game_Sky_Away(GameSky *s, double seconds);
double game_Sky_Wind(const GameSky *s);
double game_Sky_TimeOfDay(const GameSky *s);
void game_Sky_Light(const GameSky *s, double *r, double *g, double *b, double *night); // any may be NULL
// Sun is how high the sun stands and its bearing, both in radians; bearing 0 is the way the first view faces, right +.
void game_Sky_Sun(const GameSky *s, double *alt, double *az);
double game_Sky_SunEdge(const GameSky *s); // the bearing of today's sunrise in the morning, sunset after noon
void game_Sky_Clock(const GameSky *s, int *h, int *m);

// ---------- chunks.go ----------

#define game_CS 64 // chunk edge in world pixels

typedef struct {
    float surf[game_CS * game_CS];  // walker-visible height: ground, or water surface
    float depth[game_CS * game_CS]; // >0 means water this deep
    Color col[game_CS * game_CS];
    ArtKind kind[game_CS * game_CS];
    uint8_t rime[game_CS * game_CS]; // how heavily dawn frost settles here, from the cold
    float wn[game_CS * game_CS];     // the water's still ripple texture, baked so each frame only adds the motion
    float peak;                      // the tallest surface here, so a frame can skip chunks too low to rise into it
    uint8_t deck[game_CS * game_CS]; // 1 + which of brs holds this cell's deck, 0 for none
    WorldBridge brs[world_BridgesMax];
    WorldThings things;
    ArtSprite **sprites; // grown by the baker, NULL for animals, which share per-frame art
    int used;
} gameChunk;

typedef struct {
    int k[2];
    bool quit;
} gameBakeReq;

typedef struct {
    int k[2];
    gameChunk *ch;
} gameBaked;

typedef struct {
    World *w;
    Map m; // [2]int → gameChunk*
    int frame;
    Map pending;   // [2]int → bool
    int SyncBakes; // chunks the main thread had to bake itself; should stay near zero after start-up
    Chan *req;     // gameBakeReq
    Chan *done;    // gameBaked
    Chan *exited;  // a baker says it has stopped, so free never pulls a World from under one
    bool threaded; // background bakers; the single-threaded web build bakes its queue a little each Collect instead
    VEC(gameBakeReq) queue;
    VEC(gameChunk *) dead[2]; // evicted chunks wait two frames, since last frame's hits still point at their sprites
    VEC(World *) warm;        // Warm's bakers keep their worlds, whose landmarks and trails are most of a cold bake
} GameChunks;

#define game_bakers 3

GameChunks *game_NewChunks(World *w);
GameChunks *game_NewChunksThreaded(World *w, bool threaded); // C only: tests force the single-threaded path
void game_Chunks_free(GameChunks *c);
void game_Chunks_Prefetch(GameChunks *c, int cx, int cy);
void game_Chunks_Collect(GameChunks *c);
void game_Chunks_Evict(GameChunks *c);
int game_Chunks_Len(const GameChunks *c);
void game_Chunks_Warm(GameChunks *c, int cx0, int cx1, int cy0, int cy1);

// gameXY is Go's [2]float64.
typedef struct {
    double x, y;
} gameXY;

// ---------- dog.go, animals.go, boat.go ----------

#define game_knownDogs 16 // how many dogs remember you

// gameDog walks with the player for a while after being invited, then trots home to its landmark.
typedef struct {
    WorldThing home;
    double X, Y;
    double tx, ty;
    int t, wait;
    bool homeward;
    bool moving;
    bool sniffing;
    bool Swimming;
    int shake; // ticks left shaking off water
    int swum;  // ticks since it started swimming
    double dist;
    int sector;            // 8-way heading, steadied as for the walker; picks left
    double HX, HY, ex, ey; // heading and its eased copy, as for the walker
    int turn;
    int hold; // ticks since the view last changed
    bool left;
    Rand rng;
    VEC(gameXY) trail; // the walker's footsteps, oldest first, about 2 px apart
    int next;          // the trail point the dog is heading for
    bool hasShore;     // shore is where it waits ashore while the boat sits still
    gameXY shore;
    int bye;    // ticks left of its goodbye
    bool greet; // a dog that knows you, come to say hello: E and it walks with you, else it goes home
} GameDog;

// GameActor is a scattered animal brought to life while the walker is near; its home keeps the world deterministic.
typedef struct {
    WorldThing T;
    double X, Y;
    double vx, vy;
    double tx, ty;
    int wait;
    bool moving;
    bool hiding; // down its burrow
    double dist;
    double HX, HY; // heading
    double ex, ey; // the heading eased, as for the walker
    int turn;
    Rand rng;
    bool fleeing;     // frightened by the walker itself; herd mates read this
    bool startled;    // running, from its own fright or a herd mate's
    int watch;        // ticks left looking back at the walker after a fright
    int leadX, leadY; // home of the animal it keeps company with; its own home when alone
    int slot;         // its place in the herd, 0 for the leader
    bool hasCover;    // a squirrel's tree
    double coverX, coverY;
    uint8_t act;           // what it is doing while it stands or hunts: a gameAct, picking its pose
    int actT;              // ticks left of that
    int hunt;              // ticks into a chase, 0 when not chasing
    int quarryX, quarryY;  // home of the animal it chases
    int rest;              // ticks before it may chase again
    int alarm;             // ticks left frozen by a marmot's whistle
    bool whistled;         // a marmot that just dived: the game plays its whistle
    bool drink;            // heading for the water's edge
    int bout;              // a ram's clash: ticks into it, 0 when not
    bool clacked;          // two rams' heads just met: the game plays the crack
    double lift;           // height off the ground: a fox in mid-pounce
    bool fled;             // fleeing last tick: only the sound reads it, for a call at the start of a fright
    int hush;              // ticks before a fright makes it call again: one snort, not one per flinch
    WorldLKind place;      // the rare place it lives at (a den's fox, an orchard's deer), set once as it wakes
    double placeX, placeY; // that place's middle: a den's mouth, the orchard's trees
    bool trust;            // the game says the place's hour and the walker's nearness let it trust a still walker
    int tame;              // ticks left of that trust after the walker moves on: it drifts home rather than bolting
} GameActor;

void game_actorsStep(GameActor *const *all, int n, World *w, double px, double py, int still, double night,
                     double rain);

GameActor *game_newActor(WorldThing t);
void game_Actor_Update(GameActor *a, World *w, double px, double py, int still);
const char *game_Actor_Frame(const GameActor *a);

#define game_flockLook 35 // land samples kept along a flock's line, eight ticks apart: four behind, thirty ahead

// GameFlock is a small V of birds crossing the sky in daylight.
typedef struct {
    double X, Y, VX, VY;
    double Z;                   // the height all its birds share, eased so hills pass under them
    float land[game_flockLook]; // the land along its line, oldest first; unread while life is at its start
    int N;
    int life;
    bool ravens; // a pair of ravens over dry land in place of the songbirds' V
    bool condor; // rarely, over canyons: one huge bird wheeling slowly on a thermal
} GameFlock;

#define game_flockLife 600

// GameBoat is a dock's rowboat once the walker has used it; until then it is just a moored thing in the chunk.
typedef struct {
    WorldThing home;
    double X, Y;
    double strokes;
    double boarded; // strokes when last stepped into: a boat that runs aground at once has taken us nowhere
    int turn;       // which of art_Turns the bow points; the rower's while rowing, kept once beached
} GameBoat;

// ---------- snow.go, puddles.go ----------

typedef struct {
    float x, y;
    int32_t t;
    uint8_t w; // 2 for boots, 1 for paws
} gameFootprint;

typedef struct {
    double x, y;
    int t;
} gameSplash;

// ---------- render.go, pointer.go, lights.go ----------

// the parts of a frame, timed apart so `make bench` can say which one to speed up
enum {
    game_StPrep,
    game_StTerrain,
    game_StGround,
    game_StHaze,
    game_StGather,
    game_StSprites,
    game_StPost,
    game_StSky,
    game_StWeather,
    game_StGrade,
    game_StOverlay,
    game_NStages
};
extern const char *const game_StageNames[game_NStages];

typedef struct {
    Image *Img;
    ArtDepth *depth;
    Image *prev;                // the last frame, which the camera's turn smears into the next
    Image *held;                // the land as it was when the view began to tilt, slid out of frame under the sky
    int heldFor;                // which way that tilt was going: 1 up, 2 down
    double stage[game_NStages]; // seconds spent in each part, summed over frames until the caller zeroes them
    Image *ground;              // the land alone, kept so the next frame only paints what the camera's move uncovers
    int gox, goy;               // the view the kept land was painted for
    uint64_t gseed;             // and the world it shows
    double gdawn;               // and the frost it was painted under, which only matters where frost can lie
    bool gvalid, gfrost;
    bool fresh; // paint all the land every frame, as a check on the kept land and a baseline to time it against
} GameRenderer;

GameRenderer *game_NewRenderer(int w, int h);
void game_Renderer_free(GameRenderer *r);

typedef struct {
    const ArtSprite *s;
    int x, y;
    int row;
    bool flip;
    bool shadow;
    bool walker;
    double sway; // tip displacement in px at the sprite's top
    double phase;
    WorldThing thing; // what a click on it acts on
    bool acts;
    int wade;      // >0: standing this many px deep in water, so the legs are hidden below the waterline
    int haze;      // 0..128: how far it fades into the haze, for things standing far below the walker
    bool afloat;   // sits on the water, its lowest rows under it, with a pale waterline round it
    bool leafy;    // leaves: in front of the walker or the dog they thin to a hole, so neither is lost in a wood
    uint8_t holes; // which of the frame's holes these leaves thin to, one bit each
} gameDrawable;

// gameHit is something drawn last frame that a click can act on, or the walker themself.
typedef struct {
    gameDrawable e;
    WorldThing thing;
    bool walker;
} gameHit;

// gameView is the last frame's ground rows per pixel and its clickable sprites.
typedef struct {
    int32_t *rows; // a copy, since the renderer that drew them may be freed before the next click
    int w, h;
    int ox, oy;
    VEC(gameHit) hits;
} gameView;

// gameGoal is where a click sent the walker: a spot, perhaps to do a thing's action there.
typedef struct {
    double x, y;
    bool hasThing; // do thing's action (sit, invite, board) on arrival
    WorldThing thing;
    bool ring;
    int age;
    double best;
    int stall;
    bool plan;    // a click's goal: a way round water is worked out on its first tick
    bool hasPath; // and was found: the pointer's path leads to it
} gameGoal;

// gamePointer is the mouse or a touch, in frame pixels; the game turns it into a target to walk to.
typedef struct {
    int x, y;
    bool on;   // inside the frame, with mouse play enabled
    int still; // ticks since it last moved
    int held;  // ticks the button has been down
    bool steering;
    bool hasGoal;
    gameGoal goal;
    Point press;     // where the button went down
    bool moved;      // dragged since then: a real steer, not a slow click
    bool hasClicked; // clicked is what the press itself asked for, kept if it turns out to be a slow click
    gameGoal clicked;
    gameHit hover;
    bool hovering;
    VEC(gameXY) path; // the way to a planned goal, when the straight line to it is blocked
    int pathAt;
    bool routed; // this tick's direction follows path, which the held-key detour must not second-guess
} gamePointer;

typedef uint8_t gameDeco;
enum { game_plain, game_flame, game_window };

// gameLight is a warm pool in screen px, graded like the walker's lantern; k scales its strength.
typedef struct {
    int x, y;
    double r, k;
    gameDeco deco;
} gameLight;

// gameSpriteCache holds sprites by kind, variant and frame; Map's values are gameCached.
typedef struct {
    Map m;
    VEC(ArtSprite *) dead[2]; // dropped sprites outlive the frame and the hits that may still point at them
} gameSpriteCache;

// ---------- linger.c ----------

// the rare moments, which share one budget: at most one seen a game day and none for a while after one is
enum { game_mNone, game_mFawn, game_mOwl, game_mStar, game_mAurora, game_mKinds };
#define game_momentGap (20 * 60 * 60) // real ticks after a moment is seen before another may begin

typedef struct {
    int Seen;       // 1 + the game day (noon to noon) a moment was last seen, 0 for never; saved
    int Cool;       // real ticks before another may begin; saved
    int Shown;      // moments seen this session, for tests and tallies
    uint8_t kind;   // the moment seen that day, which may go on showing
    uint8_t now;    // the moment under way, if any
    int onScreen;   // ticks the fawn or owl has been in view without a break
    int doeX, doeY; // the fawn's mother, by home
    double fx, fy, fhx, fhy, fex, fey, fdist;
    int fturn;
    bool fmoving;
    int towerX, towerY; // the owl's tower, by its foot
    int upT;            // ticks the view has been fully up, for the shooting star
    int streak;         // ticks into the shooting star, 0 when none crosses
    bool starDone;      // one star a look
    double aurora;      // 0 … 1 as it fades in and out
} GameMoments;

// ---------- the game ----------

typedef struct {
    World *World;
    GameChunks *Chunks;
    GamePlayer Player;
    GameWander Wander;
    int idle;
    int Tick;
    double camX, camY;
    int lagX, lagV; // where the walker stands on screen from the frame's middle, in whole pixels, held steady
    double camZ;
    double yaw;                         // the camera's turn about the walker in radians; exactly 0 in the original view
    int View;                           // which of four quarter turns the camera rests on, 0 the original
    int spinT;                          // ticks left of a turn between views; time stands still meanwhile
    int spinDir;                        // -1 or +1, the way the turn goes
    bool spinWarm;                      // a turn just began: the next Draw bakes every chunk it will pass over
    bool spinSit, spinWander, spinLook; // E, space or L pressed while the view turned, kept for after
    gameSpriteCache *sprites;
    GameSky *Sky;
    Map actors; // [2]int → GameActor*
    GameFlock *flock;
    int still; // ticks the walker has stood still
    int rest;  // ticks left in an idle-walker rest
    int restCool;
    VEC(gameXY) route;   // detour waypoints around water the player is pushing against
    int pull;            // heading for a bridge instead of the water: 1 to its near end, 2 along the deck, 0 not
    gameXY pullA, pullB; // that bridge's near and far ends
    int routeAt;         // route[routeAt:] is Go's route after it drops reached waypoints
    double routeAng;
    double blockAng;
    double blockX;
    double blockY;
    int blockT;
    int wadeT;
    double routeBest;
    int routeStall;
    double hugDir;
    double hugFrom;
    double hug;                       // -1/+1 while following a shore round a lake too wide to plan around
    GameDog *dog;                     // the dog walking with us, if any
    WorldThing known[game_knownDogs]; // homes of the dogs we walked with, the latest first
    int nknown;
    int greetCool; // ticks before a dog that knows us comes out again
    GameBoat *boat;
    double rowDir;
    int boatCool;
    int dockCool; // the idle walker won't head for a dock (it was out of reach)
    VEC(gameFootprint) prints;
    double cold; // how cold it is where the walker stands
    double dry;  // how dry: thins the haze over land far below
    double wall; // how near a tall wall of dry rock is: the canyon wren sings there
    double dawn; // dawn frost strength this frame
    double wet;  // how full the puddles are
    VEC(gameSplash) splashes;
    double wood; // how wooded it is there, for the music
    double falls;
    double fallsPan;
    double fire;            // nearness of a lit torch, for its crackle
    VEC(SoundGround) Steps; // footfalls this tick, drained by the caller
    VEC(SoundCall) Calls;   // animals heard this tick, drained by the caller
    double prom;            // smoothed prominence
    int viewWant;           // ticks the view has wanted to switch
    int viewHold;           // ticks since the last switch
    char note[64];          // a brief card about something that happened
    int noteT;
    gamePointer ptr;
    VEC(gameDrawable) ds; // the frame's sprites, kept to reuse the memory
    VEC(double) cloudField;
    gameView view; // what the last frame drew, for turning a click into a place or a thing
    VEC(gameLight) lights;
    VEC(gameChunk *) cols; // Draw's chunk columns, kept to reuse the memory
    char status[256], prompt[64];
    char sign[2][48]; // what the signpost beside the walker says
    bool Wandering;
    bool chose;            // the player sat down themselves
    bool Wide;             // the view should zoom out: a hilltop, or resting
    bool Up;               // looking up at the sky, from a seat
    bool heardUp;          // Up as the sound last saw it, so looking up is heard once
    double tilt;           // 0 the land, 1 the sky: the view slides between them over a second
    int lookT;             // ticks since looking up was asked for; the tilt waits a moment while the skyline is traced
    int lookAfter;         // what waits for the tilt back down: game_lookStand or game_lookWander
    bool lookHeld;         // the button was down last tick, so a held press looks down only once
    bool lookTurned;       // the view was turned while up: the land needs baking before it shows again
    bool lookOwn;          // and so the facing is the player's own: the sky no longer turns to a low sun for them
    bool Calm;             // the player asked for less motion: the view cuts instead of turning, time keeps its pace
    bool AutoLook;         // the idle walker may look up from a seat by itself; off in tests and smoke runs
    struct gameLook *look; // the stars, and the land round the walker as the sky view sees it
    GameMoments Moments;
    double dream;     // 0 … 1: the mushroom ring's dream, fading in and out
    int dreamT;       // ticks into the dream, 0 when none
    int dreamStill;   // ticks the player has stood still in a ring after dark
    Image *dreamLast; // the last dreamed frame, for the trails
} Game;

Game *game_New(uint64_t seed);
void game_Game_free(Game *g); // C only: stops the bakers and drops every chunk and sprite
void game_Game_Update(Game *g, GameInput in);
const char *game_Game_Status(Game *g);
void game_Game_North(const Game *g, double *x, double *y); // which way north lies on screen, a unit vector
const char *game_Game_Region(Game *g);
const char *game_Game_Note(Game *g);
void game_Game_say(Game *g, const char *s);
const char *game_Game_Prompt(Game *g);
// Look is 0 when the sky can't be looked at from here, 1 when it could be (sitting), 2 while looking up.
int game_Game_Look(const Game *g);
// Sign fills the lines of the signpost the walker stands at, top board first, and returns how many (0 away from one).
int game_Game_Sign(Game *g, const char *lines[2]);
SoundParams game_Game_Audio(Game *g);
void game_Game_Warm(Game *g, int w, int h);
void game_Game_Draw(Game *g, GameRenderer *r);
bool game_Game_Cursor(Game *g, int *x, int *y);
Image *game_CursorImage(void); // the caller frees

// ---------- save.go ----------

// GameKept is something travelling with the walk: where its home is, where it is now, and how long it has been out.
typedef struct {
    int HomeX, HomeY;
    uint64_t HomeVar;
    double X, Y;
    int T;
} GameKept;

// GameSave is everything needed to pick the walk up again; the world itself is a pure function of the seed.
typedef struct {
    uint64_t Seed;
    double X, Y;
    double Day;
    int Weather;
    bool HasBoat; // a boat we took, so a walk that ended on an island can row home
    GameKept Boat;
    bool HasDog; // the dog walking with us
    GameKept Dog;
    int View;   // the camera's quarter turn, 0..3
    int64_t At; // wall-clock seconds when it was saved; 0 in older saves
    int NDogs;  // the dogs that know us, the latest first (only their homes)
    GameKept Dogs[game_knownDogs];
    int Moment, MomentCool; // GameMoments' Seen and Cool, so a reload neither repeats a moment nor forgets the wait
} GameSave;

GameSave game_Game_Snapshot(Game *g);
Game *game_Resume(GameSave s);
bool game_SavePath(char *buf, size_t n);
bool game_WriteSave(const char *path, GameSave s);
bool game_ReadSave(const char *path, GameSave *out);
// C only: the exact bytes Go's json.Marshal writes, and the parser ReadSave uses; buf gets a NUL.
bool game_MarshalSave(GameSave s, char *buf, size_t n);
bool game_UnmarshalSave(const char *json, size_t len, GameSave *out);

#endif
