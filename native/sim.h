// The snow itself: air the pointer stirs, flakes it carries, and banks lying on
// windows. Lengths are logical pixels with y down; one step is 1/30 second.
#pragma once
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define STEP (1.0f / 30.0f)
#define FALLING 4000 // room for heavy snow; NORMAL is what starlink.com has
#define NORMAL 2000
#define THROWN 400
#define FLAKES (FALLING + THROWN)
#define DEPTHS 5
#define CRYSTAL 4   // the few closest ones, near enough to see their shape

typedef struct { float share, radius, blur, opacity, fall, air; bool lands; } Depth;
static const Depth DEPTH[DEPTHS] = {
  { 0.04f, 11.0f, 1.00f, 0.10f, 0.012f, 0.05f, false },
  { 0.485f, 0.8f, 0.40f, 0.45f, 0.025f, 0.10f, false },
  { 0.33f, 1.4f, 0.35f, 0.60f, 0.045f, 0.16f, true },
  { 0.13f, 2.6f, 0.45f, 0.50f, 0.065f, 0.22f, true },
  { 0.015f, 6.5f, 0.30f, 0.85f, 0.072f, 0.25f, true },
};

// From 0 up to, but never, 1: 23 bits are what a float holds exactly.
static float rnd(void) { return (float)(random() >> 8) / 8388608.0f; }
static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }

// ---- air: a coarse fluid, in cells per second -------------------------------

#define GW 48
#define GH 27
#define GN (GW * GH)

typedef struct { float u[GN], v[GN]; bool moving; } Air;

static inline int cell(int x, int y) {
  x = x < 0 ? 0 : x >= GW ? GW - 1 : x;
  y = y < 0 ? 0 : y >= GH ? GH - 1 : y;
  return y * GW + x;
}

static float sample(const float *f, float x, float y) {
  float fx = floorf(x), fy = floorf(y), ax = x - fx, ay = y - fy;
  int i = (int)fx, j = (int)fy;
  float top = f[cell(i, j)] * (1 - ax) + f[cell(i + 1, j)] * ax;
  float low = f[cell(i, j + 1)] * (1 - ax) + f[cell(i + 1, j + 1)] * ax;
  return top * (1 - ay) + low * ay;
}

// The pointer drags the air around it along: u, v in cells per second.
static void air_push(Air *a, float x, float y, float u, float v, float cw, float ch, float reach) {
  float span = reach * 3.5f;
  for (int j = (int)((y - span) / ch - 0.5f); j <= (int)((y + span) / ch + 0.5f); j++)
    for (int i = (int)((x - span) / cw - 0.5f); i <= (int)((x + span) / cw + 0.5f); i++) {
      if (i < 0 || j < 0 || i >= GW || j >= GH) continue;
      float dx = (i + 0.5f) * cw - x, dy = (j + 0.5f) * ch - y;
      float mix = 0.2f * expf(-(dx * dx + dy * dy) / (reach * reach));
      int c = j * GW + i;
      a->u[c] += (u - a->u[c]) * mix;
      a->v[c] += (v - a->v[c]) * mix;
    }
  a->moving = true;
}

