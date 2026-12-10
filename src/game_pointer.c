#include "game_internal.h"

#include <stdio.h>
#include <string.h>

enum {
    holdToSteer = 30, // ticks a still press waits before it becomes steering; moving the pointer steers sooner
    dragToSteer = 6,  // px the pointer moves while pressed before a click becomes steering
    goalGiveUp = 8 *
        60, // no closer for this long and a click target is dropped; long enough to walk a detour round a pond
    followEdge =
        6, // px from the frame's edge where following stops, so leaving for the browser doesn't drag the walker
};
#define actReach 12.0
#define hurryNear 40.0 // px from a pointer goal within which the walker just walks
#define hurryFar                                                                                                       \
    160.0 // px from it at which the walker goes at shift's pace // px from a thing that counts as there, before doing
          // its action

// actionable reports what a click on a thing would do, as the bottom card words it.
static const char *actionable(WorldThing t) {
    if (world_Thing_Seat(&t)) {
        return "sit and rest";
    }
    if (t.Kind == world_Dog) {
        return "invite the dog along";
    }
    if (t.Kind == world_Boat) {
        return "take the rowboat";
    }
    return NULL;
}

bool game_actionable(WorldThing t) { return actionable(t) != NULL; }

// pick returns the world point under a frame pixel, using the ground row the last frame drew there.
bool game_Game_pick(Game *g, int x, int y, double *wx, double *wy) {
    const gameView *v = &g->view;
    if (v->rows == NULL || x < 0 || y < 0 || x >= v->w || y >= v->h) {
        return false;
    }
    wx[0] = (double)(x + v->ox);
    wy[0] = (double)v->rows[y * v->w + x];
    return true;
}

// under finds the front-most actionable sprite (or the walker) at a frame pixel.
static bool under(Game *g, int x, int y, gameHit *out) {
    for (int i = g->view.hits.len - 1; i >= 0; i--) {
        const gameHit *h = &g->view.hits.data[i];
        const ArtSprite *s = h->e.s;
        int dx = x - h->e.x;
        if (h->e.flip) {
            dx = -dx;
        }
        int sx = s->AX + dx, sy = s->AY + y - h->e.y;
        if (pt_in(pt(sx, sy), s->Img->rect) && image_at(s->Img, sx, sy).a != 0) {
            out[0] = *h;
            return true;
        }
    }
    return false;
}

// canSitHere is whether clicking the walker does anything: not in the water, a boat or on a ladder.
static bool canSitHere(const Game *g) {
    const GamePlayer *p = &g->Player;
    return !p->Wading && !p->Rowing && !p->Climbing;
}

static double segDist(double ax, double ay, double bx, double by, double px, double py) {
    double dx = bx - ax, dy = by - ay;
    double l2 = dy * dy + dx * dx;
    double k = 0.0;
    if (l2 > 0) {
        k = fmax(0, fmin(1, ((py - ay) * dy + (px - ax) * dx) / l2));
    }
    return hypot((dx * k + ax) - px, (dy * k + ay) - py);
}

// ladderVia routes a click over a bank through a ladder whose foot (or top) lies near the way there.
static int ladderVia(Game *g, double x, double y, gameXY via[2]) {
    const GamePlayer *p = &g->Player;
    for (int cy = game_floorDiv((int)fmin(p->Y, y) - 60, world_LadH);
         cy <= game_floorDiv((int)fmax(p->Y, y) + 60, world_LadH); cy++) {
        for (int cx = game_floorDiv((int)fmin(p->X, x) - 60, world_LadW);
             cx <= game_floorDiv((int)fmax(p->X, x) + 60, world_LadW); cx++) {
            WorldLadder ld;
            if (!world_World_Ladder(g->World, cx, cy, &ld) ||
                segDist(p->X, p->Y, x, y, ld.X, (ld.Foot + ld.Top) / 2) > 60) {
                continue;
            }
            if (p->Y > ld.Foot && y < ld.Top) {
                via[0] = (gameXY){ld.X, ld.Foot + 2};
                via[1] = (gameXY){ld.X, ld.Top - game_ladderReach - 2};
                return 2;
            }
            if (p->Y < ld.Top && y > ld.Foot) {
                via[0] = (gameXY){ld.X, ld.Top - 2};
                via[1] = (gameXY){ld.X, ld.Foot + game_ladderReach + 2};
                return 2;
            }
        }
    }
    return 0;
}

