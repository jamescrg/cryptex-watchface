#include <pebble.h>

// Cryptex: a four-by-five grid of block digits, like the rings of a cryptex.
// The middle row is the time; the rows either side carry the date, weather, steps or
// battery; the top and bottom rows are random digits hanging off the screen.

#define ROWS 5
#define COLS 4
#define TIME_ROW 2
#define BT_ROW 1     // reads NOBT while the phone is out of reach
#define BATTERY_LOW 30   // battery digits turn orange at or below this percentage

enum {
  ROW_RANDOM, ROW_DAY, ROW_DATE, ROW_TEMP, ROW_STEPS, ROW_BATTERY, ROW_BLANK, ROW_YEAR, ROW_BATTERY_TEMP,
  ROW_KIND_COUNT
};
enum { STYLE_NONE, STYLE_BAR, STYLE_FRAME, STYLE_COUNT };
// Key 1 held an earlier settings layout; keys 2 and 3 are the temperature and its time.
enum { PERSIST_TEMP = 2, PERSIST_STAMP = 3, PERSIST_SETTINGS = 5 };

typedef struct {
  uint8_t rows[ROWS];   // what each row shows (only the rows either side of the time are used)
  uint8_t style;        // how the time row is marked
  uint8_t animate;
  uint8_t day_first;    // 27/11 rather than 11/27
  uint8_t bt_alert;
  uint8_t accent;       // GColor8 argb
} Settings;

// Each column is a ring of glyphs that spins as one piece. Rings that turn start together,
// each in a direction and for a distance picked at random, so they stop one after another.
// A ring always turns at least one full screen of rows so every glyph on show travels
// smoothly off and its replacement travels smoothly on.
#define STEPS_PER_ROW 4       // a ring moves in jumps of a quarter of a row, not a smooth glide
#define STEP_MS 30            // time per jump: a ring turns one row every 120 ms, at constant speed
#define MIN_FILLER 0          // random glyphs a ring passes through between the old ones and the new:
#define MAX_FILLER 4          // at least this many, at most this many
#define STRIP_MAX (ROWS + MAX_FILLER + ROWS)
#define FRAME_MS 30           // redraw interval while rings are spinning; a slow frame just jumps further

#define WEATHER_INTERVAL_MIN 30
#define WEATHER_RETRY_MIN 5
#define WEATHER_OVERDUE_SEC ((WEATHER_INTERVAL_MIN + 5) * 60)
#define WEATHER_STALE_SEC (3 * 60 * 60)

static Window *s_window;
static Layer *s_canvas;
static Settings s_settings;

static char s_cur[ROWS][COLS];      // what each cell shows once its ring is at rest

// A ring in motion: the glyphs passing the window, top to bottom, and how far it has to turn.
typedef struct {
  bool spinning;
  bool down;            // which way it is turning
  char strip[STRIP_MAX];
  uint8_t len;          // glyphs in the strip; the ring turns (len - ROWS) rows
  int32_t start;        // ms
} Ring;
static Ring s_rings[COLS];
static AppTimer *s_frame_timer;      // runs while any ring is spinning
static time_t s_epoch;               // launch time, so millisecond clocks fit in 32 bits

static bool s_connected;
static BatteryChargeState s_battery;
static int s_temp;
static time_t s_temp_stamp;   // 0 = no reading

// ------------------------------------------------------------------ glyphs --

