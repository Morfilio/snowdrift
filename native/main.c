// Snow on the desktop, falling under every window and lying on them: snow OUTPUT
// Reads "light 0|1", for the theme, and "weather AMOUNT WIND" on stdin, and
// leaves when stdin closes. AMOUNT is 1 for the snow starlink.com has; WIND is
// in pixels a second, to the right.
//
// Every frame makes Hyprland compose the screen again, so frames are what to
// save, and what changes in each of the 60 a second is kept small. While there
// is wallpaper to see the snow falls on the sheet under the windows. With
// windows all over it that sheet rests, and the one in front shows the little
// there is: flakes over the bar, in the gaps, and a few strays. The lying snow
// is redrawn once a second, until the pointer comes near.
#define _GNU_SOURCE
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <json-c/json.h>
#include <limits.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>
#include <wayland-client.h>
#include <wayland-egl.h>
#define namespace namespace_
#include "layer-shell.h"
#undef namespace
#include "viewporter.h"
#include "draw.h"

#define MANY 64
#define FALLEN 512 // most rectangles for loose snow
#define PARTS (SPOTS * 2 + BANKS * 2 + FALLEN)
#define FRAME (1 / 60.0)
#define WATCH 0.125  // how often to look for the pointer while nothing falls
#define ARRIVAL 0.38 // how long Hyprland takes to move a window into place

static struct wl_display *display;
static struct wl_compositor *compositor;
static struct zwlr_layer_shell_v1 *layers;
static struct wp_viewporter *viewporter;
static struct wl_output *output, *outputs[16];
static int output_count;
static const char *wanted;

typedef struct {
  struct wl_surface *surface;
  struct zwlr_layer_surface_v1 *layer;
  struct wl_egl_window *window;
  struct wp_viewport *viewport;
  EGLSurface target;
  bool waiting; // for Hyprland to have shown the last frame
} Sheet;
static Sheet back, front; // under the windows, and over them

static int width, height;
static bool resized, closed;

static Snow snow;
static Debris debris;
static Rect bars[4]; // the screen edges the bar keeps for itself
static int bar_count;
static bool light, fullscreen;
static float scale = 1, screen_x, screen_y;
static Rect windows[MANY], open_area[MANY * 4];
static int window_count, open_count;
static double layout_changed;
static double pointer_moved;
static double raise_at; // when to go back on top of the bar
static bool bare;    // SNOW_BARE=1 pretends there are no windows, to measure with
static bool desktop; // whether a real piece of wallpaper shows, not just gaps

static double now(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec + t.tv_nsec / 1e9;
}

// ---- Hyprland ---------------------------------------------------------------

// Nothing it says is taken on trust: answers have a size and a time to arrive
// in, and every number in them is brought within reason.
#define ANSWER_MOST (1 << 20) // bytes, enough for several hundred windows
#define ANSWER_TIME 0.2       // seconds, for the whole of it
#define FARTHEST 32768.0      // pixels, for any place or size on the desktop

static int hyprland(const char *name) {
  struct sockaddr_un a = { .sun_family = AF_UNIX };
  snprintf(a.sun_path, sizeof a.sun_path, "%s/hypr/%s/%s", getenv("XDG_RUNTIME_DIR"), getenv("HYPRLAND_INSTANCE_SIGNATURE"), name);
  int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (fd < 0) return -1;
  // Connecting to a full queue waits as long as sending does.
  struct timeval limit = { .tv_usec = (int)(ANSWER_TIME * 1e6) };
  setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &limit, sizeof limit);
  if (connect(fd, (void *)&a, sizeof a) == 0) return fd;
  close(fd);
  return -1;
}

// The answer lives until the next question; NULL when there was none, or when
// it was too long or too slow.
static const char *ask(const char *question) {
  static char answer[ANSWER_MOST + 1];
  double until = now() + ANSWER_TIME;
  int fd = hyprland(".socket.sock");
  if (fd < 0) return NULL;
  size_t length = 0;
  bool whole = false;
  if (send(fd, question, strlen(question), MSG_NOSIGNAL) == (ssize_t)strlen(question)) {
    while (length < ANSWER_MOST) {
      double left = until - now();
      struct pollfd ready = { fd, POLLIN };
      if (left <= 0 || poll(&ready, 1, (int)ceil(left * 1000)) <= 0) break;
      ssize_t got = recv(fd, answer + length, ANSWER_MOST - length, MSG_DONTWAIT);
      if (got <= 0) { whole = got == 0; break; }
      length += got;
    }
  }
  close(fd);
  answer[length] = 0;
  return whole && length ? answer : NULL;
}