// click acts on a fresh press: the walker sits or stands, or a target is set on a thing or the ground.
static void click(Game *g) {
    gamePointer *pt = &g->ptr;
    if (pt->hovering && pt->hover.walker) {
        // click the walker: sit right here or stand up, never E's other jobs (boarding a boat, inviting a dog)
        if (g->Player.Sitting) {
            game_Game_stand(g);
        } else {
            game_Game_sit(g);
            g->Wandering = false;
            g->chose = true;
        }
        pt->hasGoal = false;
        return;
    }
    double x, y;
    if (!game_Game_pick(g, pt->x, pt->y, &x, &y)) {
        return;
    }
    gameGoal gl = {.x = x, .y = y, .ring = true, .best = HUGE_VAL};
    if (pt->hovering) {
        WorldThing t = pt->hover.thing;
        gl.hasThing = true;
        gl.thing = t;
        gl.x = (double)t.WX;
        gl.y = (double)t.WY + 2;
        gl.ring = false;
    }
    gl.nvia = ladderVia(g, gl.x, gl.y, gl.via);
    pt->goal = gl;
    pt->hasGoal = true;
}

static void dropVia(gameGoal *gl) {
    gl->via[0] = gl->via[1];
    gl->nvia--;
}

// towardGoal feeds the goal in as a held direction, so detours, rowing, ladders and standing up all just work.
static void towardGoal(Game *g, GameInput *in) {
    const GamePlayer *p = &g->Player;
    gameGoal *gl = &g->ptr.goal;
    gl->age++;
    double tx = gl->x, ty = gl->y;
    if (gl->nvia > 0) {
        tx = gl->via[0].x;
        ty = gl->via[0].y;
        if (hypot(tx - p->X, ty - p->Y) < game_arrive) {
            dropVia(gl); // at a ladder's end: on to the next point, which leads straight along the rungs
            gl->best = HUGE_VAL;
            gl->stall = 0;
        }
    }
    if (p->Climbing) {
        in->DY = copysign(1, ty - p->Y); // on the rungs: keep going the way the ladder leads
        return;
    }
    double d = hypot(tx - p->X, ty - p->Y);
    if (gl->nvia == 0) {
        double reach = game_arrive;
        if (gl->hasThing) {
            reach = actReach;
        }
        if (d < reach) {
            if (gl->hasThing && !g->ptr.steering) {
                in->Sit = true; // arrived: do what E would do here
            }
            if (!g->ptr.steering) {
                g->ptr.hasGoal = false;
            }
            return;
        }
    }
    if (d < gl->best - 0.5) {
        gl->best = d;
        gl->stall = 0;
    } else if (++gl->stall > goalGiveUp && !g->ptr.steering) {
        g->ptr.hasGoal = false; // can't get any closer: give up quietly
        return;
    }
    if (d > 0) {
        in->DX = (tx - p->X) / d;
        in->DY = (ty - p->Y) / d;
        // a far goal is hurried to, a near one walked to, so the walker also slows as it arrives
        if (in->HurryFar) {
            in->Hurry = fmin(1, fmax(0, (d - hurryNear) / (hurryFar - hurryNear)));
        }
    }
}

// usePointer turns the pointer into this tick's input: a direction toward the goal, or E on arrival.
void game_Game_usePointer(Game *g, GameInput *in) {
    gamePointer *pt = &g->ptr;
    if (in->PX != pt->x || in->PY != pt->y || !in->Pointer) {
        pt->still = 0;
    } else {
        pt->still++;
    }
    pt->x = in->PX;
    pt->y = in->PY;
    pt->on = in->Pointer;
    pt->hover = (gameHit){0};
    pt->hovering = false;
    if (pt->on && pt->still < game_cursorRest) { // no hover once the cursor has faded: a resting mouse says nothing
        gameHit h;
        if (under(g, pt->x, pt->y, &h) && (!h.walker || canSitHere(g))) {
            pt->hover = h;
            pt->hovering = true;
        }
    }
    bool keys = hypot(in->DX, in->DY) > 0.01;
    if (keys) {
        pt->hasGoal = false; // the last input wins
        pt->steering = false;
    }
    if (!pt->on || !in->Down) {
        if (pt->steering) {
            pt->hasGoal = false; // let go of a steer and the walker stops
            if (!pt->moved && pt->hasClicked) {
                pt->goal = pt->clicked; // a slow click that never moved: still go there, and do what it pointed at
                pt->hasGoal = true;
            }
        }
        pt->held = 0;
        pt->steering = false;
        pt->moved = false;
        pt->hasClicked = false;
    } else if (pt->held == 0) {
        pt->held = 1;
        pt->press = (Point){pt->x, pt->y};
        click(g);
        pt->hasClicked = pt->hasGoal;
        pt->clicked = pt->goal;
    } else {
        pt->held++;
        int dx = pt->x - pt->press.x, dy = pt->y - pt->press.y;
        if (dx * dx + dy * dy >= dragToSteer * dragToSteer) {
            pt->moved = true;
        }
        if ((pt->held > holdToSteer || pt->moved) && !keys) {
            // held: the target follows the cursor and no ring is shown
            double x, y;
            if (game_Game_pick(g, pt->x, pt->y, &x, &y)) {
                pt->steering = true;
                pt->goal = (gameGoal){.x = x, .y = y, .best = HUGE_VAL};
                pt->hasGoal = true;
            }
        }
    }
    // a moved mouse is a destination; sitting, wandering or a click on a thing aren't interrupted by a nudge
    bool inside =
        pt->x >= followEdge && pt->y >= followEdge && pt->x < g->view.w - followEdge && pt->y < g->view.h - followEdge;
    if (in->Follow && pt->on && pt->still == 0 && !in->Down && !keys && inside && !g->Player.Sitting && !g->Wandering &&
        !(pt->hasGoal && pt->goal.hasThing)) {
        double x, y;
        if (game_Game_pick(g, pt->x, pt->y, &x, &y)) {
            pt->goal = (gameGoal){.x = x, .y = y, .best = HUGE_VAL};
            pt->hasGoal = true;
        }
    }
    if (pt->hasGoal && !keys) {
        towardGoal(g, in);
    }
}