// Block letters three cells wide and five tall, stored at twice that resolution (6x10) so a
// few letters can carry finer detail. Each byte is one row, bit 5 the leftmost column.
#define GLYPH_ROWS 10
#define GLYPH_COLS 6
static const uint8_t DIGITS[10][GLYPH_ROWS] = {
  {0b111111, 0b111111, 0b110011, 0b110011, 0b110011, 0b110011, 0b110011, 0b110011, 0b111111, 0b111111},   // 0
  {0b111100, 0b111100, 0b001100, 0b001100, 0b001100, 0b001100, 0b001100, 0b001100, 0b111111, 0b111111},   // 1
  {0b111111, 0b111111, 0b000011, 0b000011, 0b111111, 0b111111, 0b110000, 0b110000, 0b111111, 0b111111},   // 2
  {0b111111, 0b111111, 0b000011, 0b000011, 0b001111, 0b001111, 0b000011, 0b000011, 0b111111, 0b111111},   // 3
  {0b110011, 0b110011, 0b110011, 0b110011, 0b111111, 0b111111, 0b000011, 0b000011, 0b000011, 0b000011},   // 4
  {0b111111, 0b111111, 0b110000, 0b110000, 0b111111, 0b111111, 0b000011, 0b000011, 0b111111, 0b111111},   // 5
  {0b111111, 0b111111, 0b110000, 0b110000, 0b111111, 0b111111, 0b110011, 0b110011, 0b111111, 0b111111},   // 6
  {0b111111, 0b111111, 0b000011, 0b000011, 0b000011, 0b000011, 0b000011, 0b000011, 0b000011, 0b000011},   // 7
  {0b111111, 0b111111, 0b110011, 0b110011, 0b111111, 0b111111, 0b110011, 0b110011, 0b111111, 0b111111},   // 8
  {0b111111, 0b111111, 0b110011, 0b110011, 0b111111, 0b111111, 0b000011, 0b000011, 0b111111, 0b111111},   // 9
};
static const uint8_t LETTERS[26][GLYPH_ROWS] = {
  {0b111111, 0b111111, 0b110011, 0b110011, 0b111111, 0b111111, 0b110011, 0b110011, 0b110011, 0b110011},   // A
  {0b111100, 0b111100, 0b110011, 0b110011, 0b111100, 0b111100, 0b110011, 0b110011, 0b111100, 0b111100},   // B
  {0b111111, 0b111111, 0b110000, 0b110000, 0b110000, 0b110000, 0b110000, 0b110000, 0b111111, 0b111111},   // C
  {0b111100, 0b111100, 0b110011, 0b110011, 0b110011, 0b110011, 0b110011, 0b110011, 0b111100, 0b111100},   // D
  {0b111111, 0b111111, 0b110000, 0b110000, 0b111100, 0b111100, 0b110000, 0b110000, 0b111111, 0b111111},   // E
  {0b111111, 0b111111, 0b110000, 0b110000, 0b111100, 0b111100, 0b110000, 0b110000, 0b110000, 0b110000},   // F
  {0b111111, 0b111111, 0b110000, 0b110000, 0b110011, 0b110011, 0b110011, 0b110011, 0b111111, 0b111111},   // G
  {0b110011, 0b110011, 0b110011, 0b110011, 0b111111, 0b111111, 0b110011, 0b110011, 0b110011, 0b110011},   // H
  {0b111111, 0b111111, 0b001100, 0b001100, 0b001100, 0b001100, 0b001100, 0b001100, 0b111111, 0b111111},   // I
  {0b000011, 0b000011, 0b000011, 0b000011, 0b000011, 0b000011, 0b110011, 0b110011, 0b111111, 0b111111},   // J
  {0b110011, 0b110011, 0b110011, 0b110011, 0b111100, 0b111100, 0b110011, 0b110011, 0b110011, 0b110011},   // K
  {0b110000, 0b110000, 0b110000, 0b110000, 0b110000, 0b110000, 0b110000, 0b110000, 0b111111, 0b111111},   // L
  {0b110011, 0b111111, 0b111111, 0b111111, 0b110011, 0b110011, 0b110011, 0b110011, 0b110011, 0b110011},   // M
  {0b110011, 0b111011, 0b111011, 0b111111, 0b111111, 0b110111, 0b110111, 0b110011, 0b110011, 0b110011},   // N
  {0b111111, 0b111111, 0b110011, 0b110011, 0b110011, 0b110011, 0b110011, 0b110011, 0b111111, 0b111111},   // O
  {0b111111, 0b111111, 0b110011, 0b110011, 0b111111, 0b111111, 0b110000, 0b110000, 0b110000, 0b110000},   // P
  {0b111111, 0b111111, 0b110011, 0b110011, 0b110011, 0b110011, 0b110111, 0b110110, 0b111111, 0b111011},   // Q
  {0b111111, 0b111111, 0b110011, 0b110011, 0b111111, 0b111111, 0b111100, 0b110110, 0b110011, 0b110011},   // R
  {0b111111, 0b111111, 0b110000, 0b110000, 0b111111, 0b111111, 0b000011, 0b000011, 0b111111, 0b111111},   // S
  {0b111111, 0b111111, 0b001100, 0b001100, 0b001100, 0b001100, 0b001100, 0b001100, 0b001100, 0b001100},   // T
  {0b110011, 0b110011, 0b110011, 0b110011, 0b110011, 0b110011, 0b110011, 0b110011, 0b111111, 0b111111},   // U
  {0b110011, 0b110011, 0b110011, 0b110011, 0b110011, 0b110011, 0b110011, 0b011110, 0b011110, 0b001100},   // V
  {0b110011, 0b110011, 0b110011, 0b110011, 0b110011, 0b110011, 0b111111, 0b111111, 0b111111, 0b110011},   // W
  {0b110011, 0b110011, 0b110011, 0b110011, 0b001100, 0b001100, 0b110011, 0b110011, 0b110011, 0b110011},   // X
  {0b110011, 0b110011, 0b110011, 0b110011, 0b001100, 0b001100, 0b001100, 0b001100, 0b001100, 0b001100},   // Y
  {0b111111, 0b111111, 0b000011, 0b000011, 0b001100, 0b001100, 0b110000, 0b110000, 0b111111, 0b111111},   // Z
};
static const uint8_t GLYPH_DASH[GLYPH_ROWS] = {0b000000, 0b000000, 0b000000, 0b000000, 0b111111, 0b111111, 0b000000, 0b000000, 0b000000, 0b000000};
static const uint8_t *glyph_for(char ch) {
  if (ch >= '0' && ch <= '9') return DIGITS[ch - '0'];
  if (ch >= 'A' && ch <= 'Z') return LETTERS[ch - 'A'];
  if (ch == '-') return GLYPH_DASH;
  return NULL;   // blank
}