// Any of these may be asked of something that is missing or of another kind.
static json_object *at(json_object *o, const char *key) {
  json_object *v = NULL;
  if (json_object_is_type(o, json_type_object)) json_object_object_get_ex(o, key, &v);
  return v;
}
static size_t count_of(json_object *list) { return json_object_is_type(list, json_type_array) ? json_object_array_length(list) : 0; }
static json_object *nth(json_object *list, size_t i) { return i < count_of(list) ? json_object_array_get_idx(list, i) : NULL; }
static double within(double v) { return isfinite(v) ? fmax(-FARTHEST, fmin(FARTHEST, v)) : 0; }
static double number(json_object *o, const char *key) { return within(json_object_get_double(at(o, key))); }
static double item(json_object *o, const char *key, int i) { return within(json_object_get_double(nth(at(o, key), i))); }
static const char *words(json_object *o) { return json_object_is_type(o, json_type_string) ? json_object_get_string(o) : ""; }
static const char *workspace(json_object *o, const char *key) { return words(at(at(o, key), "name")); }

// Whether the pointer is close enough to lying snow to be about to touch it.
static bool near_snow(float x, float y) {
  for (int i = 0; i < snow.bank_count; i++) {
    Bank *b = &snow.banks[i];
    if (b->alpha > 0 && fabsf(y - b->y) < 70 && x > b->x - 70 && x < b->x + b->width + 70) return true;
  }
  return false;
}

static void find_desktop(void) {
  float area = 0;
  for (int i = 0; i < open_count; i++) {
    float w = open_area[i].x1 - open_area[i].x0, h = open_area[i].y1 - open_area[i].y0;
    if (w >= 60 && h >= 60) area += w * h;
  }
  desktop = area > 0.02f * width * height;
}

// Cuts the desktop into the rectangles no window covers.
static void find_open_area(void) {
  open_count = 1;
  open_area[0] = (Rect){ 0, 0, width, height };
  for (int w = 0; w < window_count + bar_count; w++) {
    Rect c = w < window_count ? windows[w] : bars[w - window_count], next[MANY * 4];
    int n = 0;
    for (int i = 0; i < open_count; i++) {
      Rect r = open_area[i];
      if (n + 4 > MANY * 4) { // Too intricate to be worth it.
        open_count = 1;
        open_area[0] = (Rect){ 0, 0, width, height };
        return;
      }
      if (c.x0 >= r.x1 || c.x1 <= r.x0 || c.y0 >= r.y1 || c.y1 <= r.y0) { next[n++] = r; continue; }
      if (c.y0 > r.y0) next[n++] = (Rect){ r.x0, r.y0, r.x1, c.y0 };
      if (c.y1 < r.y1) next[n++] = (Rect){ r.x0, c.y1, r.x1, r.y1 };
      float top = fmaxf(r.y0, c.y0), low = fminf(r.y1, c.y1);
      if (c.x0 > r.x0) next[n++] = (Rect){ r.x0, top, c.x0, low };
      if (c.x1 < r.x1) next[n++] = (Rect){ c.x1, top, r.x1, low };
    }
    memcpy(open_area, next, sizeof *next * n);
    open_count = n;
  }
}

static void place_bank(uint64_t id, float x, float y, int w, bool floating, int order, bool at_once, bool fresh) {
  static double started;
  if (!started) started = now();
  Bank *b = NULL;
  for (int i = 0; i < snow.bank_count && !b; i++) if (snow.banks[i].window == id) b = &snow.banks[i];
  if (!b) {
    if (snow.bank_count == BANKS) return;
    b = &snow.banks[snow.bank_count];
    *b = (Bank){ .window = id, .gone = fresh ? now() : started };
    if (!bank_shape(b, w)) return;
    snow.bank_count++;
  }
  b->seen = true;
  b->order = order;
  bool same = b->shown && b->x == x && b->y == y && b->width == w;
  // A dragged window takes its snow along. One that jumps is still being moved
  // into place by Hyprland, so its snow waits for it there.
  float jump = fabsf(b->x - x) + fabsf(b->y - y) + abs(b->width - w);
  bool dragged = b->shown && floating && jump < (now() - pointer_moved < 0.3 ? 900 : 160);
  if (!same && !dragged) {
    b->ready = now() + (at_once ? 0 : ARRIVAL);
    b->alpha = at_once;
  }
  if (!same && dragged) shake(&debris, b, x - b->x, y - b->y);
  if (b->width != w) bank_shape(b, w); // out of memory, it keeps its old width
  if (!b->shown) bank_catch_up(b, now() - b->gone);
  b->x = x; b->y = y; b->shown = true;
}

