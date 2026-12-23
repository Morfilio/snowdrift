// Snow that lost its hold: clumps that crack off a window's edge, tumble down
// over whatever is there now and crumble on the way, and the powder they leave.
#pragma once
#include "sim.h"

#define LUMPS 400
#define POWDER 3000
#define LUMP_WIDTH 46

typedef struct {
  float x, y, vx, vy, angle, spin;
  float wait, left; // until it comes loose, and then until it crumbles
  float from;        // the edge it lay on
  float pull, loose; // its own weight, and how far it has clumped together
  int width;
  float deep[LUMP_WIDTH], under[LUMP_WIDTH];
} Lump;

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

// Breaks a stretch of a bank off in one piece.
static void crack_off(Debris *d, Bank *b, int from, int width, float wait, float vx, float vy) {
  if (from < 0) from = 0;
  if (width > LUMP_WIDTH) width = LUMP_WIDTH;
  if (from + width > b->width) width = b->width - from;
  float sum = 0;
  int covered = 0;
  for (int k = 0; k < width; k++) { sum += bank_height(b, from + k); covered += b->hidden[from + k]; }
  if (width >= 5 && sum / width > 0.8f && covered * 2 < width && d->lump_count < LUMPS) {
    Lump *l = &d->lumps[d->lump_count++];
    *l = (Lump){ .x = b->x + from + width / 2.0f, .y = b->y, .from = b->y, .vx = vx + (rnd() - 0.5f) * 90, .vy = vy, .spin = (rnd() - 0.5f) * 220 / (width + 14),
      .wait = wait, .left = 0.35f + 1.2f * rnd(), .width = width, .pull = 700 + 600 * rnd() };
    float bumps = 6.2832f * rnd(), bulk = fminf(13, width * (0.2f + 0.25f * rnd()));
    for (int k = 0; k < width; k++) {
      float across = (k + 0.5f) / width * 2 - 1, round = sqrtf(1 - across * across);
      l->deep[k] = bank_height(b, from + k) * fminf(1, round * 1.6f);
      l->under[k] = bulk * round * (0.85f + 0.22f * sinf(bumps + across * 2.2f) + 0.08f * sinf(bumps * 3 + across * 5));
    }
  } else if (sum > 6 && covered * 2 < width) puff(d, b->x + from + width / 2.0f, b->y, width, vx, vy, 40, 1 + (int)(sum / 30));
  for (int k = 0; k < width; k++) b->share[from + k] = 0;
}

// Breaks everything lying on a bank loose, starting from one crack.
static void shatter(Debris *d, Bank *b) {
  float crack = b->width * rnd();
  for (int i = 0; i < b->width;) {
    int width = 10 + (int)(rnd() * rnd() * (LUMP_WIDTH - 10));
    crack_off(d, b, i, width, 0.22f * fabsf(i - crack) / b->width + 0.4f * rnd() * rnd(), 0, -60 * rnd());
    i += width;
  }
}

// A dragged window leaves some of its snow behind.
static void shake(Debris *d, Bank *b, float dx, float dy) {
  float chance = clampf((fabsf(dx) + fabsf(dy)) / 700, 0, 0.35f) * b->width / 40;
  for (; rnd() < chance; chance--)
    crack_off(d, b, (int)(rnd() * b->width), 8 + (int)(18 * rnd()), 0, clampf(-dx * 4, -220, 220), clampf(-fabsf(dy) * 2, -120, 0) - 30 * rnd());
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
    for (int k = 0; k < l->width; k++) {
      int i = at - l->width / 2 + k;
      if (i >= 0 && i < b->width && b->depth[i] > 0.5f) b->share[i] = fminf(1, b->share[i] + (l->deep[k] + l->under[k]) * 0.6f / b->depth[i]);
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
      puff(d, l->x, l->y, l->width, 0, 10, 60, 1 + l->width / 8);
      // The next window often has its edge in the very same place.
      gone = lump_lands(d, s, l, l->y - 14, l->y + 14, 0.15f);
    }
    l->vy += l->pull * dt;
    l->loose = fminf(1, l->loose + dt / 0.12f);
    l->x += l->vx * dt;
    l->y += l->vy * dt;
    l->angle += l->spin * dt;
    if (!gone && l->y > l->from + 20) gone = lump_lands(d, s, l, before, l->y, 0.5f);
    if (rnd() < 14 * dt) puff(d, l->x, l->y, l->width, l->vx * 0.5f, l->vy * 0.6f, 35, 1);
    if (!gone && ((l->left -= dt) <= 0 || l->y > height)) {
      puff(d, l->x, fminf(l->y, height), l->width, l->vx, l->y > height ? -l->vy * 0.15f : l->vy * 0.55f, 120, 4 + l->width / 4);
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
