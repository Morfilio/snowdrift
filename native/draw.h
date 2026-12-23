// Draws the snow with OpenGL ES, straight onto transparent surfaces.
#pragma once
#include <GLES3/gl3.h>
#include <stdio.h>
#include "debris.h"

typedef struct { float x0, y0, x1, y1; } Rect;

#define BANK_ABOVE 18 // how far a bank can reach either side of its edge
#define BANK_BELOW 11

static const char *FLAKE_VERTEX =
  "#version 300 es\n"
  "layout(location=0) in vec4 flake;\n" // x, y, depth and how far it has turned, strength
  "uniform vec2 size; uniform float scale, light, fade, radii[5];\n"
  "flat out int depth; flat out float turn; out float strength; out float span;\n"
  "void main() {\n"
  "  depth = int(flake.z);\n"
  "  turn = fract(flake.z) * 6.2832;\n"
  "  strength = flake.w * mix(1.0, clamp((1.0 - flake.y / size.y) / 0.45, 0.0, 1.0), fade);\n"
  "  span = 2.0 * (radii[depth] + 1.0 + light);\n"
  "  gl_PointSize = span * scale;\n"
  "  gl_Position = vec4(flake.xy / size * vec2(2, -2) + vec2(-1, 1), 0, 1);\n"
  "}\n";
static const char *FLAKE_FRAGMENT =
  "#version 300 es\n"
  "precision highp float;\n"
  "uniform float light, scale, radii[5], blurs[5], opacities[5];\n"
  "flat in int depth; flat in float turn; in float strength; in float span; out vec4 color;\n"
  "float line(vec2 p, vec2 a, vec2 way, float reach) {\n"
  "  p -= a; return length(p - way * clamp(dot(p, way), 0.0, reach));\n"
  "}\n"
  // Six arms, folded into half of one, with two pairs of twigs.
  "float crystal(vec2 p, float r) {\n"
  "  float a = atan(p.y, p.x) + turn, l = length(p);\n"
  "  a = abs(mod(a + 0.5236, 1.0472) - 0.5236);\n"
  "  p = l * vec2(cos(a), sin(a));\n"
  "  vec2 twig = vec2(0.5, 0.866);\n"
  "  float d = line(p, vec2(0), vec2(1, 0), r * 0.92);\n"
  "  d = min(d, line(p, vec2(r * 0.38, 0), twig, r * 0.27));\n"
  "  d = min(d, line(p, vec2(r * 0.66, 0), twig, r * 0.2));\n"
  "  float wide = max(0.36, 0.55 / scale);\n"
  "  return max(1.0 - smoothstep(wide * 0.6, wide + 0.75 / scale, d), 0.3 * (1.0 - smoothstep(0.0, r, l)));\n"
  "}\n"
  "void main() {\n"
  "  vec2 p = (gl_PointCoord - 0.5) * span;\n"
  "  float r = radii[depth], soft = max(r * blurs[depth], 1.0 / scale);\n"
  "  float shape = depth == 4 ? crystal(p, r) : clamp((r - length(p)) / soft, 0.0, 1.0);\n"
  "  float core = opacities[depth] * shape;\n"
  "  color = vec4(0.945, 0.965, 1.0, 1.0) * core;\n"
  // Over something light a flake needs a little shade around it to show.
  "  float shade = light * 0.5 * opacities[depth] * (1.0 - smoothstep(r * 0.5, r + 1.4, length(p - vec2(0, 0.4))));\n"
  "  color = (color + vec4(0.29, 0.43, 0.56, 1.0) * shade * (1.0 - core)) * strength;\n"
  "}\n";
static const char *BANK_VERTEX =
  "#version 300 es\n"
  "layout(location=0) in vec4 point;\n" // x, y, below the surface, thickness
  "uniform vec2 size; out vec2 at;\n"
  "void main() { at = point.zw; gl_Position = vec4(point.xy / size * vec2(2, -2) + vec2(-1, 1), 0, 1); }\n";