// Whether a browser with these settings draws its own frame, which it does unless
// told to use the system's. The text searched for can't be part of a string in
// there, where its quotes would be escaped.
static bool own_frame_in(const char *path) {
  static char text[4 << 20];
  int fd = open(path, O_RDONLY | O_CLOEXEC | O_NONBLOCK);
  struct stat about;
  if (fd < 0) return true;
  size_t size = 0;
  if (!fstat(fd, &about) && S_ISREG(about.st_mode))
    for (ssize_t n; size < sizeof text && (n = read(fd, text + size, sizeof text - size)) > 0;) size += n;
  close(fd);
  static const char system[] = "\"custom_chrome_frame\":false";
  return !memmem(text, size, system, sizeof system - 1);
}

// Whether a Chromium browser draws its own frame, which Hyprland does not tell.
// Its settings do, and they lie beside the history each open profile holds open.
// Set to use the system's, it drops the frame only from windows opened after that.
static bool frames_itself(uint64_t window, int pid) {
  static struct { uint64_t window; bool own; double asked; } known[32];
  static int next;
  int k = 0;
  while (k < 32 && known[k].window != window) k++;
  if (k < 32 && (known[k].own || now() - known[k].asked < 5)) return known[k].own;
  if (k == 32) { k = next; next = (next + 1) % 32; }
  char path[PATH_MAX + 32], file[PATH_MAX];
  snprintf(path, sizeof path, "/proc/%d/fd", pid);
  int own_ones = 0, others = 0;
  DIR *files = pid > 0 ? opendir(path) : NULL;
  for (struct dirent *e; files && own_ones + others < 8 && (e = readdir(files));) {
    ssize_t n = readlinkat(dirfd(files), e->d_name, file, sizeof file - 1);
    if (n < 9 || memcmp(file + n - 8, "/History", 8)) continue;
    snprintf(path, sizeof path, "%.*s/Preferences", (int)n - 8, file);
    *(own_frame_in(path) ? &own_ones : &others) += 1;
  }
  if (files) closedir(files);
  known[k].window = window;
  known[k].own = own_ones > 0 && !others;
  known[k].asked = now() - (own_ones + others ? 0 : 4); // still starting, so look again soon
  return known[k].own;
}

// How tall a titlebar Omarchy's plugin puts on top of a window. It draws them on
// floating ones, leaving out overlays and browsers that draw their own frame, as
// workspace-modes.lua says.
static float titlebar(json_object *c, bool floating) {
  static float height = -1;
  static double asked;
  if (!floating) return 0;
  if (height < 0 || now() - asked > 60) {
    const char *text = ask("j/getoption plugin:hyprbars:bar_height");
    json_object *option = text ? json_tokener_parse(text) : NULL;
    height = option ? clampf(number(option, "int"), 0, 200) : 0;
    json_object_put(option);
    asked = now();
  }
  bool tagged = false, browser = false;
  json_object *tags = at(c, "tags");
  for (size_t i = 0; i < count_of(tags); i++) {
    const char *tag = words(nth(tags, i));
    if (!strncmp(tag, "pip", 3)) return 0;
    if (!strncmp(tag, "omarchy-titlebar", 16)) tagged = true;
    if (!strncmp(tag, "chromium-based-browser", 22)) browser = true;
  }
  const char *class = words(at(c, "class"));
  if (!tagged || !strncmp(class, "WebcamOverlay-", 14)) return 0;
  return browser && frames_itself(strtoull(words(at(c, "address")), NULL, 16), json_object_get_int(at(c, "pid"))) ? 0 : height;
}

// Marks where each bank lies behind a window further up.
static void hide_banks(const int *orders) {
  for (int i = 0; i < snow.bank_count; i++) {
    Bank *b = &snow.banks[i];
    if (!b->seen) continue;
    memset(b->hidden, 0, b->width);
    for (int w = 0; w < window_count; w++) {
      Rect r = windows[w];
      if (orders[w] <= b->order || r.y0 > b->y + 8 || r.y1 < b->y - 6) continue;
      int from = (int)fmaxf(0, r.x0 - 2 - b->x), to = (int)fminf(b->width, r.x1 + 2 - b->x);
      if (to > from) memset(b->hidden + from, 1, to - from);
    }
  }
}