// Draws a glyph w by h pixels with its top-left corner at (x, y), showing only the part
// between clip_top and clip_bot.
static void draw_glyph(GContext *ctx, char ch, int x, int y, int w, int h, int clip_top, int clip_bot) {
  const uint8_t *glyph = glyph_for(ch);
  if (!glyph) return;
  for (int r = 0; r < GLYPH_ROWS; r++) {
    int top = y + (r * h + GLYPH_ROWS / 2) / GLYPH_ROWS;
    int bot = y + ((r + 1) * h + GLYPH_ROWS / 2) / GLYPH_ROWS;
    if (top < clip_top) top = clip_top;
    if (bot > clip_bot) bot = clip_bot;
    if (bot <= top) continue;
    uint8_t bits = glyph[r];
    for (int c = 0; c < GLYPH_COLS;) {
      if (!(bits & (0x20 >> c))) { c++; continue; }
      int start = c;
      while (c < GLYPH_COLS && (bits & (0x20 >> c))) c++;
      int left = (start * w + GLYPH_COLS / 2) / GLYPH_COLS, right = (c * w + GLYPH_COLS / 2) / GLYPH_COLS;
      graphics_fill_rect(ctx, GRect(x + left, top, right - left, bot - top), 0, GCornerNone);
    }
  }
}

// ----------------------------------------------------------------- content --

// What a row shows once the fixed rows are accounted for.
static int row_kind(int row) {
  // The outer rows hang off the screen, so they are always decoration.
  if (row == 0 || row == ROWS - 1) return ROW_RANDOM;
  int kind = s_settings.rows[row];
  return kind < ROW_KIND_COUNT ? kind : ROW_RANDOM;
}

static bool phone_lost_row(int row) {
  return row == BT_ROW && !s_connected && s_settings.bt_alert;
}

static bool temperature_shown(void) {
  for (int r = 0; r < ROWS; r++) {
    if (r == TIME_ROW) continue;
    if (row_kind(r) == ROW_TEMP || row_kind(r) == ROW_BATTERY_TEMP) return true;
  }
  return false;
}