static const char *BANK_FRAGMENT =
  "#version 300 es\n"
  "precision highp float;\n"
  "uniform float light, scale, alpha, time; in vec2 at; out vec4 color;\n"
  "vec3 hash(vec2 p) {\n"
  "  vec3 q = fract(vec3(p.xyx) * vec3(0.1031, 0.1030, 0.0973));\n"
  "  q += dot(q, q.yxz + 33.33);\n"
  "  return fract((q.xxy + q.yxx) * q.zyx);\n"
  "}\n"
  "void main() {\n"
  "  float thick = max(at.y, 0.01), v = clamp(at.x / thick, 0.0, 1.0);\n"
  "  float inside = clamp(at.x * scale + 0.5, 0.0, 1.0), core = inside * clamp((thick - at.x) * scale + 0.5, 0.0, 1.0);\n"
  // White on top, and a cool shade only where it turns under.
  "  vec3 snow = mix(vec3(1.0), vec3(0.925, 0.95, 0.985), smoothstep(0.0, 0.6, v));\n"
  "  snow = mix(snow, vec3(0.70, 0.79, 0.90), smoothstep(0.5, 1.0, v) * smoothstep(1.0, 7.0, thick) * 0.85);\n"
  // The slope catches light from the left.
  "  snow -= vec3(0.10, 0.075, 0.04) * clamp(-dFdx(at.y) * scale, -0.3, 0.9) * (1.0 - 0.5 * v);\n"
  "  vec2 p = gl_FragCoord.xy / scale, spot = floor(p / 3.5);\n"
  "  vec3 h = hash(spot);\n"
  "  snow += (hash(floor(p * 1.6)).x - 0.5) * 0.035;\n"
  "  if (h.x > 0.86) {\n"
  "    float glint = pow(max(0.0, sin(time * (0.5 + h.y) + h.z * 40.0)), 6.0);\n"
  "    float near = 1.0 - smoothstep(0.2, 1.0, length((fract(p / 3.5) - 0.5) * 3.5 - (h.yz - 0.5)));\n"
  "    snow = mix(snow, vec3(1.0), glint * near) - vec3(0.12, 0.08, 0.03) * near * (1.0 - glint) * 0.5;\n"
  "  }\n"
  "  float shade = mix(0.18, 0.34, light) * smoothstep(-2.5, 0.0, at.x) * (1.0 - inside);\n"
  "  shade += 0.3 * inside * (1.0 - core) * (1.0 - smoothstep(0.0, 2.5, at.x - thick));\n"
  "  color = (vec4(clamp(snow, 0.0, 1.0), 1.0) * core + vec4(vec3(0.0, 0.03, 0.08) + light * vec3(0.2, 0.3, 0.38), 1.0) * shade)\n"
  "    * alpha * clamp(at.y / 0.8, 0.0, 1.0);\n"
  "}\n";

static GLuint program(const char *vertex, const char *fragment) {
  GLuint p = glCreateProgram();
  const char *sources[2] = { vertex, fragment };
  for (int i = 0; i < 2; i++) {
    GLuint s = glCreateShader(i ? GL_FRAGMENT_SHADER : GL_VERTEX_SHADER);
    glShaderSource(s, 1, &sources[i], NULL);
    glCompileShader(s);
    glAttachShader(p, s);
  }
  glLinkProgram(p);
  GLint ok;
  glGetProgramiv(p, GL_LINK_STATUS, &ok);
  if (!ok) {
    char log[2048];
    glGetProgramInfoLog(p, sizeof log, NULL, log);
    fprintf(stderr, "snow: shader: %s\n", log);
    exit(1);
  }
  return p;
}

static GLuint flake_program, bank_program, buffer, bank_buffer;
static GLint flake_at[4], bank_at[5];

static void draw_start(void) {
  flake_program = program(FLAKE_VERTEX, FLAKE_FRAGMENT);
  bank_program = program(BANK_VERTEX, BANK_FRAGMENT);
  static const char *names[5] = { "size", "scale", "light", "fade", NULL }, *bank_names[5] = { "size", "scale", "light", "alpha", "time" };
  for (int i = 0; i < 4; i++) flake_at[i] = glGetUniformLocation(flake_program, names[i]);
  for (int i = 0; i < 5; i++) bank_at[i] = glGetUniformLocation(bank_program, bank_names[i]);
  float v[3][DEPTHS];
  for (int d = 0; d < DEPTHS; d++) { v[0][d] = DEPTH[d].radius; v[1][d] = DEPTH[d].blur; v[2][d] = DEPTH[d].opacity; }
  glUseProgram(flake_program);
  glUniform1fv(glGetUniformLocation(flake_program, "radii"), DEPTHS, v[0]);
  glUniform1fv(glGetUniformLocation(flake_program, "blurs"), DEPTHS, v[1]);
  glUniform1fv(glGetUniformLocation(flake_program, "opacities"), DEPTHS, v[2]);
  glGenBuffers(1, &buffer);
  glGenBuffers(1, &bank_buffer);
  glBindBuffer(GL_ARRAY_BUFFER, buffer);
  glEnableVertexAttribArray(0);
  glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 0, 0);
  glEnable(GL_BLEND);
  glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
  glClearColor(0, 0, 0, 0);
}

