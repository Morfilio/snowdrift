// Snow that lost its hold: clumps that crack off a window's edge, tumble down
// over whatever is there now and crumble on the way, and the powder they leave.
#pragma once
#include "sim.h"

#define LUMPS 400
#define POWDER 3000
#define LUMP_WIDTH 46

// Each is a row of columns from edge to edge. Until it comes loose it is the
// stretch of bank it was, joined to its neighbours; then it rolls up.
typedef struct {
  float x, y, vx, vy, angle, spin;
  float wait, left; // until it comes loose, and then until it crumbles
  float from;       // the edge it lay on
  float pull, loose; // its own weight, and how far it has rolled up
  int width;
  float squeeze, lean[2]; // how much narrower it gets, and the slant of its ends
  float was[LUMP_WIDTH + 1], hung[LUMP_WIDTH + 1]; // above the edge and below it, as it lay
  float top[LUMP_WIDTH + 1], low[LUMP_WIDTH + 1];  // and rolled up
} Lump;

static float lump_top(const Lump *l, int k) { return l->was[k] + (l->top[k] - l->was[k]) * smooth(l->loose); }
static float lump_low(const Lump *l, int k) { return l->hung[k] + (l->low[k] - l->hung[k]) * smooth(l->loose); }
static float lump_x(const Lump *l, int k) { return (k - l->width / 2.0f) * (1 + (l->squeeze - 1) * smooth(l->loose)); }

typedef struct { float x, y, vx, vy, left, life, pull; uint8_t depth; } Grain;

typedef struct { Lump lumps[LUMPS]; Grain grains[POWDER]; int lump_count, grain_count; } Debris;

static Grain *grain(Debris *d, float x, float y, float vx, float vy, float life, float pull) {
  if (d->grain_count == POWDER) return NULL;
  Grain *g = &d->grains[d->grain_count++];
  *g = (Grain){ x, y, vx, vy, life, life, pull, rnd() < 0.5f ? 1 : rnd() < 0.7f ? 2 : 3 };
  return g;
}

static void puff(Debris *d, float x, float y, float spread, float vx, float vy, float burst, int count) {
  while (count-- > 0) {
    float way = 2 * (float)M_PI * rnd(), v = burst * rnd(), drag = 0.4f + 0.6f * rnd();
    grain(d, x + (rnd() - 0.5f) * spread, y - 3 * rnd(), vx * drag + v * cosf(way), vy * drag + v * sinf(way), 0.5f + 1.2f * rnd() * rnd(), 330);
  }
}

// Powder too fine to see the grains of.
static void mist(Debris *d, float x, float y, float vx, float vy) {
  Grain *g = grain(d, x, y, vx + (rnd() - 0.5f) * 50, vy, 0.5f + 0.6f * rnd(), 120);
  if (g) g->depth = 0;
}

// Gives a clump the lopsided round shape that much snow rolls up into.
static void lump_roll(Lump *l, float area) {
  float longer = 1.2f + 0.8f * rnd(), half = fminf(sqrtf(area * longer / (float)M_PI), l->width * 0.55f), tall = area / ((float)M_PI * half);
  float bumps = 6.2832f * rnd(), dents = 6.2832f * rnd();
  l->squeeze = 2 * half / l->width;
  for (int k = 0; k <= l->width; k++) {
    float across = 2.0f * k / l->width - 1, round = tall * sqrtf(fmaxf(0, 1 - across * across));
    l->top[k] = round * (1 + 0.22f * sinf(bumps + across * 2.6f) + 0.06f * sinf(dents + across * 6));
    l->low[k] = round * (1 + 0.22f * sinf(dents + across * 2.2f) + 0.06f * sinf(bumps + across * 7));
  }
}

static float bank_column(const Bank *b, int i, bool below) {
  if (i < 0 || i >= b->width || b->hidden[i]) return 0;
  return below ? bank_hang(b, i) : bank_height(b, i);
}