// Whether Hyprland slides or fades from one workspace to the next.
static bool workspaces_animate(void) {
  const char *text = ask("j/animations");
  json_object *all = text ? json_tokener_parse(text) : NULL, *list = all ? nth(all, 0) : NULL;
  bool animated = true;
  for (size_t i = 0; i < count_of(list); i++) {
    json_object *a = nth(list, i);
    if (!strcmp(words(at(a, "name")), "workspaces")) animated = json_object_get_boolean(at(a, "enabled"));
  }
  json_object_put(all);
  return animated;
}

static void read_windows(void) {
  // Every window there was last time, to tell which are new.
  static uint64_t known[1024];
  static int known_count = -1;
  static char last_active[128];
  uint64_t all[1024];
  int all_count = 0, orders[MANY];
  const char *text = ask("j/monitors");
  json_object *monitors = text ? json_tokener_parse(text) : NULL, *monitor = NULL;
  text = ask("j/clients");
  json_object *clients = text ? json_tokener_parse(text) : NULL;
  for (size_t i = 0; i < count_of(monitors); i++) {
    json_object *m = nth(monitors, i);
    if (!strcmp(words(at(m, "name")), wanted)) monitor = m;
  }
  if (monitor && json_object_is_type(clients, json_type_array)) {
    float s = number(monitor, "scale");
    if (s >= 0.25f && s <= 8 && s != scale) { scale = s; resized = true; }
    screen_x = number(monitor, "x");
    screen_y = number(monitor, "y");
    float edge[4];
    for (int i = 0; i < 4; i++) edge[i] = item(monitor, "reserved", i);
    Rect sides[4] = { { 0, 0, edge[0], height }, { 0, 0, width, edge[1] }, { width - edge[2], 0, width, height }, { 0, height - edge[3], width, height } };
    Rect bars_before[4];
    int bar_count_before = bar_count;
    memcpy(bars_before, bars, sizeof bars);
    bar_count = 0;
    for (int i = 0; i < 4; i++) if (edge[i] > 0) bars[bar_count++] = sides[i];
    const char *active = workspace(monitor, "activeWorkspace"), *special = workspace(monitor, "specialWorkspace");
    bool switched = strcmp(active, last_active) != 0, at_once = switched && *last_active && !workspaces_animate();
    snprintf(last_active, sizeof last_active, "%s", active);
    Rect before[MANY];
    int count_before = window_count;
    memcpy(before, windows, sizeof before);
    window_count = 0;
    fullscreen = false;
    for (int i = 0; i < snow.bank_count; i++) snow.banks[i].seen = false;
    bool open[BANKS] = { 0 };
    for (size_t i = 0; i < count_of(clients); i++) {
      json_object *c = nth(clients, i);
      uint64_t id = strtoull(words(at(c, "address")), NULL, 16);
      for (int b = 0; b < snow.bank_count; b++) if (snow.banks[b].window == id) open[b] = true;
      bool fresh = known_count >= 0;
      for (int k = 0; k < known_count && fresh; k++) fresh = known[k] != id;
      if (all_count < 1024) all[all_count++] = id;
      const char *on = workspace(c, "workspace");
      bool shown = json_object_get_boolean(at(c, "mapped")) && !json_object_get_boolean(at(c, "hidden"))
        && number(c, "monitor") == number(monitor, "id")
        && (!strcmp(on, active) || (*special && !strcmp(on, special)) || json_object_get_boolean(at(c, "pinned")));
      if (!shown || window_count == MANY || bare) continue;
      float x = item(c, "at", 0) - screen_x, y = item(c, "at", 1) - screen_y, w = item(c, "size", 0), h = item(c, "size", 1);
      if (number(c, "fullscreen") >= 2) fullscreen = true;
      bool floating = json_object_get_boolean(at(c, "floating"));
      float bar = titlebar(c, floating);
      y -= bar;
      h += bar;
      int order = (*special && !strcmp(on, special) ? 20000 : 0) + (floating ? 10000 : 0) + (int)i;
      orders[window_count] = order;
      windows[window_count++] = (Rect){ x, y, x + w, y + h };
      if (w >= 40) place_bank(id, x, y - 2, (int)fminf(w, WIDEST), floating, order, at_once, fresh);
      if (fresh && !fullscreen) poof(&debris, x, y, w, h);
    }
    for (int i = snow.bank_count - 1; i >= 0; i--) {
      Bank *b = &snow.banks[i];
      if (!b->seen) {
        // Its window went away, so the snow on it comes down.
        if (b->shown && b->alpha > 0.5f && !fullscreen) shatter(&debris, b);
        if (b->shown) b->gone = now();
        b->shown = false;
        b->alpha = 0;
      }
      if (open[i] || b->seen) continue;
      bank_free(b);
      *b = snow.banks[--snow.bank_count];
    }
    hide_banks(orders);
    memcpy(known, all, sizeof *all * all_count);
    known_count = all_count;
    if (window_count != count_before || bar_count != bar_count_before || memcmp(bars_before, bars, sizeof *bars * bar_count) || memcmp(before, windows, sizeof(Rect) * window_count)) {
      layout_changed = now();
      find_open_area();
    }
  }
  json_object_put(monitors);
  json_object_put(clients);
}