// Fills a row with `text`. Every format below yields one character per column, so the grid
// stays full; anything shorter is right-aligned and padded with zeros.
static void put(char *row, const char *text) {
  int len = strlen(text);
  if (len > COLS) { text += len - COLS; len = COLS; }
  memset(row, '0', COLS - len);
  memcpy(row + COLS - len, text, len);
}

// Whether a cell holds a random digit (as opposed to the time or a piece of information).
static bool random_cell(int r) {
  return r != TIME_ROW && !phone_lost_row(r) && row_kind(r) == ROW_RANDOM;
}

static int steps_today(void) {
#if defined(PBL_HEALTH)
  time_t start = time_start_of_today(), now = time(NULL);
  if (health_service_metric_accessible(HealthMetricStepCount, start, now) & HealthServiceAccessibilityMaskAvailable) {
    return (int)health_service_sum_today(HealthMetricStepCount);
  }
#endif
  return -1;
}

static void build_row(char *row, int r, const struct tm *t) {
  static const char *const DAYS[] = {"SU", "MO", "TU", "WE", "TH", "FR", "SA"};
  char text[16] = "";

  if (r == TIME_ROW) {
    int hour = t->tm_hour;
    if (!clock_is_24h_style()) hour = hour % 12 ? hour % 12 : 12;
    snprintf(text, sizeof(text), "%02d%02d", hour, t->tm_min);
    put(row, text);
    return;
  }
  if (phone_lost_row(r)) {
    put(row, "NOBT");
    return;
  }
  switch (row_kind(r)) {
    case ROW_DAY:    // FR27
      snprintf(text, sizeof(text), "%s%02d", DAYS[t->tm_wday], t->tm_mday);
      break;
    case ROW_DATE:   // 11/27 (the slash is drawn between the columns)
      if (s_settings.day_first) snprintf(text, sizeof(text), "%02d%02d", t->tm_mday, t->tm_mon + 1);
      else snprintf(text, sizeof(text), "%02d%02d", t->tm_mon + 1, t->tm_mday);
      break;
    case ROW_YEAR:
      snprintf(text, sizeof(text), "%04d", t->tm_year + 1900);
      break;
    case ROW_TEMP:   // 0041
      if (s_temp_stamp) snprintf(text, sizeof(text), "%04d", s_temp);
      else snprintf(text, sizeof(text), "----");
      break;
    case ROW_STEPS: {
      int steps = steps_today();
      if (steps < 0) snprintf(text, sizeof(text), "----");
      else if (steps > 9999) snprintf(text, sizeof(text), "%02dK%d", steps / 1000, steps % 1000 / 100);   // 12K4
      else snprintf(text, sizeof(text), "%d", steps);
      break;
    }
    case ROW_BATTERY:   // 0085, in yellow or orange
      snprintf(text, sizeof(text), "%04d", s_battery.charge_percent);
      break;
    case ROW_BATTERY_TEMP: {   // 8541: battery (yellow or orange) then temperature, two columns each
      int pct = s_battery.charge_percent > 99 ? 99 : s_battery.charge_percent;
      int temp = s_temp > 99 ? 99 : s_temp < -9 ? -9 : s_temp;
      if (s_temp_stamp) snprintf(text, sizeof(text), "%02d%02d", pct, temp);
      else snprintf(text, sizeof(text), "%02d--", pct);
      break;
    }
    case ROW_BLANK:
      memset(row, ' ', COLS);
      return;
    default:   // random digits: they change only when their ring spins, so keep what is there
      memcpy(row, s_cur[r], COLS);
      return;
  }
  put(row, text);
}

// --------------------------------------------------------------- animation --

static int32_t now_ms(void) {
  time_t seconds;
  uint16_t ms;
  time_ms(&seconds, &ms);
  return (int32_t)(seconds - s_epoch) * 1000 + ms;
}

// How many jumps a ring has made so far, out of the (len - ROWS) * STEPS_PER_ROW it will make.
static int spin_steps(const Ring *ring, int32_t now) {
  int total = (ring->len - ROWS) * STEPS_PER_ROW;
  int steps = (now - ring->start) / STEP_MS;
  return steps < 0 ? 0 : steps > total ? total : steps;
}