// Breaks a stretch of a bank off in one piece.
static void crack_off(Debris *d, Bank *b, int from, int width, float wait, float vx, float vy, float lean0, float lean1) {
  if (from < 0) from = 0;
  if (width > LUMP_WIDTH) width = LUMP_WIDTH;
  if (from + width > b->width) width = b->width - from;
  float sum = 0;
  for (int k = 0; k < width; k++) sum += bank_column(b, from + k, false) + bank_column(b, from + k, true);
  if (width >= 5 && sum / width > 0.4f && d->lump_count < LUMPS) {
    Lump *l = &d->lumps[d->lump_count++];
    *l = (Lump){ .x = b->x + from + width / 2.0f, .y = b->y, .from = b->y, .vx = vx + (rnd() - 0.5f) * 70, .vy = vy, .spin = (rnd() - 0.5f) * 260 / (width + 14),
      .wait = wait, .left = 0.3f + 0.9f * rnd(), .width = width, .pull = 700 + 500 * rnd(), .lean = { lean0, lean1 } };
    // Its ends lie on the cuts, halfway between two columns of the bank.
    for (int k = 0; k <= width; k++) {
      int at = from + k;
      l->was[k] = (bank_column(b, at - 1, false) + bank_column(b, at, false)) / 2;
      l->hung[k] = (bank_column(b, at - 1, true) + bank_column(b, at, true)) / 2;
    }
    lump_roll(l, sum * 1.2f);
  } else if (sum > 6) puff(d, b->x + from + width / 2.0f, b->y, width, vx, vy, 40, 1 + (int)(sum / 30));
}

// A clump too big to hold falls apart in two.
static void lump_split(Debris *d, const Lump *whole, float area) {
  for (int side = -1; side <= 1; side += 2) {
    if (d->lump_count == LUMPS) return;
    Lump *l = &d->lumps[d->lump_count++];
    float part = area * (0.3f + 0.2f * rnd());
    *l = (Lump){ .x = whole->x + side * whole->width * whole->squeeze * 0.22f * cosf(whole->angle), .y = whole->y, .from = whole->from,
      .vx = whole->vx + side * (15 + 45 * rnd()), .vy = whole->vy * (0.8f + 0.2f * rnd()), .angle = whole->angle, .spin = whole->spin + side * 3 * rnd(),
      .left = 0.25f + 0.7f * rnd(), .pull = whole->pull, .loose = 1, .width = (int)clampf(2.4f * sqrtf(part * 1.6f / (float)M_PI), 5, LUMP_WIDTH) };
    lump_roll(l, part);
  }
}

// Breaks everything lying on a bank loose. Cracks start in a few places and run
// along it, and it gives where there is least of it.
static void shatter(Debris *d, Bank *b) {
  float cracks[12];
  int count = 1 + b->width / 800;
  if (count > 12) count = 12;
  for (int n = 0; n < count; n++) cracks[n] = b->width * (n + rnd()) / count;
  float lean = 0;
  for (int i = 0; i < b->width;) {
    int width = 9 + (int)(rnd() * rnd() * (LUMP_WIDTH - 15)), best = width;
    for (int w = width; w <= width + 6; w++) if (bank_column(b, i + w, false) < bank_column(b, i + best, false)) best = w;
    if (i + best > b->width - 5) best = b->width - i;
    if (best > LUMP_WIDTH) best = LUMP_WIDTH;
    float away = INFINITY, next = i + best >= b->width ? 0 : 1.8f * (rnd() - 0.5f);
    for (int n = 0; n < count; n++) away = fminf(away, fabsf(i + best / 2.0f - cracks[n]));
    crack_off(d, b, i, best, away / 2200 + 0.09f * rnd(), 0, 0, lean, next);
    lean = next;
    i += best;
  }
  memset(b->share, 0, b->width * sizeof *b->share);
}

// A dragged window leaves some of its snow behind.
static void shake(Debris *d, Bank *b, float dx, float dy) {
  float chance = clampf((fabsf(dx) + fabsf(dy)) / 700, 0, 0.35f) * b->width / 40;
  for (; rnd() < chance; chance--) {
    int from = (int)(rnd() * b->width), width = 8 + (int)(18 * rnd());
    if (from + width > b->width) width = b->width - from;
    crack_off(d, b, from, width, 0, clampf(-dx * 4, -220, 220), clampf(-fabsf(dy) * 2, -120, 0) - 30 * rnd(), 0, 0);
    memset(b->share + from, 0, width * sizeof *b->share);
  }
}

// A new window pushes the air out of its way.
static void poof(Debris *d, float x, float y, float w, float h) {
  int count = (int)clampf((w + h) / 26, 24, 110);
  for (int i = 0; i < count; i++) {
    float at = rnd() * (w + 2 * h), v = 40 + 110 * rnd();
    if (at < w) grain(d, x + at, y, (at / w - 0.5f) * 160, -v, 0.5f + 0.8f * rnd(), 260);
    else grain(d, at < w + h ? x : x + w, y + (at < w + h ? at - w : at - w - h), at < w + h ? -v : v, -40 * rnd(), 0.5f + 0.8f * rnd(), 260);
  }
}