static void air_step(Air *a) {
  if (!a->moving) return;
  static float p[GN], q[GN];

  // The air carries its own motion.
  for (int j = 0; j < GH; j++)
    for (int i = 0; i < GW; i++) {
      int c = j * GW + i;
      float x = i - a->u[c] * STEP, y = j - a->v[c] * STEP;
      p[c] = sample(a->u, x, y);
      q[c] = sample(a->v, x, y);
    }
  memcpy(a->u, p, sizeof p);
  memcpy(a->v, q, sizeof q);

  // Keep the eddies alive that a coarse grid would smear away.
  for (int j = 0; j < GH; j++)
    for (int i = 0; i < GW; i++)
      p[j * GW + i] = 0.5f * (a->v[cell(i + 1, j)] - a->v[cell(i - 1, j)] - a->u[cell(i, j + 1)] + a->u[cell(i, j - 1)]);
  for (int j = 0; j < GH; j++)
    for (int i = 0; i < GW; i++) {
      float gx = 0.5f * (fabsf(p[cell(i + 1, j)]) - fabsf(p[cell(i - 1, j)]));
      float gy = 0.5f * (fabsf(p[cell(i, j + 1)]) - fabsf(p[cell(i, j - 1)]));
      float k = 2.5f * p[j * GW + i] * STEP / (sqrtf(gx * gx + gy * gy) + 1e-5f);
      a->u[j * GW + i] += gy * k;
      a->v[j * GW + i] -= gx * k;
    }

  float *fields[2] = { a->u, a->v };
  for (int f = 0; f < 2; f++) {
    float *s = fields[f];
    for (int j = 0; j < GH; j++)
      for (int i = 0; i < GW; i++) {
        float around = 0.25f * (s[cell(i - 1, j)] + s[cell(i + 1, j)] + s[cell(i, j - 1)] + s[cell(i, j + 1)]);
        p[j * GW + i] = s[j * GW + i] + (around - s[j * GW + i]) * 1.5f * STEP;
      }
    memcpy(s, p, sizeof p);
  }

  // Air does not pile up: what flows in must swirl round and out.
  for (int j = 0; j < GH; j++)
    for (int i = 0; i < GW; i++)
      q[j * GW + i] = 0.5f * (a->u[cell(i + 1, j)] - a->u[cell(i - 1, j)] + a->v[cell(i, j + 1)] - a->v[cell(i, j - 1)]);
  memset(p, 0, sizeof p);
  for (int n = 0; n < 12; n++)
    for (int j = 0; j < GH; j++)
      for (int i = 0; i < GW; i++)
        p[j * GW + i] = 0.25f * (p[cell(i - 1, j)] + p[cell(i + 1, j)] + p[cell(i, j - 1)] + p[cell(i, j + 1)] - q[j * GW + i]);
  float keep = expf(-STEP / 1.4f), most = 0;
  for (int j = 0; j < GH; j++)
    for (int i = 0; i < GW; i++) {
      int c = j * GW + i;
      a->u[c] = (a->u[c] - 0.5f * (p[cell(i + 1, j)] - p[cell(i - 1, j)])) * keep;
      a->v[c] = (a->v[c] - 0.5f * (p[cell(i, j + 1)] - p[cell(i, j - 1)])) * keep;
      most = fmaxf(most, a->u[c] * a->u[c] + a->v[c] * a->v[c]);
    }
  if (most < 0.02f * 0.02f) memset(a, 0, sizeof *a);
}

// ---- banks: snow along each window's top edge, a column per pixel -----------

#define BANKS 64
#define WIDEST 8192 // columns in a bank; the snow on a wider window ends there
#define SETTLE 4.0f

typedef struct {
  uint64_t window;
  float x, y;          // the left end of the edge
  int width;
  float *depth, *share; // how deep it can get, and how much of that has fallen
  float *under;         // how far clumps can hang down over the edge
  uint8_t *hidden;      // where a window further up covers it
  int order;            // of its window, from the bottom up
  float deepest;
  double ready;        // when the window has finished moving
  double gone;         // since when it has been out of sight
  float alpha;
  bool shown, seen;
} Bank;

static float smooth(float t) { t = clampf(t, 0, 1); return t * t * (3 - 2 * t); }

static float next_random(uint32_t *seed) {
  *seed ^= *seed << 13; *seed ^= *seed >> 17; *seed ^= *seed << 5;
  return (*seed >> 8) / 16777216.0f;
}

