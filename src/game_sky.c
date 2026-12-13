#include "game_internal.h"

#include <stdlib.h>

enum {
    minHold = 3 * 60 * 60,
    extraHold = 5 * 60 * 60,
};
#define fadeRate (1.0 / 1800) // weather cross-fades over roughly thirty seconds

const gameWeather game_weathers[game_nweathers] = {
    {"clear", 0.25, 0, 0, 0.3, 3},        {"breezy", 0.4, 0, 0, 0.8, 2},    {"cloudy", 0.7, 0, 0.05, 0.5, 2},
    {"drizzle", 0.75, 0.35, 0.1, 0.4, 1}, {"rain", 0.9, 0.8, 0.15, 0.6, 1}, {"fog", 0.5, 0, 0.8, 0.15, 1},
};

GameSky *game_NewSky(uint64_t seed) {
    GameSky *s = xcalloc(1, sizeof *s);
    s->Day = 0.6; // a new walk opens in late afternoon, so its first sunset comes within minutes
    s->Speed = 1;
    s->Boost = 1;
    s->rng = rand_pcg(seed, 77);
    s->hold = minHold;
    s->Now = game_weathers[0];
    return s;
}

static void ease(const GameSky *s, double *a, double b) {
    a[0] = (b - a[0]) * fadeRate * fmax(s->rush > 0 ? 20 : 1, s->Speed * s->Boost / 4) + a[0];
}

void game_Sky_Update(GameSky *s) {
    s->tick++;
    s->rush -= s->rush > 0;
    s->Day += s->Speed * s->Boost / game_dayTicks;
    if (--s->hold <= 0) {
        game_Sky_Next(s);
    }
    gameWeather t = game_weathers[s->Target];
    ease(s, &s->Now.Cloud, t.Cloud);
    ease(s, &s->Now.Rain, t.Rain);
    ease(s, &s->Now.Fog, t.Fog);
    ease(s, &s->Now.Wind, t.Wind);
    s->WindDir = (art_Noise(55, s->tick / 7200, 0) - 0.5) * 4;
    double w = game_Sky_Wind(s);
    s->WindX = cos(s->WindDir) * w * 0.25 + s->WindX;
    s->WindY = sin(s->WindDir) * w * 0.25 + s->WindY;
}

// pickOrder is what N steps through: each looks unlike the last; breezy only differs in wind, so only the schedule
// picks it.
static const int pickOrder[] = {0, 2, 3, 4, 5};

// Pick is the player's choice of weather: the next in a fixed order, shown within a couple of seconds.
void game_Sky_Pick(GameSky *s) {
    int n = (int)(sizeof pickOrder / sizeof pickOrder[0]), i = 0;
    while (i < n && pickOrder[i] != s->Target) {
        i++;
    }
    s->Target = pickOrder[(i + 1) % n]; // breezy, not in the list, steps on to clear
    s->hold = minHold + extraHold / 2;
    s->rush = 240;
}

// Away moves the day on by real time spent away, up to half a day, and a long absence comes back to other weather.
void game_Sky_Away(GameSky *s, double seconds) {
    if (!(seconds > 0)) {
        return; // a clock set back, or no time known
    }
    s->Day += fmin(seconds * 60 / game_dayTicks, 0.5);
    if (seconds * 60 >= (double)minHold) {
        game_Sky_Next(s);
        s->Now = game_weathers[s->Target];
    }
}

// hourWeight is a weather's weight for a spell centred at time of day d: fog gathers at dawn, evenings clear.
static int hourWeight(int i, double d) {
    int w = game_weathers[i].weight * 2;
    if (d >= 0.10 && d < 0.25) {
        return i == 5 ? w * 4 : w;
    }
    if (d >= 0.62 && d < 0.83) {
        return i == 0 ? w * 2 : i >= 3 ? w / 2 : w;
    }
    return w;
}

