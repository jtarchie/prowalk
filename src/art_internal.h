// Unexported pieces of package art shared between its files.
#ifndef PROWALK_ART_INTERNAL_H
#define PROWALK_ART_INTERNAL_H

#include "art.h"

#include <math.h>

#define ART_HEX(v) ((Color){(uint8_t)((v) >> 16), (uint8_t)((v) >> 8), (uint8_t)(v), 255})
#define ART_RGB(v) {(uint8_t)((v) >> 16), (uint8_t)((v) >> 8), (uint8_t)(v), 255}
#define ART_RAMP_OF(arr) {(arr), (int)(sizeof(arr) / sizeof((arr)[0]))}

Color art_hex(const char *s);
ArtSprite *art_newSprite(int w, int h, int ax, int ay);
void art_Sprite_set(ArtSprite *s, int x, int y, Color c);
bool art_Sprite_opaque(const ArtSprite *s, int x, int y);
int art_floorDiv(int a, int b);
int art_posmod(int a, int b);
double art_sinT(double a);
void art_initSin(void);
void art_initCreatures(void);
int art_creatureFrameCount(void);

// ArtRows is a frame's []string of region rows; fixed capacity so Go's slice tricks become plain copies.
#define ART_MAXROWS 24
typedef struct {
    const char *r[ART_MAXROWS];
    int n;
} ArtRows;

ArtRows art_rows(const char *const *r, int n);
ArtRows art_with(ArtRows body, const char *const *legs, int n);
ArtRows art_append(ArtRows a, const char *const *more, int n);
#define ART_N(a) ((int)(sizeof(a) / sizeof((a)[0])))
#define ART_ROWS(a) art_rows((a), ART_N(a))
#define ART_LIST(...) (const char *const[]){__VA_ARGS__}, ART_N(((const char *const[]){__VA_ARGS__}))
ArtRows art_getFrame(const char *creature, const char *frame);
void art_setFrame(const char *creature, const char *frame, ArtRows rows);
void art_viewsInit(void);
extern const char art_walkerGrids[art_WalkerPoses][art_Turns][art_WalkerRows][art_WalkerCols + 1];
extern const char art_foxGrids[art_FoxPoses][art_Turns][art_FoxRows][art_FoxCols + 1];

// ponytail: thin libm aliases kept so game_*.c compiles; a later sweep renames callers to libm directly.
static inline double art_hypot(double p, double q) { return hypot(p, q); }
static inline double art_sin(double x) { return sin(x); }
static inline double art_cos(double x) { return cos(x); }
static inline double art_atan2(double y, double x) { return atan2(y, x); }
static inline double art_pow(double x, double y) { return pow(x, y); }

// light direction: from upper-left, toward the viewer
#define art_lx (-0.55)
#define art_ly (-0.65)
#define art_lz 0.52

#endif