// Adds a smooth wave of random height, between -amount and amount.
static void wave(float *out, int width, float spacing, float amount, uint32_t *seed) {
  spacing *= 0.7f + 0.6f * next_random(seed);
  float at = next_random(seed), a = 2 * next_random(seed) - 1, z = 2 * next_random(seed) - 1;
  for (int i = 0; i < width; i++) {
    if ((at += 1 / spacing) >= 1) { at -= 1; a = z; z = 2 * next_random(seed) - 1; }
    out[i] += amount * (a + (z - a) * smooth(at));
  }
}

static float bank_height(const Bank *b, int i) { return b->depth[i] * b->share[i]; }
static float bank_hang(const Bank *b, int i) { return b->under[i] * smooth((b->share[i] - 0.4f) / 0.5f); }

static void bank_free(Bank *b) { free(b->depth); free(b->share); free(b->under); free(b->hidden); }

// Drifts of its own for every window: deeper in the corners, bare in places,
// with clumps leaning out over the edge where there is enough to hold them.
// Without the memory for it the bank stays as it was, and this returns false.
static bool bank_shape(Bank *b, int width) {
  if (width < 1 || width > WIDEST) return false;
  uint32_t seed = (uint32_t)(b->window >> 4) * 2654435761u | 1u;
  for (int i = 0; i < 4; i++) next_random(&seed);
  float *depth = calloc(width, sizeof(float)), *share = calloc(width, sizeof(float));
  float *under = calloc(width, sizeof(float)), *bare = calloc(width, sizeof(float));
  uint8_t *hidden = calloc(width, 1);
  if (!depth || !share || !under || !bare || !hidden) {
    free(depth); free(share); free(under); free(bare); free(hidden);
    return false;
  }
  // A resized window keeps its snow, stretched along the new edge.
  if (b->share)
    for (int i = 0; i < width; i++) share[i] = b->share[(int)((int64_t)i * b->width / width)];
  wave(depth, width, 210, 0.34f, &seed);
  wave(depth, width, 70, 0.17f, &seed);
  wave(depth, width, 24, 0.07f, &seed);
  wave(bare, width, 130, 0.75f, &seed);
  wave(bare, width, 45, 0.25f, &seed);
  float left = 0.35f + 0.4f * next_random(&seed), right = 0.35f + 0.4f * next_random(&seed);
  b->deepest = 0.01f;
  for (int i = 0; i < width; i++) {
    float corner = left * expf(-i / 60.0f) + right * expf(-(width - 1 - i) / 60.0f);
    float stays = fmaxf(smooth((bare[i] + 0.52f) / 0.35f), smooth(corner * 3 - 0.3f));
    float end = fminf(1, fminf(i + 0.5f, width - i - 0.5f) / 8);
    depth[i] = 11.0f * clampf(0.52f + depth[i] + corner, 0.12f, 1.2f) * stays * sqrtf(1 - (1 - end) * (1 - end));
    b->deepest = fmaxf(b->deepest, depth[i]);
  }
  for (int n = width / 75 + 1; n > 0; n--) {
    float middle = width * next_random(&seed), half = 9 + 26 * next_random(&seed), drop = 2.5f + 4.5f * next_random(&seed);
    for (int i = (int)fmaxf(0, middle - half); i < width && i < middle + half; i++) {
      float t = (i - middle) / half, hold = smooth((depth[i] - 2.5f) / 3);
      if (t > -1) under[i] = fmaxf(under[i], drop * powf(1 - t * t, 0.7f) * hold);
    }
  }
  for (int i = 0; i < width; i++) under[i] = fmaxf(under[i], 1.2f * smooth((depth[i] - 1) / 4));
  free(bare);
  bank_free(b);
  b->depth = depth; b->share = share; b->under = under; b->hidden = hidden; b->width = width;
  return true;
}

static void bank_settle(Bank *b) {
  float t = SETTLE * STEP, before = b->share[0];
  for (int i = 0; i < b->width; i++) {
    float own = b->share[i], after = i + 1 < b->width ? b->share[i + 1] : own;
    b->share[i] = fminf(1, own + t * (before + after - 2 * own));
    before = own;
  }
}