static void draw_begin(const Snow *s, float scale) {
  glViewport(0, 0, (int)roundf(s->width * scale), (int)roundf(s->height * scale));
  glClear(GL_COLOR_BUFFER_BIT);
}

static void use_flakes(const Snow *s, float scale, bool light, bool fade) {
  glUseProgram(flake_program);
  glUniform2f(flake_at[0], s->width, s->height);
  glUniform1f(flake_at[1], scale);
  glUniform1f(flake_at[2], light);
  glUniform1f(flake_at[3], fade);
}

static void use_banks(const Snow *s, float scale, bool light) {
  glUseProgram(bank_program);
  glUniform2f(bank_at[0], s->width, s->height);
  glUniform1f(bank_at[1], scale);
  glUniform1f(bank_at[2], light);
  glUniform1f(bank_at[3], 1);
  glUniform1f(bank_at[4], (float)fmod(s->time, 1000));
}

// Steps are further apart than frames, so a flake is drawn where it has got to
// since the last one.
static float at_x[FLAKES], at_y[FLAKES];

static void flakes_place(const Snow *s) {
  for (int i = 0; i < FLAKES; i++) {
    at_x[i] = s->x[i] + s->vx[i] * s->ahead;
    at_y[i] = s->y[i] + s->vy[i] * s->ahead;
  }
}

static void flake_put(float *f, const Snow *s, int i, float strength) {
  f[0] = at_x[i];
  f[1] = at_y[i];
  f[2] = s->depth[i];
  if (s->depth[i] == CRYSTAL) {
    float turn = (float)fmod((s->time + s->ahead) * (s->rate[i] - 1.1f) * 0.12 + s->swing[i], 1);
    f[2] += 0.998f * (turn < 0 ? turn + 1 : turn);
  }
  f[3] = strength;
}

static void put_points(float (*data)[4], int count) {
  if (!count) return;
  glBufferData(GL_ARRAY_BUFFER, count * sizeof data[0], data, GL_STREAM_DRAW);
  glDrawArrays(GL_POINTS, 0, count);
}

// What falls over the wallpaper, leaving out every flake wholly under a window.
static void draw_back(Snow *s, float scale, const Rect *windows, int window_count, bool falling, float dt) {
  static float data[FALLING][4];
  draw_begin(s, scale);
  flakes_place(s);
  int count = 0;
  for (int i = 0; i < s->falling; i++) {
    float x = at_x[i], y = at_y[i], r = DEPTH[s->depth[i]].radius + 1;
    bool hidden = !falling;
    for (int w = 0; w < window_count && !hidden; w++)
      hidden = x - r > windows[w].x0 && x + r < windows[w].x1 && y - r > windows[w].y0 && y + r < windows[w].y1;
    s->shown[i] = hidden ? 0 : fminf(1, s->shown[i] + dt / 0.35f);
    if (!hidden) flake_put(data[count++], s, i, s->shown[i]);
  }
  // Wallpaper needs no shade around the flakes, whatever the theme.
  use_flakes(s, scale, false, true);
  put_points(data, count);
}

// The parts of the screen loose snow is in, as squares TILE wide.
#define TILE 40
#define TILE_COLUMNS 128
#define TILE_ROWS 128
typedef struct { bool on[TILE_ROWS][TILE_COLUMNS], any; } Tiles;

static void include(Tiles *t, float x, float y, float reach) {
  if (x + reach < 0 || y + reach < 0) return;
  int x0 = (int)fmaxf(0, (x - reach) / TILE), x1 = (int)fminf(TILE_COLUMNS - 1, (x + reach) / TILE);
  int y0 = (int)fmaxf(0, (y - reach) / TILE), y1 = (int)fminf(TILE_ROWS - 1, (y + reach) / TILE);
  for (int r = y0; r <= y1; r++) for (int c = x0; c <= x1; c++) t->on[r][c] = t->any = true;
}

// The tiles in use in either, as rows of rectangles. Returns how many, or -1
// when there is no room for them.
static int tile_rects(const Tiles *a, const Tiles *b, Rect *to, int room) {
  int count = 0;
  if (!a->any && !b->any) return 0;
  for (int r = 0; r < TILE_ROWS; r++) {
    for (int c = 0; c < TILE_COLUMNS; c++) {
      if (!a->on[r][c] && !b->on[r][c]) continue;
      int from = c;
      while (c < TILE_COLUMNS && (a->on[r][c] || b->on[r][c])) c++;
      if (count == room) return -1;
      to[count++] = (Rect){ from * TILE, r * TILE, c * TILE, (r + 1) * TILE };
    }
  }
  return count;
}