// Whether something happened that can move windows. Titles change all the time.
static bool drain_events(int fd) {
  static char line[8192];
  static size_t length;
  bool moved = false;
  ssize_t got = 1;
  // The rest of a flood waits for the next frame.
  for (int reads = 0; reads < 64 && (got = recv(fd, line + length, sizeof line - 1 - length, MSG_DONTWAIT)) > 0; reads++) {
    length += got;
    line[length] = 0;
    char *start = line, *end;
    while ((end = strchr(start, '\n'))) {
      if (!strncmp(start, "openlayer>>omarchy-bar", 22)) raise_at = now() + 0.3;
      if (strncmp(start, "windowtitle", 11) && strncmp(start, "activewindow", 12) && strncmp(start, "activelayout", 12)) moved = true;
      start = end + 1;
    }
    length = strlen(start);
    memmove(line, start, length + 1);
    if (length == sizeof line - 1) length = 0;
  }
  if (got == 0) exit(0); // Hyprland is gone.
  return moved;
}

// ---- Wayland ----------------------------------------------------------------

static void output_geometry(void *d, struct wl_output *o, int32_t x, int32_t y, int32_t w, int32_t h, int32_t s, const char *a, const char *b, int32_t t) {}
static void output_mode(void *d, struct wl_output *o, uint32_t f, int32_t w, int32_t h, int32_t r) {}
static void output_done(void *d, struct wl_output *o) {}
static void output_scale(void *d, struct wl_output *o, int32_t s) {}
static void output_name(void *d, struct wl_output *o, const char *name) { if (!strcmp(name, wanted)) output = o; }
static void output_description(void *d, struct wl_output *o, const char *text) {}
static const struct wl_output_listener output_listener = { output_geometry, output_mode, output_done, output_scale, output_name, output_description };

static void global(void *d, struct wl_registry *r, uint32_t id, const char *name, uint32_t version) {
  if (!strcmp(name, wl_compositor_interface.name)) compositor = wl_registry_bind(r, id, &wl_compositor_interface, 4);
  else if (!strcmp(name, zwlr_layer_shell_v1_interface.name)) layers = wl_registry_bind(r, id, &zwlr_layer_shell_v1_interface, 2);
  else if (!strcmp(name, wp_viewporter_interface.name)) viewporter = wl_registry_bind(r, id, &wp_viewporter_interface, 1);
  else if (!strcmp(name, wl_output_interface.name) && version >= 4 && output_count < 16) {
    outputs[output_count] = wl_registry_bind(r, id, &wl_output_interface, 4);
    wl_output_add_listener(outputs[output_count++], &output_listener, NULL);
  }
}
static void global_remove(void *d, struct wl_registry *r, uint32_t id) {}
static const struct wl_registry_listener registry_listener = { global, global_remove };

static void configure(void *d, struct zwlr_layer_surface_v1 *l, uint32_t serial, uint32_t w, uint32_t h) {
  zwlr_layer_surface_v1_ack_configure(l, serial);
  int across = (int)fmin(w, 16384), down = (int)fmin(h, 16384);
  if (across != width || down != height) { width = across; height = down; resized = true; }
}
static void layer_closed(void *d, struct zwlr_layer_surface_v1 *l) { closed = true; }
static const struct zwlr_layer_surface_v1_listener layer_listener = { configure, layer_closed };

static void frame_done(void *sheet, struct wl_callback *c, uint32_t t) { wl_callback_destroy(c); ((Sheet *)sheet)->waiting = false; }
static const struct wl_callback_listener frame_listener = { frame_done };

// ---- the loop ---------------------------------------------------------------

static EGLDisplay egl;
static EGLContext context;