// Next is the schedule's weather: weighted by the hour it will mostly cover, never the current one.
void game_Sky_Next(GameSky *s) {
    s->hold = minHold + rand_intn(&s->rng, extraHold);
    double mid = s->Day + (double)s->hold / 2 / game_dayTicks, d = mid - floor(mid);
    int total = 0;
    for (int i = 0; i < game_nweathers; i++) {
        total += hourWeight(i, d);
    }
    int r = rand_intn(&s->rng, total);
    for (int i = 0; i < game_nweathers; i++) {
        r -= hourWeight(i, d);
        if (r < 0) {
            if (i == s->Target) {
                i = (i + 1) % game_nweathers;
            }
            s->Target = i;
            break;
        }
    }
}

// Wind is the current strength with a slow gusting wobble.
double game_Sky_Wind(const GameSky *s) { return s->Now.Wind * (0.5 * art_Noise(56, s->tick / 240, 0) + 0.75); }

double game_Sky_TimeOfDay(const GameSky *s) { return s->Day - floor(s->Day); }

typedef struct {
    double t, r, g, b;
} key;

// light keyframes: night is ~20% of the day and tinted plum rather than blue so it stays warm; golden hour lingers
static const key lightKeys[] = {
    {0.00, 0.48, 0.44, 0.54}, {0.10, 0.48, 0.44, 0.54}, {0.16, 0.96, 0.68, 0.68}, // dawn, the same rose
    {0.24, 1.02, 0.94, 0.84}, {0.32, 1.00, 1.00, 1.00}, {0.62, 1.00, 1.00, 1.00},
    {0.68, 1.10, 0.90, 0.68}, {0.78, 1.10, 0.80, 0.62}, {0.845, 0.86, 0.58, 0.66}, // dusk leans rose-plum, not mud
    {0.88, 0.48, 0.44, 0.54}, {1.00, 0.48, 0.44, 0.54},
};

// the sun is up between these, in step with the keys above: it clears the hills just after dawn's rose and is gone by
// dusk
#define sunRise 0.17
#define sunSet 0.83

void game_Sky_Sun(const GameSky *s, double *alt, double *az) {
    double u = (game_Sky_TimeOfDay(s) - sunRise) / (sunSet - sunRise);
    az[0] = (60 - 120 * u) * M_PI / 180; // up on the right of the first view, across in front of it, down on the left
    alt[0] = sin(u * M_PI) * 45 * M_PI / 180;
    if (u < 0 || u > 1) {
        alt[0] = -fabs(sin(u * M_PI)) * 40 * M_PI / 180;
    }
}

// SunEdge is the bearing the sun rose at this morning, or will set at this evening.
double game_Sky_SunEdge(const GameSky *s) { return (game_Sky_TimeOfDay(s) < 0.5 ? 60 : -60) * M_PI / 180; }

// Light returns the ambient colour multiplier and how much of night it is (0–1).
void game_Sky_Light(const GameSky *s, double *ro, double *go, double *bo, double *nighto) {
    double t = game_Sky_TimeOfDay(s);
    double r = 0, g = 0, b = 0;
    for (size_t i = 1; i < sizeof lightKeys / sizeof lightKeys[0]; i++) {
        key a = lightKeys[i - 1], k = lightKeys[i];
        if (t <= k.t) {
            double f = (t - a.t) / (k.t - a.t);
            r = (k.r - a.r) * f + a.r;
            g = (k.g - a.g) * f + a.g;
            b = (k.b - a.b) * f + a.b;
            break;
        }
    }
    double night = fmax(0, fmin(1, (1 - (b * 0.11 + g * 0.59 + r * 0.3)) / 0.6));
    if (ro) {
        ro[0] = r;
    }
    if (go) {
        go[0] = g;
    }
    if (bo) {
        bo[0] = b;
    }
    if (nighto) {
        nighto[0] = night;
    }
}

void game_Sky_Clock(const GameSky *s, int *h, int *m) {
    int mm = (int)(game_Sky_TimeOfDay(s) * 24 * 60);
    h[0] = mm / 60;
    m[0] = mm % 60;
}

// dawnFrost is how much overnight frost lies on cool ground: it settles after dusk and melts away by mid-morning.
double game_Game_dawnFrost(Game *g) {
    double t = game_Sky_TimeOfDay(g->Sky);
    if (t < 0.2) {
        return 1;
    }
    if (t < 0.32) {
        return (0.32 - t) / 0.12;
    }
    if (t > 0.9) {
        return (t - 0.9) / 0.1;
    }
    return 0;
}