// The banks change slowly, so they are kept as they were until asked for anew.
static void draw_banks(const Snow *s, bool anew) {
  static float strips[BANKS * WIDEST * 2][4];
  static int count, first[BANKS], length[BANKS];
  static float alpha[BANKS], when;
  glBindBuffer(GL_ARRAY_BUFFER, bank_buffer);
  glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 0, 0);
  if (anew) {
    int end = 0;
    count = 0;
    when = (float)fmod(s->time, 1000);
    for (int n = 0; n < s->bank_count; n++) {
      const Bank *b = &s->banks[n];
      if (b->alpha <= 0) continue;
      first[count] = end; length[count] = b->width * 2; alpha[count++] = b->alpha;
      for (int i = 0; i < b->width; i++) {
        float deep = b->hidden[i] ? 0 : bank_height(b, i), hang = b->hidden[i] ? 0 : bank_hang(b, i);
        float *top = strips[end++], *low = strips[end++];
        top[0] = low[0] = b->x + i + 0.5f;
        top[1] = b->y - deep - 2.5f; top[2] = -2.5f;
        low[1] = b->y + hang + 2.5f; low[2] = deep + hang + 2.5f;
        top[3] = low[3] = deep + hang;
      }
    }
    if (end) glBufferData(GL_ARRAY_BUFFER, end * sizeof *strips, strips, GL_DYNAMIC_DRAW);
  }
  glUniform1f(bank_at[4], when);
  for (int n = 0; n < count; n++) {
    glUniform1f(bank_at[3], alpha[n]);
    glDrawArrays(GL_TRIANGLE_STRIP, first[n], length[n]);
  }
  glUniform1f(bank_at[3], 1);
  glBindBuffer(GL_ARRAY_BUFFER, buffer);
  glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 0, 0);
}

static void draw_lumps(const Debris *d) {
  static float mesh[LUMPS * (LUMP_WIDTH * 2 + 4)][4];
  int n = 0;
  for (int i = 0; i < d->lump_count; i++) {
    const Lump *l = &d->lumps[i];
    float c = cosf(l->angle), z = sinf(l->angle), middle = 0, stiff = 1 - smooth(l->loose);
    for (int k = 0; k < l->width; k++) middle += stiff * l->was[k] / l->width / 2;
    for (int k = 0; k <= l->width; k++) {
      float top = lump_top(l, k), low = lump_low(l, k), lean = stiff * (l->lean[0] + (l->lean[1] - l->lean[0]) * k / l->width);
      for (int side = 0; side < 2; side++) {
        float y = side ? low + 2.5f : -top - 2.5f, x = lump_x(l, k) - lean * y;
        float *v = mesh[n++];
        v[0] = l->x + x * c - (y + middle) * z;
        v[1] = l->y - middle + x * z + (y + middle) * c;
        v[2] = side ? top + low + 2.5f : -2.5f;
        v[3] = top + low;
        // A doubled vertex at each end keeps the lumps apart in one strip.
        if ((k == 0 && side == 0) || (k == l->width && side == 1)) { memcpy(mesh[n], v, sizeof mesh[0]); n++; }
      }
    }
  }
  glUniform1f(bank_at[3], 1);
  glBufferData(GL_ARRAY_BUFFER, n * sizeof mesh[0], mesh, GL_STREAM_DRAW);
  glDrawArrays(GL_TRIANGLE_STRIP, 0, n);
}

// Where a frame drew flakes: all that needs to change in the next.
#define SPOTS 512
typedef struct { Rect at[SPOTS]; int count; } Spots;

static void spot(Spots *s, Rect r) {
  if (s->count < SPOTS) { s->at[s->count++] = r; return; }
  Rect *last = &s->at[SPOTS - 1];
  *last = (Rect){ fminf(last->x0, r.x0), fminf(last->y0, r.y0), fmaxf(last->x1, r.x1), fmaxf(last->y1, r.y1) };
}