static void sheet_open(Sheet *s, uint32_t depth) {
  s->surface = wl_compositor_create_surface(compositor);
  struct wl_region *nothing = wl_compositor_create_region(compositor);
  wl_surface_set_input_region(s->surface, nothing);
  wl_region_destroy(nothing);
  s->viewport = wp_viewporter_get_viewport(viewporter, s->surface);
  s->layer = zwlr_layer_shell_v1_get_layer_surface(layers, s->surface, output, depth, "snowdrift");
  zwlr_layer_surface_v1_set_anchor(s->layer, 15);
  zwlr_layer_surface_v1_set_exclusive_zone(s->layer, -1);
  zwlr_layer_surface_v1_add_listener(s->layer, &layer_listener, NULL);
  wl_surface_commit(s->surface);
}

static void sheet_paint(Sheet *s, EGLConfig config) {
  s->window = wl_egl_window_create(s->surface, (int)roundf(width * scale), (int)roundf(height * scale));
  s->target = eglCreatePlatformWindowSurface(egl, config, s->window, NULL);
  eglMakeCurrent(egl, s->target, s->target, context);
  eglSwapInterval(egl, 0);
}

// Shows what was drawn, having changed only within the given parts.
static void show(Sheet *s, const Rect *parts, int count) {
  static PFNEGLSWAPBUFFERSWITHDAMAGEKHRPROC swap;
  static bool looked;
  if (!looked) {
    looked = true;
    const char *can = eglQueryString(egl, EGL_EXTENSIONS);
    if (can && strstr(can, "EGL_KHR_swap_buffers_with_damage")) swap = (void *)eglGetProcAddress("eglSwapBuffersWithDamageKHR");
    else if (can && strstr(can, "EGL_EXT_swap_buffers_with_damage")) swap = (void *)eglGetProcAddress("eglSwapBuffersWithDamageEXT");
  }
  wl_callback_add_listener(wl_surface_frame(s->surface), &frame_listener, s);
  s->waiting = true;
  if (!count || !swap) { eglSwapBuffers(egl, s->target); return; }
  static EGLint rects[PARTS][4];
  int bw = (int)roundf(width * scale), bh = (int)roundf(height * scale);
  for (int i = 0; i < count; i++) {
    Rect r = parts[i];
    int x0 = (int)fmaxf(0, floorf(r.x0 * scale) - 1), y0 = (int)fmaxf(0, floorf(r.y0 * scale) - 1);
    int x1 = (int)fminf(bw, ceilf(r.x1 * scale) + 1), y1 = (int)fminf(bh, ceilf(r.y1 * scale) + 1);
    rects[i][0] = x0; rects[i][1] = bh - y1; rects[i][2] = x1 - x0; rects[i][3] = y1 - y0;
  }
  swap(egl, s->target, rects[0], count);
}

