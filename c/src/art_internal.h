// Unexported pieces of package art shared between its files.
#ifndef PROWALK_ART_INTERNAL_H
#define PROWALK_ART_INTERNAL_H

#include "art.h"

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
#define ART_MAXROWS 20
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

// Go's math.Hypot on arm64 is pure Go rather than libm, and its 1+q*q fuses.
double art_hypot(double p, double q);
// Go's Sin, Cos and Atan2 are pure Go on arm64 and differ from libm in the last bit.
double art_sin(double x);
double art_cos(double x);
double art_atan2(double y, double x);
double art_pow(double x, double y);

// light direction: from upper-left, toward the viewer
#define art_lx (-0.55)
#define art_ly (-0.65)
#define art_lz 0.52

#endif