// Redraws while anything is spinning, and brings each ring to rest when its turn is over.
static void frame_tick(void *context) {
  s_frame_timer = NULL;
  int32_t now = now_ms();
  bool spinning = false;
  for (int c = 0; c < COLS; c++) {
    Ring *ring = &s_rings[c];
    if (!ring->spinning) continue;
    if (spin_steps(ring, now) >= (ring->len - ROWS) * STEPS_PER_ROW) ring->spinning = false;
    else spinning = true;
  }
  if (s_canvas) layer_mark_dirty(s_canvas);
  if (spinning) s_frame_timer = app_timer_register(FRAME_MS, frame_tick, NULL);
}

// Sets ring c spinning from what it shows now to `next`, passing `filler` random glyphs on the way.
static void spin(int c, const char *next, bool down, int filler, int32_t start) {
  Ring *ring = &s_rings[c];
  char from[ROWS];
  for (int r = 0; r < ROWS; r++) from[r] = s_cur[r][c];   // a ring caught mid-turn restarts from its target
  // Top to bottom the strip is what comes into view first ... last. Turning downwards the new
  // glyphs arrive from above, so they sit at the top; turning upwards they sit at the bottom.
  const char *first = down ? next : from, *last = down ? from : next;
  int n = 0;
  for (int r = 0; r < ROWS; r++) ring->strip[n++] = first[r];
  for (int i = 0; i < filler; i++) ring->strip[n++] = '0' + rand() % 10;
  for (int r = 0; r < ROWS; r++) ring->strip[n++] = last[r];
  ring->len = n;
  ring->start = start;
  ring->down = down;
  ring->spinning = true;
}

// Works out what every cell should show now and spins the rings where something changed.
static void refresh(bool launch) {
  time_t t_now = time(NULL);
  struct tm *t = localtime(&t_now);
  char next[ROWS][COLS];
  for (int r = 0; r < ROWS; r++) build_row(next[r], r, t);

  // Which rings have something new to show.
  bool turns[COLS];
  int turning = 0;
  for (int c = 0; c < COLS; c++) {
    turns[c] = launch;
    for (int r = 0; r < ROWS; r++) turns[c] |= next[r][c] != s_cur[r][c];
    if (turns[c]) turning++;
  }

  // Each turning ring gets a random direction and a different distance, so that they start
  // together but stop apart. When several turn, make sure they don't all go the same way.
  int32_t now = now_ms();
  int span = MAX_FILLER - MIN_FILLER + 1;   // 5, so stepping by 2 gives each ring a different distance
  int extra = rand() % span, first_down = -1, nth = 0;
  for (int c = 0; c < COLS; c++) {
    if (!turns[c]) continue;
    bool down = rand() % 2;
    if (nth == 0) first_down = down;
    else if (nth == turning - 1 && turning > 1) {
      bool mixed = false;
      for (int k = 0; k < c; k++) mixed |= turns[k] && s_rings[k].down != first_down;
      if (!mixed) down = !first_down;
    }
    // a ring that turns brings fresh random digits round with it
    char column[ROWS];
    for (int r = 0; r < ROWS; r++) column[r] = random_cell(r) ? '0' + rand() % 10 : next[r][c];
    if (s_settings.animate) spin(c, column, down, MIN_FILLER + (extra + nth * 2) % span, now);
    else s_rings[c].down = down;
    for (int r = 0; r < ROWS; r++) s_cur[r][c] = column[r];
    nth++;
  }
  layer_mark_dirty(s_canvas);
  if (turning && s_settings.animate && !s_frame_timer) {
    s_frame_timer = app_timer_register(FRAME_MS, frame_tick, NULL);
  }
}

// ------------------------------------------------------------------ canvas --

#if defined(PBL_COLOR)
// Black or white, whichever reads better on the accent colour.
static GColor on_accent(GColor accent) {
  return (accent.r * 3 + accent.g * 6 + accent.b >= 18) ? GColorBlack : GColorWhite;
}
#else
// Blacks out every other pixel of the screen rows from y0 up to y1, as a stand-in for grey.
static void dim_rows(GContext *ctx, int y0, int y1) {
  GBitmap *fb = graphics_capture_frame_buffer(ctx);
  if (!fb) return;
  GRect bounds = gbitmap_get_bounds(fb);
  if (y0 < 0) y0 = 0;
  if (y1 > bounds.size.h) y1 = bounds.size.h;
  for (int y = y0; y < y1; y++) {
    GBitmapDataRowInfo info = gbitmap_get_data_row_info(fb, y);
    for (int x = info.min_x + ((info.min_x + y) & 1); x <= info.max_x; x += 2) {
      info.data[x / 8] &= ~(1 << (x % 8));
    }
  }
  graphics_release_frame_buffer(ctx, fb);
}
#endif