// What fell on it in the seconds nobody was looking.
static void bank_catch_up(Bank *b, float seconds) {
  float fallen = 0.85f * (1 - expf(-fmaxf(0, seconds) / 30));
  for (int i = 0; i < b->width; i++) b->share[i] += (1 - b->share[i]) * fallen;
}

static float flake_snow(float radius) { return 1.2f * (float)M_PI * radius * radius; }

// ---- everything together ----------------------------------------------------

typedef struct {
  float width, height;
  float x[FLAKES], y[FLAKES], shown[FLAKES]; // shown fades flakes in as windows uncover them
  float vx[FLAKES], vy[FLAKES], fall[FLAKES], rate[FLAKES], swing[FLAKES];
  uint8_t depth[FLAKES];
  float left[FLAKES];  // for thrown ones, the seconds before they are gone
  int falling, thrown;
  float amount;        // of snow, where 1 is starlink.com's
  double time;
  float ahead;         // seconds from the last step to the moment being drawn
  float breeze, prevailing;                      // the wind now, and today's
  double gust_starts; float gust;                // sideways; its sign is its way
  bool calm;
  Air air;
  Bank banks[BANKS];
  int bank_count;
} Snow;

static int any_depth(bool landing) {
  float total = 0;
  for (int d = 0; d < DEPTHS; d++) if (!landing || (DEPTH[d].lands && d != CRYSTAL)) total += DEPTH[d].share;
  float pick = rnd() * total;
  for (int d = 0; d < DEPTHS; d++) {
    if (landing && (!DEPTH[d].lands || d == CRYSTAL)) continue;
    if ((pick -= DEPTH[d].share) < 0) return d;
  }
  return DEPTHS - 1;
}

static void flake_make(Snow *s, int i, int depth) {
  s->depth[i] = depth;
  s->fall[i] = DEPTH[depth].fall * (0.8f + 0.4f * rnd()) * s->height;
  s->rate[i] = 0.6f + rnd();
  s->swing[i] = 2 * (float)M_PI * rnd();
  s->shown[i] = 1;
}

static int snow_wanted(const Snow *s) {
  return (int)fminf(FALLING, NORMAL * s->amount * fminf(1, s->width / s->height / 2));
}

static void flake_drop(Snow *s, int i) {
  flake_make(s, i, any_depth(false));
  s->x[i] = rnd() * s->width;
  s->y[i] = -0.01f * s->height;
  s->vx[i] = s->breeze;
  s->vy[i] = s->fall[i];
}

static void snow_size(Snow *s, float width, float height) {
  s->width = width;
  s->height = height;
  s->thrown = 0;
  if (s->amount <= 0) s->amount = 1;
  s->falling = snow_wanted(s);
  s->gust_starts = s->time + 8 + 10 * rnd();
  for (int i = 0; i < s->falling; i++) {
    flake_drop(s, i);
    s->y[i] = rnd() * height;
  }
}

// ---- wind: a breeze that keeps turning, and now and then a gust that crosses
// the screen from the side it blows from ---------------------------------------

#define GUST 3.6f

static float gust_at(const Snow *s, float x) {
  if (s->calm) return 0;
  float t = (float)(s->time - s->gust_starts) - (s->gust > 0 ? x : s->width - x) / 1300;
  return t <= 0 || t >= GUST ? 0 : s->gust * smooth(t / 0.7f) * smooth((GUST - t) / (GUST - 0.7f));
}

static void wind_step(Snow *s) {
  if (s->calm) return;
  s->breeze = s->prevailing + 17 * (float)sin(s->time * 0.11) + 9 * (float)sin(s->time * 0.043 + 2);
  if (s->time > s->gust_starts + GUST + s->width / 1300) {
    s->gust_starts = s->time + 14 + 26 * rnd();
    s->gust = (90 + 120 * rnd()) * ((s->breeze > 0) == (rnd() < 0.8f) ? 1 : -1);
  }
}