// What a gust takes off the drifts.
static void blow(Debris *d, Snow *s) {
  for (int n = 0; n < s->bank_count; n++) {
    Bank *b = &s->banks[n];
    if (b->alpha < 0.5f) continue;
    for (float tries = b->width / 260.0f; rnd() < tries; tries--) {
      int i = (int)(rnd() * b->width);
      float wind = gust_at(s, b->x + i);
      if (b->hidden[i] || bank_height(b, i) < 2 || rnd() * 190 > fabsf(wind)) continue;
      for (int k = -5; k <= 5; k++) if (i + k >= 0 && i + k < b->width) b->share[i + k] *= 0.985f;
      grain(d, b->x + i, b->y - bank_height(b, i), wind * (0.8f + 0.9f * rnd()), -12 - 35 * rnd(), 0.6f + 0.9f * rnd(), 55);
    }
  }
}

// Whether a clump coming down stays on a bank it meets.
static bool lump_lands(Debris *d, Snow *s, Lump *l, float y0, float y1, float chance) {
  for (int n = 0; n < s->bank_count; n++) {
    Bank *b = &s->banks[n];
    int at = (int)floorf(l->x - b->x);
    if (b->alpha < 0.3f || at < 0 || at >= b->width || b->hidden[at] || y0 >= b->y || y1 < b->y || rnd() >= chance) continue;
    for (int k = 0; k <= l->width; k++) {
      int i = (int)floorf(l->x + lump_x(l, k) - b->x);
      if (i >= 0 && i < b->width && b->depth[i] > 0.5f) b->share[i] = fminf(1, b->share[i] + (l->top[k] + l->low[k]) * l->squeeze * 0.6f / b->depth[i]);
    }
    puff(d, l->x, b->y - 4, l->width, 0, -30, 60, 3 + l->width / 8);
    return true;
  }
  return false;
}

static void debris_step(Debris *d, Snow *s, float dt) {
  float height = s->height;
  for (int i = d->lump_count - 1; i >= 0; i--) {
    Lump *l = &d->lumps[i];
    float before = l->y;
    bool gone = false;
    if (l->wait > 0) {
      if ((l->wait -= dt) > 0) continue;
      puff(d, l->x, l->y, l->width, 0, 10, 45, 1 + l->width / 14);
      // The next window often has its edge in the very same place.
      gone = lump_lands(d, s, l, l->y - 14, l->y + 14, 0.15f);
    }
    l->vy += l->pull * dt;
    l->loose = fminf(1, l->loose + dt / 0.22f);
    l->x += l->vx * dt;
    l->y += l->vy * dt;
    l->angle += l->spin * smooth(l->loose) * dt;
    if (!gone && l->y > l->from + 20) gone = lump_lands(d, s, l, before, l->y, 0.5f);
    if (rnd() < 14 * dt) puff(d, l->x, l->y, l->width, l->vx * 0.5f, l->vy * 0.6f, 35, 1);
    if (!gone && ((l->left -= dt) <= 0 || l->y > height)) {
      float area = 0;
      for (int k = 0; k < l->width; k++) area += (l->top[k] + l->low[k]) * l->squeeze;
      bool splits = l->y <= height && area > 90;
      puff(d, l->x, fminf(l->y, height), l->width * l->squeeze, l->vx, l->y > height ? -l->vy * 0.15f : l->vy * 0.55f, 90, splits ? 3 : 4 + (int)(area / 25));
      mist(d, l->x, fminf(l->y, height), l->vx * 0.4f, l->y > height ? -30 : l->vy * 0.3f);
      if (splits) { Lump whole = *l; lump_split(d, &whole, area); }
      gone = true;
    }
    if (gone) *l = d->lumps[--d->lump_count];
  }
  float keep = expf(-1.9f * dt);
  for (int i = d->grain_count - 1; i >= 0; i--) {
    Grain *g = &d->grains[i];
    g->vx = g->vx * keep + s->breeze * (1 - keep);
    g->vy = g->vy * keep + g->pull * dt;
    g->x += g->vx * dt;
    g->y += g->vy * dt;
    if ((g->left -= dt) <= 0 || g->y > height + 5) *g = d->grains[--d->grain_count];
  }
}