int main(int argc, char **argv) {
  if (argc < 2) return fprintf(stderr, "usage: snow OUTPUT\n"), 2;
  wanted = argv[1];
  bare = getenv("SNOW_BARE") != NULL;
  srandom(time(NULL));
  fcntl(0, F_SETFL, O_NONBLOCK);

  if (!(display = wl_display_connect(NULL))) return fprintf(stderr, "snow: no Wayland display\n"), 1;
  wl_registry_add_listener(wl_display_get_registry(display), &registry_listener, NULL);
  wl_display_roundtrip(display);
  wl_display_roundtrip(display);
  if (!compositor || !layers || !viewporter || !output) return fprintf(stderr, "snow: no output %s\n", wanted), 1;

  sheet_open(&back, ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM);
  sheet_open(&front, ZWLR_LAYER_SHELL_V1_LAYER_TOP);
  wl_display_roundtrip(display);
  if (!width || !height) return fprintf(stderr, "snow: no size\n"), 1;
  read_windows();
  find_open_area();

  egl = eglGetPlatformDisplay(EGL_PLATFORM_WAYLAND_KHR, display, NULL);
  eglInitialize(egl, NULL, NULL);
  eglBindAPI(EGL_OPENGL_ES_API);
  EGLConfig config;
  EGLint n = 0;
  eglChooseConfig(egl, (EGLint[]){ EGL_SURFACE_TYPE, EGL_WINDOW_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
    EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_NONE }, &config, 1, &n);
  if (!n) return fprintf(stderr, "snow: no OpenGL ES 3\n"), 1;
  context = eglCreateContext(egl, config, EGL_NO_CONTEXT, (EGLint[]){ EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE });
  if (context == EGL_NO_CONTEXT) return fprintf(stderr, "snow: no OpenGL context\n"), 1;
  sheet_paint(&front, config);
  sheet_paint(&back, config);
  draw_start();
  resized = true;

  int events = hyprland(".socket2.sock");
  if (events < 0) return fprintf(stderr, "snow: Hyprland does not answer\n"), 1;

  float pointer_x = -1, pointer_y = -1;
  double ticked = 0, pointer_read = 0, windows_read = now(), next = now();
  bool moving = true, ask_windows = false, blank = false, awake = true, front_whole = true, back_empty = false;
  double stepped = now(), banks_drawn = 0;
  // What the front shows, what it showed before, and where the banks were in it.
  static Spots spots[2];
  static Tiles loose[2];
  static Rect lying[BANKS];
  int lying_count = 0, side = 0;
  raise_at = now() + 3;

  while (!closed) {
    while (wl_display_prepare_read(display)) wl_display_dispatch_pending(display);
    wl_display_flush(display);
    // The screen says when it is ready for another frame.
    if (moving && !front.waiting && (back_empty || !back.waiting)) next = fmin(next, ticked + FRAME * 0.9);
    double rest = fmax(0, next - now());
    struct pollfd fds[3] = { { wl_display_get_fd(display), POLLIN }, { events, POLLIN }, { 0, POLLIN } };
    struct timespec limit = { (time_t)rest, (long)((rest - (time_t)rest) * 1e9) };
    ppoll(fds, 3, &limit, NULL);
    if (fds[0].revents & POLLIN) wl_display_read_events(display);
    else wl_display_cancel_read(display);
    if (wl_display_dispatch_pending(display) < 0 || fds[0].revents & (POLLERR | POLLHUP)) break;
    if (fds[1].revents && drain_events(events)) { ask_windows = true; next = 0; }
    if (fds[2].revents) {
      char line[256];
      ssize_t got = read(0, line, sizeof line - 1);
      if (got == 0) break;
      if (got > 0) {
        line[got] = 0;
        if (strstr(line, "light 1")) light = true;
        if (strstr(line, "light 0")) light = false;
        char *weather = strstr(line, "weather ");
        float amount, wind;
        if (weather && sscanf(weather, "weather %f %f", &amount, &wind) == 2) {
          snow.amount = clampf(amount, 0.1f, 2);
          snow.prevailing = clampf(wind, -60, 60);
        }
      }
    }

    double t = now();
    if (t < next) continue;
    double passed = fmin(0.05, t - ticked);
    ticked = t;
    moving = !fullscreen && (awake || bar_count || window_count);
    next = t + (fullscreen ? 0.5 : moving ? FRAME * 3 : WATCH);

    if (raise_at && t > raise_at && !fullscreen) {
      // Layers stack in the order they came, and the bar may have come later.
      raise_at = 0;
      zwlr_layer_surface_v1_set_layer(front.layer, ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM);
      wl_surface_commit(front.surface);
      zwlr_layer_surface_v1_set_layer(front.layer, ZWLR_LAYER_SHELL_V1_LAYER_TOP);
      wl_surface_commit(front.surface);
      front_whole = true;
    }

    // Nothing tells when a window is dragged, so look more often while one could be.
    bool draggable = t - pointer_moved < 1;
    if (draggable) {
      draggable = false;
      for (int i = 0; i < snow.bank_count; i++) if (snow.banks[i].shown && snow.banks[i].order % 20000 >= 10000) draggable = true;
    }
    if (ask_windows || t - windows_read > (t - layout_changed < 0.6 ? STEP * 0.8 : draggable ? 0.12 : 0.5)) {
      ask_windows = false;
      windows_read = t;
      bool was = fullscreen;
      read_windows();
      if (was != fullscreen) {
        // Out of the way of a fullscreen window, which can then have the
        // screen to itself.
        zwlr_layer_surface_v1_set_layer(front.layer, fullscreen ? ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM : ZWLR_LAYER_SHELL_V1_LAYER_TOP);
        wl_surface_commit(front.surface);
        blank = false;
        front_whole = true;
        layout_changed = t;
        next = t;
      }
    }
    if (fullscreen) {
      debris.lump_count = debris.grain_count = snow.thrown = 0;
      back_empty = false;
      if (!blank) {
        Sheet *both[2] = { &front, &back };
        for (int i = 0; i < 2; i++) {
          eglMakeCurrent(egl, both[i]->target, both[i]->target, context);
          glClear(GL_COLOR_BUFFER_BIT);
          show(both[i], NULL, 0);
        }
        blank = true;
      }
      stepped = t;
      continue;
    }
    if (resized) {
      resized = false;
      Sheet *both[2] = { &front, &back };
      for (int i = 0; i < 2; i++) {
        wl_egl_window_resize(both[i]->window, (int)roundf(width * scale), (int)roundf(height * scale), 0, 0);
        wp_viewport_set_destination(both[i]->viewport, width, height);
      }
      snow_size(&snow, width, height);
      read_windows();
      find_open_area();
      layout_changed = t;
      front_whole = true;
      back_empty = false;
    }

    if ((t - pointer_moved < 1.5 && t - pointer_read > STEP * 0.8) || t - pointer_read > 0.15) {
      const char *answer = ask("cursorpos");
      int x, y;
      if (answer && sscanf(answer, "%d, %d", &x, &y) == 2) {
        float nx = within(x) - screen_x, ny = within(y) - screen_y;
        if (nx != pointer_x || ny != pointer_y) {
          // After a rest there is no telling when the pointer set off.
          bool inside = nx >= 0 && ny >= 0 && nx < width && ny < height;
          if (inside && t - pointer_read < 0.1) snow_sweep(&snow, pointer_x, pointer_y, nx, ny);
          pointer_x = nx; pointer_y = ny; pointer_moved = t;
        }
      }
      pointer_read = t;
    }

    int steps = (int)((t - stepped) / STEP + 0.5);
    stepped = steps > 10 ? t : stepped + steps * STEP;
    if (steps > 10) steps = 1;
    for (int i = 0; i < steps; i++) {
      for (int k = 0; k < snow.bank_count; k++) {
        Bank *b = &snow.banks[k];
        if (b->shown && t >= b->ready) b->alpha = fminf(1, b->alpha + STEP / 0.2f);
      }
      snow_step(&snow);
      blow(&debris, &snow);
    }
    snow.ahead = clampf(t - stepped, -STEP / 2, STEP / 2);
    debris_step(&debris, &snow, passed);

    find_desktop();
    bool settling = t - layout_changed < 1.2, falling = debris.lump_count || debris.grain_count || snow.thrown;
    bool touching = t - pointer_moved < 1.5 && near_snow(pointer_x, pointer_y);
    awake = desktop || falling || settling || touching;

    bool banks_due = front_whole || settling || touching || debris.lump_count || t - banks_drawn > 1, was_loose = loose[side].any;
    if (!front.waiting && (front_whole || banks_due || was_loose || falling || bar_count || window_count)) {
      static Rect parts[PARTS];
      // The back sheet has the gaps to itself until it comes to rest.
      int count = 0, gap_count = back_empty ? open_count : 0;
      side = !side;
      eglMakeCurrent(egl, front.target, front.target, context);
      draw_front(&snow, &debris, scale, light, bars, bar_count, open_area, gap_count, windows, window_count, banks_due, &spots[side], &loose[side]);
      for (int k = 0; k < 2; k++) for (int i = 0; i < spots[k].count; i++) parts[count++] = spots[k].at[i];
      int fallen = tile_rects(&loose[0], &loose[1], parts + count, FALLEN);
      if (fallen < 0) front_whole = true;
      else count += fallen;
      if (banks_due) {
        banks_drawn = t;
        for (int i = 0; i < lying_count; i++) parts[count++] = lying[i];
        lying_count = 0;
        for (int i = 0; i < snow.bank_count; i++) {
          Bank *b = &snow.banks[i];
          if (b->alpha > 0) parts[count++] = lying[lying_count++] = (Rect){ b->x, b->y - BANK_ABOVE, b->x + b->width, b->y + BANK_BELOW };
        }
      }
      // Rects wholly off the screen would have a negative size.
      for (int i = count - 1; i >= 0; i--)
        if (parts[i].x1 <= 0 || parts[i].y1 <= 0 || parts[i].x0 >= width || parts[i].y0 >= height) parts[i] = parts[--count];
      if (front_whole || count) show(&front, parts, front_whole ? 0 : count);
      front_whole = false;
    }

    // With nothing but gaps to see, one empty frame is all the back needs.
    if (desktop) back_empty = false;
    if (back.waiting || back_empty) continue;
    eglMakeCurrent(egl, back.target, back.target, context);
    draw_back(&snow, scale, windows, window_count, desktop, passed);
    show(&back, open_area, settling || !desktop ? 0 : open_count);
    back_empty = !desktop;
  }
  return 0;
}