// Draws the slash that sits in the gap between the two halves of a date. (x, y) is the
// top-left of the gap, gap its width, h the glyph height, u the stroke weight.
static void draw_slash(GContext *ctx, int x, int y, int gap, int h, int u, GColor ink) {
  graphics_context_set_stroke_color(ctx, ink);
  graphics_context_set_stroke_width(ctx, u >= 7 ? 3 : 2);
  graphics_draw_line(ctx, GPoint(x + gap * 62 / 100, y), GPoint(x + gap * 38 / 100, y + h - 1));
}

// Whether column c of a row of the given kind is part of a battery level.
static bool battery_cell(int kind, int c) {
  return kind == ROW_BATTERY || (kind == ROW_BATTERY_TEMP && c < 2);
}

// The colour of a glyph while it is in row r of column c.
static GColor cell_ink(int r, int c, GColor accent) {
  if (r == TIME_ROW) {
    return s_settings.style == STYLE_BAR ? PBL_IF_COLOR_ELSE(on_accent(accent), GColorBlack) : GColorWhite;
  }
  if (phone_lost_row(r)) return PBL_IF_COLOR_ELSE(GColorSunsetOrange, GColorWhite);
  if (r == 0 || r == ROWS - 1) return PBL_IF_COLOR_ELSE(GColorDarkGray, GColorWhite);
  // battery digits are yellow, or orange once the charge is low
  if (battery_cell(row_kind(r), c)) {
    return PBL_IF_COLOR_ELSE(s_battery.charge_percent > BATTERY_LOW ? GColorIcterine : GColorOrange, GColorWhite);
  }
  return GColorWhite;
}