// pointerPrompt is the bottom card while hovering something a click would act on.
const char *game_Game_pointerPrompt(Game *g) {
    if (!g->ptr.hovering) {
        return "";
    }
    if (g->ptr.hover.walker) {
        if (g->Player.Sitting) {
            return "click  stand up";
        }
        return "click  sit here";
    }
    const char *a = actionable(g->ptr.hover.thing);
    snprintf(g->prompt, sizeof g->prompt, "click  %s", a ? a : "");
    return g->prompt;
}

static const char *const cursorRows[] = {
    "o.......", "oo......", "oco.....", "occo....", "occco...",
    "occcco..", "occccco.", "occcoooo", "ooco....", "o..oo...",
};

static const Color cursorCream = {0xfc, 0xec, 0xc8, 255};
static const Color cursorPlum = {0x3a, 0x26, 0x3e, 255};

static bool opaqueAt(const ArtSprite *s, int sx, int sy) {
    return pt_in(pt(sx, sy), s->Img->rect) && image_at(s->Img, sx, sy).a != 0;
}

// drawPointer adds the hover outline and the destination ring on top of the finished frame.
void game_Game_drawPointer(Game *g, Image *img, int ox, int oy) {
    const gamePointer *pt = &g->ptr;
    if (pt->hovering) {
        gameDrawable e = pt->hover.e;
        const ArtSprite *s = e.s;
        int bw = rect_dx(s->Img->rect), bh = rect_dy(s->Img->rect);
        for (int sy = -1; sy <= bh; sy++) {
            for (int sx = -1; sx <= bw; sx++) {
                if (!opaqueAt(s, sx, sy) && (opaqueAt(s, sx + 1, sy) || opaqueAt(s, sx - 1, sy) ||
                                             opaqueAt(s, sx, sy + 1) || opaqueAt(s, sx, sy - 1))) {
                    int dx = sx - s->AX;
                    if (e.flip) {
                        dx = s->AX - sx;
                    }
                    image_set(img, e.x + dx, e.y + sy - s->AY, cursorCream);
                }
            }
        }
    }
    if (pt->hasGoal && pt->goal.ring) {
        const gameGoal *gl = &pt->goal;
        int x = (int)gl->x - ox;
        int y = (int)floor(gl->y * art_Squash - world_World_Surface(g->World, gl->x, gl->y)) - oy;
        double r = 3 + fmin((double)gl->age, 4);
        if (gl->age > 4) {
            r = 5 + sin((double)gl->age * 0.07);
        }
        for (int ai = 0; (double)ai * 0.12 < 2 * M_PI; ai++) {
            double a = (double)ai * 0.12;
            int px = x + (int)round(cos(a) * r), py = y + (int)round(sin(a) * r * 0.5);
            const gameView *v = &g->view;
            if (px < 0 || py < 0 || px >= v->w || py >= v->h || (int)v->rows[py * v->w + px] > (int)gl->y + 8) {
                continue; // hidden behind nearer ground, like anything else standing there
            }
            if (art_Bayer(px, py) < 0.8) {
                image_set(img, px, py, cursorCream);
            }
        }
    }
}

// Cursor is where to draw the pointer, in frame pixels, while it should show; the window draws it above the cards.
bool game_Game_Cursor(Game *g, int *x, int *y) {
    x[0] = g->ptr.x;
    y[0] = g->ptr.y;
    return g->ptr.on && g->ptr.still < game_cursorRest;
}

// CursorImage is the pixel cursor: cream with a plum edge, at the art's own pixel size.
Image *game_CursorImage(void) {
    int w = (int)strlen(cursorRows[0]), h = (int)(sizeof cursorRows / sizeof cursorRows[0]);
    Image *img = image_new(rect(0, 0, w, h));
    for (int j = 0; j < h; j++) {
        for (int i = 0; i < w; i++) {
            if (cursorRows[j][i] == 'o') {
                image_set(img, i, j, cursorPlum);
            } else if (cursorRows[j][i] == 'c') {
                image_set(img, i, j, cursorCream);
            }
        }
    }
    return img;
}