// Whether a flake that fell from y0 to y1 came to rest on a bank.
static bool snow_lands(Snow *s, float x, float y0, float y1, float radius) {
  for (int n = 0; n < s->bank_count; n++) {
    Bank *b = &s->banks[n];
    int at = (int)floorf(x - b->x);
    if (b->alpha < 0.5f || at < 0 || at >= b->width || b->depth[at] < 0.5f || b->hidden[at]) continue;
    float top = b->y - b->depth[at] * b->share[at];
    if (y0 >= top || y1 < top) continue;
    if (rnd() >= 0.5f) return false;
    // It counts for more than its size, the more so on a bare edge and in light
    // snow, or drifts would take minutes to show. That goes into its reach, not
    // its height, so no single flake makes a bump.
    float spread = fmaxf(1, radius * 2), peak = fminf(1.8f, flake_snow(radius) / (spread * sqrtf(2 * (float)M_PI))) / b->deepest;
    spread *= (1 + 3 * (1 - b->share[at])) / fminf(1, s->amount);
    int reach = (int)ceilf(spread * 3);
    for (int i = at - reach; i <= at + reach; i++)
      if (i >= 0 && i < b->width)
        b->share[i] = fminf(1, b->share[i] + peak * expf(-(float)((i - at) * (i - at)) / (2 * spread * spread)));
    return true;
  }
  return false;
}

static void snow_throw(Snow *s, float x, float y, float amount, float vx, float vy) {
  float speed = fminf(0.8f * s->height, hypotf(vx, vy)), angle = atan2f(vy, vx);
  while (s->thrown < THROWN) {
    int depth = any_depth(true);
    float cost = flake_snow(DEPTH[depth].radius);
    if (amount <= 0 || amount < rnd() * cost) return;
    amount -= cost;
    int i = FALLING + s->thrown++;
    flake_make(s, i, depth);
    s->x[i] = x + (rnd() - 0.5f) * 8;
    s->y[i] = y;
    float v = speed * (0.5f + rnd()), way = angle + 0.6f * (2 * rnd() - 1);
    s->vx[i] = v * cosf(way);
    s->vy[i] = v * sinf(way);
    // It falls in front of the windows, so it does not hang about.
    s->fall[i] *= 2.2f;
    s->left[i] = 3.5f + 2 * rnd();
  }
}

// Clears the snow a pointer of the given reach passed through, and throws it.
static void snow_brush(Snow *s, float x0, float y0, float x1, float y1, float vx, float vy) {
  const float reach = 10;
  int points = (int)(hypotf(x1 - x0, y1 - y0) / 2) + 2;
  for (int n = 0; n < s->bank_count; n++) {
    Bank *b = &s->banks[n];
    if (b->alpha < 0.5f || fmaxf(y0, y1) + reach < b->y - b->deepest || fminf(y0, y1) - reach > b->y + 8) continue;
    int first = (int)fmaxf(0, floorf(fminf(x0, x1) - reach - b->x));
    int last = (int)fminf(b->width - 1, ceilf(fmaxf(x0, x1) + reach - b->x));
    float amount = 0, highest = b->y;
    for (int i = first; i <= last; i++) {
      float snow = b->depth[i] * b->share[i];
      float high = INFINITY, low = -INFINITY;
      // Only the points beside this column can touch it.
      int p0 = 0, p1 = points - 1;
      if (fabsf(x1 - x0) > 1) {
        float at = (b->x + i + 0.5f - x0) / (x1 - x0) * p1, wide = reach / fabsf(x1 - x0) * p1 + 1;
        p0 = (int)fmaxf(0, floorf(at - wide));
        p1 = (int)fminf(p1, ceilf(at + wide));
      }
      for (int p = p0; p <= p1; p++) {
        float t = (float)p / (points - 1), away = b->x + i + 0.5f - (x0 + (x1 - x0) * t);
        if (fabsf(away) >= reach) continue;
        float half = sqrtf(reach * reach - away * away), y = y0 + (y1 - y0) * t;
        high = fminf(high, y - half);
        low = fmaxf(low, y + half);
      }
      if (snow > 0 && !b->hidden[i] && low > b->y - snow && high < b->y + bank_hang(b, i)) {
        float left = clampf(b->y - low, 0, snow);
        amount += snow - left;
        highest = fminf(highest, b->y - snow);
        b->share[i] = left / b->depth[i];
      }
      if ((i % 8 == 7 || i == last) && amount > 0) {
        snow_throw(s, b->x + i - 4, highest, amount, vx * 0.3f, fminf(0, vy) * 0.3f - 0.1f * s->height);
        amount = 0;
        highest = b->y;
      }
    }
  }
}