static void canvas_update(Layer *layer, GContext *ctx) {
  // Lay out within whatever Timeline Quick View leaves visible.
  GRect b = layer_get_unobstructed_bounds(layer);
  int w = b.size.w, h = b.size.h;

  // Glyphs are half a column wide, so the gaps between them match their width. Three rows
  // sit fully on screen; the top and bottom rows hang about a third off it. Round screens
  // shrink the grid so the three full rows fit inside the circle.
  int col_w = PBL_IF_ROUND_ELSE(w * 76 / 350, w * 34 / 144);
  int row_h = PBL_IF_ROUND_ELSE(h * 21 / 100, h * 40 / 168);
  int glyph_w = col_w / 2, glyph_h = row_h * 65 / 100;
  int unit = glyph_w / 3;   // stroke weight
  int pad = (row_h - glyph_h) / 2;
  int x0 = (w - ((COLS - 1) * col_w + glyph_w) + 1) / 2;
  int y0 = h / 2 - row_h / 2 - TIME_ROW * row_h;   // top of the top row's band

  graphics_context_set_antialiased(ctx, true);
  GColor accent = PBL_IF_COLOR_ELSE((GColor){ .argb = s_settings.accent }, GColorWhite);
  bool bar = s_settings.style == STYLE_BAR, frame = s_settings.style == STYLE_FRAME;
  int time_top = y0 + TIME_ROW * row_h;

  if (bar) {
    graphics_context_set_fill_color(ctx, accent);
    graphics_fill_rect(ctx, GRect(0, time_top, w, row_h), 0, GCornerNone);
  }

  int32_t now = now_ms();
  for (int c = 0; c < COLS; c++) {
    int x = x0 + c * col_w;
    const Ring *ring = &s_rings[c];
    // The glyphs in this column, top to bottom, and where the first one's band starts.
    char resting[ROWS];
    const char *strip = resting;
    int len = ROWS, strip_top = y0;
    if (ring->spinning) {
      strip = ring->strip;
      len = ring->len;
      int travel = (len - ROWS) * row_h;
      int moved = spin_steps(ring, now) * row_h / STEPS_PER_ROW;
      // Turning down, the strip starts with its tail in the window and slides down until its
      // head is; turning up, the reverse.
      strip_top = ring->down ? y0 - travel + moved : y0 - moved;
    } else {
      for (int r = 0; r < ROWS; r++) resting[r] = s_cur[r][c];
    }
    // A glyph takes the colour of whichever row it is passing through, so draw each row's
    // band separately, clipped to that band.
    for (int r = 0; r < ROWS; r++) {
      int band_top = y0 + r * row_h, band_bot = band_top + row_h;
      graphics_context_set_fill_color(ctx, cell_ink(r, c, accent));
      for (int i = 0; i < len; i++) {
        int gy = strip_top + i * row_h + pad;
        if (gy >= band_bot || gy + glyph_h <= band_top) continue;
        draw_glyph(ctx, strip[i], x, gy, glyph_w, glyph_h, band_top, band_bot);
      }
    }
  }

  for (int r = 0; r < ROWS; r++) {
    int top = y0 + r * row_h;
    if (r != TIME_ROW && !phone_lost_row(r) && row_kind(r) == ROW_DATE) {
      draw_slash(ctx, x0 + col_w + glyph_w, top + pad, col_w - glyph_w, glyph_h, unit, GColorWhite);
    }
#if !defined(PBL_COLOR)
    // No greys in black and white, so the outer rows are dithered instead.
    if (r == 0 || r == ROWS - 1) dim_rows(ctx, b.origin.y + top, b.origin.y + top + row_h);
#endif
  }

  if (frame) {
    int t = row_h >= 50 ? 3 : 2;
    graphics_context_set_fill_color(ctx, accent);
    graphics_fill_rect(ctx, GRect(0, time_top, w, t), 0, GCornerNone);
    graphics_fill_rect(ctx, GRect(0, time_top + row_h - t, w, t), 0, GCornerNone);
#if !defined(PBL_ROUND)
    graphics_fill_rect(ctx, GRect(0, time_top, t, row_h), 0, GCornerNone);
    graphics_fill_rect(ctx, GRect(w - t, time_top, t, row_h), 0, GCornerNone);
#endif
  }
}

// ------------------------------------------------------------------- state --

static void request_weather(void) {
  if (!temperature_shown() || !s_connected) return;
  DictionaryIterator *iter;
  if (app_message_outbox_begin(&iter) != APP_MSG_OK) return;
  dict_write_uint8(iter, MESSAGE_KEY_REQUEST, 1);
  app_message_outbox_send();
}

static void tick_handler(struct tm *t, TimeUnits changed) {
  if (s_temp_stamp && time(NULL) - s_temp_stamp > WEATHER_STALE_SEC) s_temp_stamp = 0;
  // Refresh on the half hour; if an update was missed, keep asking every few minutes.
  bool overdue = time(NULL) - s_temp_stamp > WEATHER_OVERDUE_SEC;
  if (t->tm_min % WEATHER_INTERVAL_MIN == 0 || (overdue && t->tm_min % WEATHER_RETRY_MIN == 0)) {
    request_weather();
  }
  refresh(false);
}

static void battery_handler(BatteryChargeState state) {
  s_battery = state;
  refresh(false);
}

static void connection_handler(bool connected) {
  bool lost = s_connected && !connected;
  s_connected = connected;
  if (lost && s_settings.bt_alert && !quiet_time_is_active()) vibes_double_pulse();
  refresh(false);
  if (connected) request_weather();
}

#ifndef PBL_PLATFORM_APLITE
static void unobstructed_changed(AnimationProgress progress, void *context) {
  layer_mark_dirty(s_canvas);
}
#endif

static bool read_setting(DictionaryIterator *iter, uint32_t key, uint8_t *out, int limit) {
  Tuple *tuple = dict_find(iter, key);
  if (!tuple) return false;
  int32_t value = tuple->value->int32;
  if (value < 0 || value >= limit) return false;
  *out = value;
  return true;
}