// Draws the falling flakes, but only within the given parts of the screen.
static void draw_within(const Snow *s, float scale, bool light, const Rect *parts, int part_count, Spots *spots) {
  enum { CELL = 32, CELLS = 512 };
  static float data[FALLING][4];
  int h = (int)roundf(s->height * scale);
  use_flakes(s, scale, light, true);
  glEnable(GL_SCISSOR_TEST);
  for (int p = 0; p < part_count; p++) {
    Rect r = parts[p];
    int count = 0;
    bool tall = r.y1 - r.y0 > r.x1 - r.x0, used[CELLS + 1] = { 0 };
    float start = tall ? r.y0 : r.x0, end = tall ? r.y1 : r.x1;
    for (int i = 0; i < s->falling; i++) {
      float reach = DEPTH[s->depth[i]].radius + 2;
      if (at_x[i] > r.x0 - reach && at_x[i] < r.x1 + reach && at_y[i] > r.y0 - reach && at_y[i] < r.y1 + reach) {
        flake_put(data[count++], s, i, 1);
        float along = (tall ? at_y[i] : at_x[i]) - start;
        int last = (int)fminf(CELLS - 1, (along + reach) / CELL);
        for (int c = (int)fmaxf(0, (along - reach) / CELL); c <= last; c++) used[c] = true;
      }
    }
    for (int c = 0; c < CELLS; c++) {
      if (!used[c]) continue;
      int from = c;
      while (used[c]) c++;
      float a = start + from * CELL, b = fminf(end, start + c * CELL);
      if (b > a) spot(spots, tall ? (Rect){ r.x0, a, r.x1, b } : (Rect){ a, r.y0, b, r.y1 });
    }
    int x0 = (int)roundf(r.x0 * scale), x1 = (int)roundf(r.x1 * scale), y0 = (int)roundf(r.y0 * scale), y1 = (int)roundf(r.y1 * scale);
    glScissor(x0, h - y1, x1 - x0, y1 - y0);
    put_points(data, count);
  }
  glDisable(GL_SCISSOR_TEST);
}

// A few flakes come down in front of the windows: about this many at a time,
// faint, and gone before the middle of the screen.
#define STRAY 26
#define STRAY_REACH 0.45f
#define STRAYS 128

static void draw_strays(const Snow *s, float scale, bool light, const Rect *windows, int window_count, Spots *spots) {
  static float data[STRAYS][4];
  float landing = 0;
  for (int d = 0; d < DEPTHS; d++) if (DEPTH[d].lands) landing += DEPTH[d].share;
  // Each flake's swing is as good as a ticket drawn when it set out.
  float chosen = 2 * (float)M_PI * STRAY / fmaxf(1, s->falling * landing * STRAY_REACH);
  int count = 0;
  for (int i = 0; i < s->falling && count < STRAYS; i++) {
    float x = at_x[i], y = at_y[i], r = DEPTH[s->depth[i]].radius + 3;
    if (!DEPTH[s->depth[i]].lands || s->swing[i] > chosen || y > s->height * STRAY_REACH) continue;
    bool over = false;
    for (int w = 0; w < window_count && !over; w++) over = x > windows[w].x0 && x < windows[w].x1 && y > windows[w].y0 && y < windows[w].y1;
    if (!over) continue;
    flake_put(data[count++], s, i, 0.7f * smooth((STRAY_REACH - y / s->height) / 0.3f));
    spot(spots, (Rect){ x - r, y - r, x + r, y + r });
  }
  use_flakes(s, scale, light, false);
  put_points(data, count);
}

// What goes in front of the windows: flakes passing over the bar and down the
// gaps, a few strays, the banks, and everything that came off them. Notes where
// the flakes and the loose snow were.
static void draw_front(const Snow *s, const Debris *d, float scale, bool light, const Rect *bars, int bar_count,
                       const Rect *gaps, int gap_count, const Rect *windows, int window_count, bool banks_anew, Spots *spots, Tiles *loose) {
  spots->count = 0;
  memset(loose, 0, sizeof *loose);
  static float data[FLAKES + POWDER][4];
  draw_begin(s, scale);
  flakes_place(s);

  draw_within(s, scale, light, bars, bar_count, spots);
  draw_within(s, scale, false, gaps, gap_count, spots);
  draw_strays(s, scale, light, windows, window_count, spots);
  use_banks(s, scale, light);
  draw_banks(s, banks_anew);
  if (d->lump_count) draw_lumps(d);
  for (int i = 0; i < d->lump_count; i++) include(loose, d->lumps[i].x, d->lumps[i].y, fminf(LUMP_WIDTH, d->lumps[i].width / 2.0f + BANK_ABOVE + 4));

  int count = 0;
  for (int i = FALLING; i < FALLING + s->thrown; i++) {
    flake_put(data[count++], s, i, 1.4f * fminf(1, s->left[i] / 1.5f));
    include(loose, at_x[i], at_y[i], 6);
  }
  for (int i = 0; i < d->grain_count; i++) {
    const Grain *g = &d->grains[i];
    float *f = data[count++];
    f[0] = g->x; f[1] = g->y; f[2] = g->depth;
    f[3] = 1.6f * fminf(1, g->left / g->life * 1.8f);
    include(loose, g->x, g->y, DEPTH[g->depth].radius + 4);
  }
  use_flakes(s, scale, light, false);
  put_points(data, count);
}