// The pointer went from (x0,y0) to (x1,y1) during the last step.
static void snow_sweep(Snow *s, float x0, float y0, float x1, float y1) {
  float vx = (x1 - x0) / STEP, vy = (y1 - y0) / STEP;
  float cw = s->width / GW, ch = s->height / GH;
  air_push(&s->air, x1, y1, vx / cw, vy / ch, cw, ch, 0.1f * s->height);
  snow_brush(s, x0, y0, x1, y1, vx, vy);
}

static bool flake_step(Snow *s, int i, float follow) {
  const Depth *d = &DEPTH[s->depth[i]];
  float cw = s->width / GW, ch = s->height / GH;
  float u = 0.008f * s->height * sinf((float)fmod(s->time * s->rate[i], 2 * M_PI) + s->swing[i]), v = s->fall[i];
  // The closer a flake, the faster the wind seems to take it.
  u += (s->breeze + gust_at(s, s->x[i])) * (0.5f + 2.4f * d->air);
  if (s->air.moving) {
    u += sample(s->air.u, s->x[i] / cw - 0.5f, s->y[i] / ch - 0.5f) * cw * d->air;
    v += sample(s->air.v, s->x[i] / cw - 0.5f, s->y[i] / ch - 0.5f) * ch * d->air;
  }
  s->vx[i] += (u - s->vx[i]) * follow;
  s->vy[i] += (v - s->vy[i]) * follow;
  float x = s->x[i] + s->vx[i] * STEP, y = s->y[i] + s->vy[i] * STEP, edge = 0.01f * s->width;
  if (x < -edge) x += s->width + 2 * edge;
  if (x > s->width + edge) x -= s->width + 2 * edge;
  if (y > 1.01f * s->height || (d->lands && snow_lands(s, x, s->y[i], y, d->radius))) return false;
  s->x[i] = x;
  s->y[i] = y;
  return true;
}

static void flake_move(Snow *s, int to, int from) {
  #define MOVE(f) s->f[to] = s->f[from]
  MOVE(x); MOVE(y); MOVE(shown); MOVE(vx); MOVE(vy); MOVE(fall); MOVE(rate); MOVE(swing); MOVE(depth); MOVE(left);
}

static void snow_step(Snow *s) {
  s->time += STEP;
  air_step(&s->air);
  wind_step(s);
  float follow = 1 - expf(-STEP / 0.4f);
  // When the weather turns, it does so from the top down.
  int wanted = snow_wanted(s);
  for (int n = 0; n < 4 && s->falling < wanted; n++) flake_drop(s, s->falling++);
  for (int i = s->falling - 1; i >= 0; i--)
    if (!flake_step(s, i, follow)) {
      if (s->falling > wanted) flake_move(s, i, --s->falling);
      else flake_drop(s, i);
    }
  for (int i = FALLING + s->thrown - 1; i >= FALLING; i--)
    if ((s->left[i] -= STEP) <= 0 || !flake_step(s, i, follow)) flake_move(s, i, FALLING + --s->thrown);
  for (int n = 0; n < s->bank_count; n++) if (s->banks[n].alpha > 0) bank_settle(&s->banks[n]);
}