static void inbox_received(DictionaryIterator *iter, void *context) {
  bool changed = false;
  changed |= read_setting(iter, MESSAGE_KEY_ROW_2, &s_settings.rows[1], ROW_KIND_COUNT);
  changed |= read_setting(iter, MESSAGE_KEY_ROW_4, &s_settings.rows[3], ROW_KIND_COUNT);
  changed |= read_setting(iter, MESSAGE_KEY_STYLE, &s_settings.style, STYLE_COUNT);
  changed |= read_setting(iter, MESSAGE_KEY_ANIMATE, &s_settings.animate, 2);
  changed |= read_setting(iter, MESSAGE_KEY_DAY_FIRST, &s_settings.day_first, 2);
  changed |= read_setting(iter, MESSAGE_KEY_BT_ALERT, &s_settings.bt_alert, 2);
  Tuple *accent = dict_find(iter, MESSAGE_KEY_ACCENT);
  if (accent) {
    s_settings.accent = GColorFromHEX(accent->value->int32).argb;
    changed = true;
  }
  if (changed) persist_write_data(PERSIST_SETTINGS, &s_settings, sizeof(s_settings));

  Tuple *temp = dict_find(iter, MESSAGE_KEY_TEMPERATURE);
  if (temp) {
    s_temp = temp->value->int32;
    s_temp_stamp = time(NULL);
    persist_write_int(PERSIST_TEMP, s_temp);
    persist_write_int(PERSIST_STAMP, s_temp_stamp);
  }
  refresh(false);
}

// ------------------------------------------------------------------ window --

static void window_load(Window *window) {
  Layer *root = window_get_root_layer(window);
  s_canvas = layer_create(layer_get_bounds(root));
  layer_set_update_proc(s_canvas, canvas_update);
  layer_add_child(root, s_canvas);

  // Start from blank rings so everything spins into place.
  memset(s_cur, ' ', sizeof(s_cur));
  refresh(true);
}

static void window_unload(Window *window) {
  if (s_frame_timer) app_timer_cancel(s_frame_timer);
  s_frame_timer = NULL;
  layer_destroy(s_canvas);
  s_canvas = NULL;
}

static void init(void) {
  s_settings = (Settings){
    .rows = { ROW_RANDOM, ROW_DAY, 0, ROW_BATTERY_TEMP, ROW_RANDOM },
    .style = STYLE_NONE,
    .animate = 1,
    .day_first = 0,
    .bt_alert = 1,
    .accent = GColorRedARGB8,
  };
  Settings saved;
  if (persist_read_data(PERSIST_SETTINGS, &saved, sizeof(saved)) == (int)sizeof(saved)) s_settings = saved;
  if (persist_exists(PERSIST_STAMP)) {
    s_temp = persist_read_int(PERSIST_TEMP);
    s_temp_stamp = persist_read_int(PERSIST_STAMP);
    if (time(NULL) - s_temp_stamp > WEATHER_STALE_SEC) s_temp_stamp = 0;
  }
  s_epoch = time(NULL);
  srand(s_epoch);
  s_battery = battery_state_service_peek();
  s_connected = connection_service_peek_pebble_app_connection();

  s_window = window_create();
  window_set_background_color(s_window, GColorBlack);
  window_set_window_handlers(s_window, (WindowHandlers){ .load = window_load, .unload = window_unload });
  window_stack_push(s_window, true);

  tick_timer_service_subscribe(MINUTE_UNIT, tick_handler);
#ifndef PBL_PLATFORM_APLITE
  unobstructed_area_service_subscribe((UnobstructedAreaHandlers){ .change = unobstructed_changed }, NULL);
#endif
  battery_state_service_subscribe(battery_handler);
  connection_service_subscribe((ConnectionHandlers){ .pebble_app_connection_handler = connection_handler });

  app_message_register_inbox_received(inbox_received);
  app_message_open(256, 64);
}

static void deinit(void) {
  tick_timer_service_unsubscribe();
  battery_state_service_unsubscribe();
#ifndef PBL_PLATFORM_APLITE
  unobstructed_area_service_unsubscribe();
#endif
  connection_service_unsubscribe();
  window_destroy(s_window);
}

int main(void) {
  init();
  app_event_loop();
  deinit();
}
