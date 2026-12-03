#include "funpanel.h"

#include <TFT_eSPI.h>

#include <vector>

#include "displays.h"
#include "settings.h"

namespace funpanel {
namespace {

constexpr uint32_t kFrameMs = 80;  // ~12 fps
constexpr int W = 80, H = 160;
constexpr int kSceneH = 94;        // animation on top, text below
constexpr int cx = W / 2, cy = 48;  // scene centre

enum class Scene : uint8_t {
  Smiley, Heart, Coffee, Sun, Moon, Star, Cake, Confetti, Tree, Cat, SleepyCat, Rocket, Water, Bell
};

enum When : uint8_t { Any, Morning, Noon, Afternoon, Evening, Night, Friday, Weekend };

struct Msg {
  Scene scene;
  When when;
  const char* en;
  const char* de;
};

// Short enough for two lines on an 80 px wide panel.
const Msg kMsgs[] = {
    {Scene::Coffee, Morning, "Good morning!", "Guten Morgen!"},
    {Scene::Coffee, Morning, "Coffee first", "Erst mal Kaffee"},
    {Scene::Sun, Morning, "Lovely day ahead", "Schöner Tag heute"},
    {Scene::Rocket, Morning, "Let's go!", "Auf geht's!"},
    {Scene::Smiley, Noon, "Lunch time!", "Mahlzeit!"},
    {Scene::Water, Noon, "Drink some water", "Trink was!"},
    {Scene::Coffee, Afternoon, "Coffee break?", "Kaffeepause?"},
    {Scene::Rocket, Afternoon, "You rock!", "Du rockst!"},
    {Scene::Water, Afternoon, "Stay hydrated", "Wasser trinken!"},
    {Scene::Heart, Evening, "Time to relax", "Feierabend!"},
    {Scene::Smiley, Evening, "Well done today", "Gut gemacht heute"},
    {Scene::Cat, Evening, "Feet up!", "Füße hoch!"},
    {Scene::Moon, Night, "Good night", "Gute Nacht"},
    {Scene::Moon, Night, "Sleep well", "Schlaf gut"},
    {Scene::SleepyCat, Night, "Zzz...", "Zzz..."},
    {Scene::Moon, Night, "Sweet dreams", "Träum schön"},
    {Scene::Rocket, Friday, "Almost weekend!", "Fast Wochenende!"},
    {Scene::Sun, Weekend, "Weekend!", "Wochenende!"},
    {Scene::Cat, Weekend, "Take it easy", "Mach mal langsam"},
    {Scene::Smiley, Any, "Smile!", "Lächeln!"},
    {Scene::Heart, Any, "You're awesome", "Du bist toll"},
    {Scene::Smiley, Any, "Today is good", "Heute wird gut"},
    {Scene::Cat, Any, "Meow!", "Miau!"},
    {Scene::Sun, Any, "Chin up!", "Kopf hoch!"},
    {Scene::Rocket, Any, "You got this", "Du schaffst das"},
    {Scene::Smiley, Any, "Breathe deeply", "Tief durchatmen"},
    {Scene::Star, Any, "Believe in yourself", "Glaub an dich"},
    {Scene::Heart, Any, "Be kind to yourself", "Sei nett zu dir"},
    {Scene::Star, Any, "You shine!", "Du strahlst!"},
};

struct Pick {
  Scene scene;
  String text;
};

TFT_eSprite* spr = nullptr;
bool spriteFailed = false;

Pick cur{Scene::Smiley, ""};
bool have = false;
bool curIsOverride = false;
time_t nextPick = 0;
uint32_t lastFrame = 0;
bool needStatic = true;  // text-only / off / fallback: draw once per change
uint32_t configHash = 0;
int lastIndex = -1;

String message;
uint32_t messageUntil = 0;

// ------------------------------------------------------------- choosing --

bool isNight(const tm& lt) { return lt.tm_hour >= 22 || lt.tm_hour < 5; }

bool matches(When w, const tm& lt) {
  const int m = lt.tm_hour * 60 + lt.tm_min;
  switch (w) {
    case Any: return !isNight(lt);
    case Morning: return m >= 5 * 60 && m < 10 * 60;
    case Noon: return m >= 11 * 60 + 30 && m < 13 * 60 + 30;
    case Afternoon: return m >= 13 * 60 + 30 && m < 18 * 60;
    case Evening: return m >= 18 * 60 && m < 22 * 60;
    case Night: return isNight(lt);
    case Friday: return lt.tm_wday == 5 && m >= 12 * 60 && m < 22 * 60;
    case Weekend: return (lt.tm_wday == 0 || lt.tm_wday == 6) && m >= 8 * 60 && m < 22 * 60;
  }
  return false;
}

bool de() { return settings.funLang == "de"; }

std::vector<String> lines(const String& s) {
  std::vector<String> out;
  int from = 0;
  while (from <= (int)s.length()) {
    int nl = s.indexOf('\n', from);
    if (nl < 0) nl = s.length();
    String l = s.substring(from, nl);
    l.trim();
    if (l.length()) out.push_back(l);
    from = nl + 1;
  }
  return out;
}

// Special days: Christmas, New Year, and the user's own dates.
std::vector<Pick> specialDay(const tm& lt) {
  std::vector<Pick> out;
  const int mon = lt.tm_mon + 1, day = lt.tm_mday;
  if (mon == 12 && day >= 24 && day <= 26) out.push_back({Scene::Tree, de() ? "Frohe Weihnachten!" : "Merry Christmas!"});
  if (mon == 12 && day == 31 && lt.tm_hour >= 12) out.push_back({Scene::Confetti, de() ? "Guten Rutsch!" : "Happy New Year's Eve!"});
  if (mon == 1 && day == 1) out.push_back({Scene::Confetti, de() ? "Frohes neues Jahr!" : "Happy New Year!"});
  for (const String& l : lines(settings.funDates)) {
    int m, d;
    if (sscanf(l.c_str(), "%d-%d", &m, &d) == 2 && m == mon && d == day && l.length() > 6)
      out.push_back({Scene::Cake, l.substring(6)});
  }
  return out;
}

// Things that take over right away: a pushed message, wish times.
bool overrideFor(const tm& lt, Pick& p) {
  if (hasMessage()) {
    p = {Scene::Bell, message};
    return true;
  }
  if ((lt.tm_hour == 11 && lt.tm_min == 11) || (lt.tm_hour == 22 && lt.tm_min == 22)) {
    p = {Scene::Star, de() ? "Wünsch dir was!" : "Make a wish!"};
    return true;
  }
  return false;
}

void pickNext(const tm& lt) {
  std::vector<Pick> c = specialDay(lt);
  const bool party = (lt.tm_mon == 11 && lt.tm_mday == 31) || (lt.tm_mon == 0 && lt.tm_mday == 1);
  if (c.empty() || (isNight(lt) && !party)) {
    c.clear();
    for (const Msg& m : kMsgs)
      if (matches(m.when, lt)) c.push_back({m.scene, de() ? m.de : m.en});
    if (!isNight(lt)) {
      static const Scene kOwn[] = {Scene::Smiley, Scene::Heart, Scene::Sun, Scene::Star, Scene::Cat, Scene::Rocket};
      int i = 0;
      for (const String& l : lines(settings.funMessages)) c.push_back({kOwn[i++ % 6], l});
    }
  }
  if (c.empty()) c.push_back({Scene::Smiley, ""});
  int i = esp_random() % c.size();
  if (c.size() > 1 && i == lastIndex) i = (i + 1) % c.size();
  lastIndex = i;
  cur = c[i];
}

uint32_t hashConfig() {
  const String s = settings.funMode + settings.funColors + settings.funLang + String(settings.funEvery) + settings.funMessages + "\x01" +
                   settings.funDates;
  uint32_t h = 2166136261u;
  for (char ch : s) h = (h ^ (uint8_t)ch) * 16777619u;
  return h;
}

// ----------------------------------------------------------------- text --

// The built-in fonts are ASCII only. German umlauts are drawn as the base
// letter plus two dots; mark 1 = lowercase umlaut, 2 = uppercase.
void toAscii(const String& in, String& out, std::vector<uint8_t>& marks) {
  out = "";
  marks.clear();
  auto put = [&](const char* s, uint8_t mark) {
    for (; *s; s++) {
      out += *s;
      marks.push_back(mark);
    }
  };
  for (size_t i = 0; i < in.length(); i++) {
    const uint8_t c = in[i];
    if (c < 0x80) {
      const char s[2] = {(char)c, 0};
      put(s, 0);
    } else if (c == 0xC3 && i + 1 < in.length()) {
      switch ((uint8_t)in[++i]) {
        case 0x84: put("A", 2); break;
        case 0x96: put("O", 2); break;
        case 0x9C: put("U", 2); break;
        case 0xA4: put("a", 1); break;
        case 0xB6: put("o", 1); break;
        case 0xBC: put("u", 1); break;
        case 0x9F: put("ss", 0); break;
        case 0xA0: case 0xA1: case 0xA2: put("a", 0); break;
        case 0xA7: put("c", 0); break;
        case 0xA8: case 0xA9: case 0xAA: put("e", 0); break;
        case 0x89: put("E", 0); break;
        case 0xB2: case 0xB3: case 0xB4: put("o", 0); break;
        default: put("?", 0);
      }
    } else if (c == 0xE2 && i + 2 < in.length() && (uint8_t)in[i + 1] == 0x80) {
      const uint8_t d = in[i + 2];
      i += 2;
      if (d == 0xA6) put("...", 0);
      else if (d == 0x93 || d == 0x94) put("-", 0);
      else if (d == 0x98 || d == 0x99) put("'", 0);
      else if (d == 0x9C || d == 0x9D || d == 0x9E) put("\"", 0);
    } else {
      // other multi-byte characters: skip the continuation bytes
      while (i + 1 < in.length() && ((uint8_t)in[i + 1] & 0xC0) == 0x80) i++;
      if (c >= 0xC0) put("?", 0);
    }
  }
}

struct FontInfo {
  const GFXfont* f;
  int ab, bb;  // max ascent / descent, like TFT_eSPI computes them
};

FontInfo info(const GFXfont* f) {
  FontInfo fi{f, 0, 0};
  for (uint16_t c = 0; c <= f->last - f->first; c++) {
    const GFXglyph& g = f->glyph[c];
    fi.ab = max(fi.ab, (int)-g.yOffset);
    fi.bb = max(fi.bb, (int)g.height + g.yOffset);
  }
  return fi;
}

struct Line {
  int start, len;
};

// Greedy word wrap; '|' forces a line break. Fails if a word doesn't fit or
// there are too many lines, unless `force` (then words break and the rest is cut).
bool wrap(TFT_eSprite& s, const String& t, int maxW, int maxLines, bool force, std::vector<Line>& out) {
  out.clear();
  const int n = t.length();
  int i = 0;
  auto width = [&](int a, int b) { return s.textWidth(t.substring(a, b)); };
  while (i < n) {
    while (i < n && (t[i] == ' ' || t[i] == '|')) i++;
    if (i >= n) break;
    const int start = i;
    int end = start;
    while (true) {
      int k = end;
      while (k < n && t[k] == ' ') k++;
      while (k < n && t[k] != ' ' && t[k] != '|') k++;
      if (k == end || width(start, k) > maxW) break;
      end = k;
      if (k >= n || t[k] == '|') break;
    }
    if (end == start) {  // one word wider than the panel
      if (!force) return false;
      end = start + 1;
      while (end < n && t[end] != ' ' && t[end] != '|' && width(start, end + 1) <= maxW) end++;
    }
    if ((int)out.size() == maxLines) return force;  // cut
    out.push_back({start, end - start});
    i = end;
  }
  return true;
}

void drawText(TFT_eSprite& s, const String& text, int top, int bottom, uint16_t color, bool large) {
  String t;
  std::vector<uint8_t> marks;
  toAscii(text, t, marks);
  static const FontInfo kFonts[] = {info(&FreeSansBold18pt7b), info(&FreeSansBold12pt7b), info(&FreeSansBold9pt7b)};
  const int first = large ? 0 : 1;
  const int n = sizeof(kFonts) / sizeof(kFonts[0]);
  std::vector<Line> ls;
  const FontInfo* fi = nullptr;
  int lineH = 0;
  for (int k = first; k < n; k++) {
    fi = &kFonts[k];
    s.setFreeFont(fi->f);
    lineH = fi->ab + fi->bb + 1;
    if (wrap(s, t, W - 2, (bottom - top) / lineH, k == n - 1, ls)) break;
  }
  s.setTextColor(color);
  s.setTextDatum(TL_DATUM);
  int y = top + (bottom - top - (int)ls.size() * lineH) / 2;
  const int dot = fi->f == &FreeSansBold9pt7b ? 2 : 3;
  for (const Line& l : ls) {
    const String str = t.substring(l.start, l.start + l.len);
    const int x = (W - s.textWidth(str)) / 2;
    s.drawString(str, x, y);
    for (int i = 0; i < l.len; i++) {
      const uint8_t mk = marks[l.start + i];
      if (!mk) continue;
      const char c = t[l.start + i];
      const GFXglyph& g = fi->f->glyph[c - fi->f->first];
      const int gx = x + s.textWidth(t.substring(l.start, l.start + i)) + g.xOffset + g.width / 2;
      const int gy = y + fi->ab + g.yOffset - (mk == 1 ? dot + 2 : dot + 1);
      s.fillRect(gx - dot - 1, gy, dot, dot, color);
      s.fillRect(gx + 1, gy, dot, dot, color);
    }
    y += lineH;
  }
}

// --------------------------------------------------------------- scenes --

// Theme colours: background = the theme's empty tube (AMPM/blank.jpg),
// accent = the most distinct colour of a digit. In "theme" colour mode every
// colour is mapped by its brightness onto the line background -> accent
// (-> white for the brightest highlights).
struct Look {
  String theme;  // theme the look was computed for
  bool valid = false;
  uint8_t bg[3] = {0, 0, 0}, ac[3] = {255, 255, 255};
  uint16_t bg565 = 0, ac565 = 0xFFFF;
  uint16_t* tex = nullptr;  // 80x160 background image, display byte order
};
Look look;
bool tint = false;

uint16_t tinted(uint8_t r, uint8_t g, uint8_t b) {
  const float l = (0.3f * r + 0.59f * g + 0.11f * b) / 255.0f;
  float f = l * 1.25f;
  uint8_t o[3];
  for (int k = 0; k < 3; k++) {
    float v = f <= 1 ? look.bg[k] + (look.ac[k] - look.bg[k]) * f : look.ac[k] + (255 - look.ac[k]) * (f - 1) * 0.8f;
    o[k] = constrain((int)v, 0, 255);
  }
  return spr->color565(o[0], o[1], o[2]);
}

uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) { return tint ? tinted(r, g, b) : spr->color565(r, g, b); }

uint16_t col(uint16_t c) {
  if (!tint) return c;
  return tinted((c >> 8) & 0xF8, (c >> 3) & 0xFC, (c << 3) & 0xF8);
}

// ---- reading the theme's colours (once per theme change) ----
uint32_t statSum[3], statN;
uint16_t* texTarget = nullptr;
float statMax;
int statPass;  // 0: average (background), 1: max score, 2: average of the best-scoring pixels

void unswap(uint16_t px, uint8_t& r, uint8_t& g, uint8_t& b) {
  const uint16_t c = (px >> 8) | (px << 8);  // TJpgDec delivers swapped bytes
  r = (c >> 8) & 0xF8;
  g = (c >> 3) & 0xFC;
  b = (c << 3) & 0xF8;
}

// Distance from the background, weighted towards saturated colours (so a
// pink digit with white highlights gives pink, not white).
float dist(uint8_t r, uint8_t g, uint8_t b) {
  const float dr = r - look.bg[0], dg = g - look.bg[1], db = b - look.bg[2];
  const uint8_t mx = max(r, max(g, b)), mn = min(r, min(g, b));
  const float sat = mx ? float(mx - mn) / mx : 0;
  return (dr * dr + dg * dg + db * db) * (0.25f + sat);
}

bool statSink(int16_t x, int16_t y, uint16_t w, uint16_t h, uint16_t* bm) {
  for (uint16_t j = 0; j < h; j++)
    for (uint16_t i = 0; i < w; i++) {
      const uint16_t px = bm[j * w + i];
      if (texTarget && x + i < W && y + j < H) texTarget[(y + j) * W + x + i] = px;
      uint8_t r, g, b;
      unswap(px, r, g, b);
      if (statPass == 0) {
        statSum[0] += r, statSum[1] += g, statSum[2] += b, statN++;
      } else {
        const float d = dist(r, g, b);
        if (statPass == 1) statMax = max(statMax, d);
        else if (d >= statMax * 0.5f) statSum[0] += r, statSum[1] += g, statSum[2] += b, statN++;
      }
    }
  return true;
}

void computeLook() {
  look.theme = settings.theme;
  look.valid = false;
  const String dir = String(Settings::kThemesDir) + "/" + settings.theme;
  const String digit = dir + "/Numbers/8.jpg";
  if (!look.tex) look.tex = (uint16_t*)malloc(W * H * 2);
  memset(statSum, 0, sizeof(statSum));
  statN = 0;
  statPass = 0;
  texTarget = look.tex;
  bool haveTex = look.tex && displays.decodeJpg((dir + "/AMPM/blank.jpg").c_str(), statSink);
  texTarget = nullptr;
  if (!haveTex) {  // no empty tube: background colour from the digit image instead
    memset(statSum, 0, sizeof(statSum));
    statN = 0;
    if (!displays.decodeJpg(digit.c_str(), statSink)) return;
  }
  for (int k = 0; k < 3; k++) look.bg[k] = statSum[k] / max<uint32_t>(statN, 1);
  statPass = 1;
  statMax = 0;
  displays.decodeJpg(digit.c_str(), statSink);
  statPass = 2;
  memset(statSum, 0, sizeof(statSum));
  statN = 0;
  displays.decodeJpg(digit.c_str(), statSink);
  if (!statN) return;
  for (int k = 0; k < 3; k++) look.ac[k] = statSum[k] / statN;
  look.bg565 = spr->color565(look.bg[0], look.bg[1], look.bg[2]);
  look.ac565 = spr->color565(look.ac[0], look.ac[1], look.ac[2]);
  if (!haveTex && look.tex) {
    free(look.tex);
    look.tex = nullptr;
  }
  look.valid = true;
  log_i("fun panel colours for %s: background %u,%u,%u accent %u,%u,%u%s", settings.theme.c_str(), look.bg[0],
        look.bg[1], look.bg[2], look.ac[0], look.ac[1], look.ac[2], look.tex ? " (+ tube image)" : "");
}

void clearBackground(TFT_eSprite& s) {
  if (tint && look.tex) memcpy(s.getPointer(), look.tex, W * H * 2);
  else s.fillSprite(tint ? look.bg565 : TFT_BLACK);
}

// Filled shapes without black masking, so they also work on a textured
// (theme) background.
void crescent(TFT_eSprite& s, int x1, int y1, int r1, int x2, int y2, int r2, uint16_t c) {
  for (int y = y1 - r1; y <= y1 + r1; y++)
    for (int x = x1 - r1; x <= x1 + r1; x++) {
      const int a = (x - x1) * (x - x1) + (y - y1) * (y - y1), b = (x - x2) * (x - x2) + (y - y2) * (y - y2);
      if (a <= r1 * r1 && b > r2 * r2) s.drawPixel(x, y, c);
    }
}

void ring(TFT_eSprite& s, int x0, int y0, int rin, int rout, uint16_t c) {
  for (int y = -rout; y <= rout; y++)
    for (int x = -rout; x <= rout; x++) {
      const int d = x * x + y * y;
      if (d <= rout * rout && d > rin * rin) s.drawPixel(x0 + x, y0 + y, c);
    }
}

void miniHeart(TFT_eSprite& s, int x, int y, int r, uint16_t c) {
  s.fillCircle(x - r, y, r, c);
  s.fillCircle(x + r, y, r, c);
  s.fillTriangle(x - 2 * r, y + 1, x + 2 * r, y + 1, x, y + 3 * r, c);
}

void star(TFT_eSprite& s, float x, float y, float R, float r, float rot, uint16_t c) {
  for (int i = 0; i < 5; i++) {
    const float a = rot + i * 2 * PI / 5, b = a + PI / 5, p = a - PI / 5;
    const float ox = x + R * cosf(a), oy = y + R * sinf(a);
    s.fillTriangle(x, y, ox, oy, x + r * cosf(b), y + r * sinf(b), c);
    s.fillTriangle(x, y, ox, oy, x + r * cosf(p), y + r * sinf(p), c);
  }
}

void twinkles(TFT_eSprite& s, uint32_t t) {
  static const uint8_t kPos[][2] = {{8, 10}, {70, 16}, {14, 72}, {66, 78}, {38, 6}, {74, 50}, {5, 42}, {28, 86}};
  for (int i = 0; i < 8; i++) {
    const float b = 0.5f + 0.5f * sinf(t / 350.0f + i * 1.7f);
    const uint8_t v = 50 + 205 * b;
    const uint16_t c = rgb(v, v, min(255, v + 20));
    const int x = kPos[i][0], y = kPos[i][1];
    s.drawPixel(x, y, c);
    if (b > 0.75f) {
      s.drawPixel(x - 1, y, c);
      s.drawPixel(x + 1, y, c);
      s.drawPixel(x, y - 1, c);
      s.drawPixel(x, y + 1, c);
    }
  }
}

void eye(TFT_eSprite& s, int x, int y, bool closed, uint16_t c) {
  if (closed) {
    s.fillRect(x - 5, y, 10, 2, c);
  } else {
    s.fillEllipse(x, y, 4, 6, c);
    s.fillCircle(x + 1, y - 2, 1, col(TFT_WHITE));
  }
}

void smiley(TFT_eSprite& s, uint32_t t) {
  const int y = cy + lroundf(2 * sinf(t / 400.0f));
  const uint16_t dark = rgb(90, 50, 10);
  s.fillCircle(cx, y, 30, rgb(255, 205, 40));
  s.drawCircle(cx, y, 30, rgb(230, 160, 20));
  s.fillCircle(cx - 19, y + 7, 5, rgb(255, 150, 90));
  s.fillCircle(cx + 19, y + 7, 5, rgb(255, 150, 90));
  const uint32_t cycle = t / 3500, in = t % 3500;
  const bool blink = in < 160, wink = blink && cycle % 4 == 3;
  eye(s, cx - 10, y - 8, blink && !wink, dark);
  eye(s, cx + 10, y - 8, blink, dark);
  for (int a = -55; a <= 55; a += 5) {
    const float r = a * DEG_TO_RAD;
    s.fillCircle(cx + lroundf(17 * sinf(r)), y + 3 + lroundf(13 * cosf(r)), 2, dark);
  }
}

void heart(TFT_eSprite& s, uint32_t t) {
  const uint32_t p = t % 1200;
  const float beat = p < 120 ? sinf(PI * p / 120) : (p >= 240 && p < 360) ? 0.6f * sinf(PI * (p - 240) / 120) : 0;
  const float k = 1 + 0.15f * beat;
  const uint16_t red = rgb(235, 40, 70);
  const int r = 13 * k, dx = 11 * k, up = 6 * k;
  for (int i = 0; i < 3; i++) {  // little hearts floating up
    const float q = ((t + i * 700) % 2100) / 2100.0f;
    const uint8_t v = q < 0.7f ? 255 : 255 * (1 - q) / 0.3f;
    miniHeart(s, cx + (i - 1) * 26 + 3 * sinf(q * 6), cy + 26 - q * 60, 3, rgb(v, v * 0.45f, v * 0.6f));
  }
  s.fillCircle(cx - dx, cy - up, r, red);
  s.fillCircle(cx + dx, cy - up, r, red);
  s.fillTriangle(cx - dx - r + 1, cy - up + 4 * k, cx + dx + r - 1, cy - up + 4 * k, cx, cy + 26 * k, red);
  s.fillCircle(cx - dx - 3, cy - up - 4, 3 * k, rgb(255, 170, 190));
}

void coffee(TFT_eSprite& s, uint32_t t) {
  const uint16_t cup = rgb(240, 240, 235);
  s.fillEllipse(cx - 2, cy + 31, 28, 5, rgb(190, 190, 185));
  ring(s, cx + 15, cy + 13, 5, 9, cup);  // handle
  s.fillRoundRect(cx - 21, cy, 34, 31, 8, cup);
  s.fillRect(cx - 21, cy, 34, 10, cup);
  s.fillEllipse(cx - 4, cy + 1, 16, 4, rgb(110, 60, 25));
  miniHeart(s, cx - 4, cy + 13, 3, rgb(230, 60, 80));
  for (int k = 0; k < 3; k++) {  // steam
    const int x0 = cx - 12 + k * 8;
    for (int yy = 0; yy < 36; yy++) {
      const float ph = (yy + t / 35.0f) / 5.0f + k * 2;
      const uint8_t v = 60 + 160 * (1 - yy / 36.0f);
      s.fillRect(x0 + lroundf(3 * sinf(ph)), cy - 5 - yy, 2, 1, rgb(v, v, v));
    }
  }
}

void sun(TFT_eSprite& s, uint32_t t) {
  const uint16_t yel = rgb(255, 205, 30), ora = rgb(255, 140, 20), dark = rgb(150, 70, 0);
  const float rot = t / 2500.0f;
  for (int i = 0; i < 12; i++) {
    const float a = rot + i * PI / 6;
    const float r2 = i % 2 ? 31 : 36;
    s.drawWideLine(cx + 24 * cosf(a), cy + 24 * sinf(a), cx + r2 * cosf(a), cy + r2 * sinf(a), 3, ora);
  }
  s.fillCircle(cx, cy, 21, yel);
  s.fillRoundRect(cx - 17, cy - 8, 15, 10, 3, col(TFT_BLACK));  // sunglasses
  s.fillRoundRect(cx + 2, cy - 8, 15, 10, 3, col(TFT_BLACK));
  s.fillRect(cx - 3, cy - 6, 6, 2, col(TFT_BLACK));
  const int shine = (t / 60) % 40;  // glint sliding over the glasses
  if (shine < 12) s.drawLine(cx - 15 + shine, cy - 7, cx - 18 + shine, cy, rgb(140, 140, 170));
  for (int a = -50; a <= 50; a += 10) {
    const float r = a * DEG_TO_RAD;
    s.fillCircle(cx + lroundf(9 * sinf(r)), cy + 6 + lroundf(6 * cosf(r)), 1, dark);
  }
}

void zzz(TFT_eSprite& s, uint32_t t, int x0, int y0) {
  s.setTextDatum(TL_DATUM);
  for (int i = 0; i < 3; i++) {
    const float q = ((t + i * 900) % 2700) / 2700.0f;
    const uint8_t v = 255 * (1 - q);
    s.setTextColor(rgb(v * 0.7f, v * 0.8f, v));
    s.drawString(q < 0.5f ? "z" : "Z", x0 + q * 14 + 3 * sinf(q * 8), y0 - q * 44, 2);
  }
}

void moon(TFT_eSprite& s, uint32_t t) {
  twinkles(s, t);
  crescent(s, cx - 6, cy + 4, 23, cx + 6, cy - 4, 20, rgb(250, 235, 160));
  // sleeping face on the crescent
  s.drawWideLine(cx - 22, cy + 8, cx - 18, cy + 11, 2, rgb(150, 120, 50));
  s.drawWideLine(cx - 18, cy + 11, cx - 14, cy + 9, 2, rgb(150, 120, 50));
  zzz(s, t, cx + 8, cy + 8);
}

void wishStar(TFT_eSprite& s, uint32_t t) {
  twinkles(s, t);
  const float p = (t % 2600) / 2600.0f;
  if (p < 0.5f) {  // shooting star
    const float q = p / 0.5f;
    const float x = 88 - q * 100, y = 4 + q * 40;
    for (int k = 14; k > 0; k--) {
      const uint8_t v = 255 * (1 - k / 15.0f);
      s.fillRect(x + k * 2.3f, y - k * 0.92f, 2, 2, rgb(v, v, v * 0.8f));
    }
    s.fillCircle(x, y, 2, col(TFT_WHITE));
  }
  const float R = 24 * (1 + 0.06f * sinf(t / 250.0f));
  star(s, cx, cy + 6, R, R * 0.45f, -PI / 2 + 0.15f * sinf(t / 900.0f), rgb(255, 210, 40));
  s.fillCircle(cx - 5, cy + 4, 2, rgb(110, 70, 0));
  s.fillCircle(cx + 5, cy + 4, 2, rgb(110, 70, 0));
  for (int a = -50; a <= 50; a += 25) {
    const float r = a * DEG_TO_RAD;
    s.fillCircle(cx + lroundf(5 * sinf(r)), cy + 8 + lroundf(3 * cosf(r)), 1, rgb(110, 70, 0));
  }
}

void cake(TFT_eSprite& s, uint32_t t) {
  s.fillEllipse(cx, cy + 33, 32, 5, rgb(200, 200, 200));
  s.fillRoundRect(cx - 25, cy + 4, 50, 29, 4, rgb(240, 120, 160));
  s.fillRect(cx - 25, cy + 17, 50, 4, rgb(255, 235, 240));
  s.fillRoundRect(cx - 26, cy - 2, 52, 10, 4, col(TFT_WHITE));
  for (int i = 0; i < 6; i++) s.fillCircle(cx - 21 + i * 8 + (i % 2), cy + 8, 3, col(TFT_WHITE));
  static const uint16_t kSprinkle[] = {TFT_RED, TFT_YELLOW, TFT_CYAN, TFT_GREEN, TFT_BLUE, TFT_MAGENTA};
  for (int i = 0; i < 9; i++) s.fillRect(cx - 22 + (i * 17) % 44, cy + 24 + (i * 5) % 7, 3, 2, col(kSprinkle[i % 6]));
  s.fillRect(cx - 3, cy - 22, 6, 20, rgb(120, 190, 255));
  for (int y = cy - 20; y < cy - 2; y += 5) s.drawLine(cx - 3, y + 3, cx + 2, y, col(TFT_WHITE));
  const float h = 9 + 2 * sinf(t / 70.0f) + 1.5f * sinf(t / 31.0f);
  const float sway = 1.5f * sinf(t / 150.0f);
  s.fillEllipse(cx + sway, cy - 24 - h / 2, 4, h / 2 + 1, rgb(255, 140, 20));
  s.fillEllipse(cx + sway, cy - 23 - h / 3, 2, h / 3, rgb(255, 230, 90));
}

void confetti(TFT_eSprite& s, uint32_t t) {
  static const uint16_t kColors[] = {TFT_RED, TFT_YELLOW, TFT_CYAN, TFT_GREEN, TFT_MAGENTA, 0xFD20};
  for (int i = 0; i < 30; i++) {
    const float speed = 18 + (i * 7) % 17;
    const float y = fmodf((i * 53) % 100 + t * speed / 1000.0f, kSceneH + 10) - 8;
    const float x = (i * 29 + 11) % 80 + 4 * sinf(t / 400.0f + i);
    const bool flip = ((t / 200) + i) % 2;
    s.fillRect(x, y, flip ? 2 : 4, flip ? 4 : 2, col(kColors[i % 6]));
  }
  const float p = 1 + 0.08f * sinf(t / 200.0f);
  star(s, cx, cy, 16 * p, 7 * p, -PI / 2 + t / 1500.0f, rgb(255, 215, 0));
}

void tree(TFT_eSprite& s, uint32_t t) {
  for (int i = 0; i < 14; i++) {  // snow
    const float y = fmodf((i * 41) % 90 + t * (10 + i % 5) / 1000.0f, kSceneH);
    s.drawPixel((i * 23 + 5) % 80 + 2 * sinf(t / 600.0f + i), y, col(TFT_WHITE));
  }
  const uint16_t g = rgb(30, 150, 60);
  s.fillRect(cx - 4, cy + 32, 8, 9, rgb(120, 70, 30));
  s.fillTriangle(cx, cy - 4, cx - 28, cy + 33, cx + 28, cy + 33, g);
  s.fillTriangle(cx, cy - 18, cx - 22, cy + 13, cx + 22, cy + 13, g);
  s.fillTriangle(cx, cy - 31, cx - 16, cy - 5, cx + 16, cy - 5, g);
  static const int8_t kLights[][2] = {{-6, -14}, {7, -10}, {-12, 2}, {3, 5}, {14, 8}, {-18, 22}, {-5, 20}, {9, 24}, {20, 28}, {-1, -22}};
  static const uint16_t kColors[] = {TFT_RED, TFT_YELLOW, 0x5D1F, TFT_MAGENTA};
  for (int i = 0; i < 10; i++) s.fillCircle(cx + kLights[i][0], cy + kLights[i][1], 2, col(kColors[(i + t / 400) % 4]));
  star(s, cx, cy - 33, 8 * (1 + 0.1f * sinf(t / 200.0f)), 3.5f, -PI / 2, rgb(255, 215, 0));
}

void cat(TFT_eSprite& s, uint32_t t, bool sleepy) {
  const uint16_t fur = rgb(240, 150, 60), dark = rgb(150, 75, 20), pink = rgb(255, 150, 170), wh = rgb(200, 200, 200);
  const int y = cy + 10;
  const int tw = (t % 5200) < 180 ? 4 : 0;  // ear twitch
  s.fillTriangle(cx - 25, y - 6, cx - 19, y - 34 + tw, cx - 4, y - 18, fur);
  s.fillTriangle(cx + 25, y - 6, cx + 19, y - 34, cx + 4, y - 18, fur);
  s.fillTriangle(cx - 21, y - 10, cx - 18, y - 27 + tw, cx - 10, y - 17, pink);
  s.fillTriangle(cx + 21, y - 10, cx + 18, y - 27, cx + 10, y - 17, pink);
  s.fillEllipse(cx, y, 27, 22, fur);
  s.fillRect(cx - 1, y - 21, 3, 7, dark);
  s.fillRect(cx - 8, y - 19, 2, 6, dark);
  s.fillRect(cx + 7, y - 19, 2, 6, dark);
  const bool blink = sleepy || (t % 4200) < 160;
  for (int side = -1; side <= 1; side += 2) {
    const int ex = cx + side * 11, ey = y - 3;
    if (blink) {
      s.drawWideLine(ex - 4, ey, ex, ey + 2, 2, dark);
      s.drawWideLine(ex, ey + 2, ex + 4, ey, 2, dark);
    } else {
      s.fillEllipse(ex, ey, 5, 6, rgb(120, 220, 90));
      s.fillEllipse(ex + lroundf(2 * sinf(t / 1500.0f)), ey, 1, 5, col(TFT_BLACK));
    }
  }
  s.fillTriangle(cx - 3, y + 4, cx + 3, y + 4, cx, y + 7, pink);
  s.drawLine(cx, y + 7, cx, y + 9, dark);
  s.drawLine(cx, y + 9, cx - 4, y + 11, dark);
  s.drawLine(cx, y + 9, cx + 4, y + 11, dark);
  for (int side = -1; side <= 1; side += 2) {
    s.drawLine(cx + side * 10, y + 6, cx + side * 30, y + 2, wh);
    s.drawLine(cx + side * 10, y + 8, cx + side * 30, y + 10, wh);
  }
  if (sleepy) zzz(s, t, cx + 14, y - 22);
}

void rocket(TFT_eSprite& s, uint32_t t) {
  for (int i = 0; i < 9; i++) {  // stars rushing past
    const int sx = (i * 23 + 7) % 76 + 2;
    const int sy = (int)((t / 6 + i * 37) % 110) - 10;
    s.drawFastVLine(sx, sy, 6, rgb(90, 90, 120));
  }
  const int x = cx, y = cy - 4 + lroundf(3 * sinf(t / 300.0f));
  const float len = 14 + 5 * sinf(t / 60.0f) + 3 * sinf(t / 23.0f);
  s.fillTriangle(x - 7, y + 22, x + 7, y + 22, x, y + 22 + len, rgb(255, 120, 20));
  s.fillTriangle(x - 4, y + 22, x + 4, y + 22, x, y + 22 + len * 0.6f, rgb(255, 230, 80));
  const uint16_t red = rgb(230, 50, 50);
  s.fillTriangle(x - 9, y + 6, x - 9, y + 22, x - 18, y + 25, red);
  s.fillTriangle(x + 9, y + 6, x + 9, y + 22, x + 18, y + 25, red);
  s.fillRoundRect(x - 9, y - 14, 18, 37, 6, rgb(235, 235, 240));
  s.fillTriangle(x - 9, y - 11, x + 9, y - 11, x, y - 32, red);
  s.fillCircle(x, y - 1, 6, rgb(150, 150, 160));
  s.fillCircle(x, y - 1, 4, rgb(90, 170, 255));
}

void water(TFT_eSprite& s, uint32_t t) {
  const int top = cy - 26, bottom = cy + 30, level = cy - 8;
  const uint16_t blue = rgb(60, 150, 255), edge = rgb(180, 220, 255);
  for (int x = -17; x <= 17; x++) {
    const int surface = level + lroundf(2 * sinf(x / 6.0f + t / 250.0f));
    // the glass narrows towards the bottom: 17 px half width at the top, 13 at the bottom
    const int ymax = abs(x) <= 13 ? bottom : top + (17 - abs(x)) * (bottom - top) / 4;
    if (ymax > surface) s.drawFastVLine(cx + x, surface, ymax - surface, blue);
  }
  for (int i = 0; i < 4; i++) {
    const float q = ((t + i * 600) % 2400) / 2400.0f;
    const int by = bottom - 2 - q * (bottom - level - 4);
    s.drawCircle(cx - 8 + i * 5 + lroundf(1.5f * sinf(t / 200.0f + i)), by, 2, rgb(200, 235, 255));
  }
  s.drawWideLine(cx - 18, top, cx - 14, bottom, 2, edge);
  s.drawWideLine(cx + 18, top, cx + 14, bottom, 2, edge);
  s.drawWideLine(cx - 14, bottom, cx + 14, bottom, 2, edge);
  s.drawLine(cx - 12, top + 6, cx - 10, bottom - 6, rgb(220, 240, 255));
}

void bell(TFT_eSprite& s, uint32_t t) {
  const float amp = (t % 3000) < 1500 ? 1.0f : 0.25f;
  const float sw = amp * sinf(t / 120.0f);
  const int dx = lroundf(4 * sw);
  const uint16_t gold = rgb(255, 200, 40), dark = rgb(200, 140, 20);
  s.fillCircle(cx + dx / 2, cy - 27, 3, gold);
  s.fillCircle(cx + dx, cy - 10, 15, gold);
  s.fillRoundRect(cx - 15 + dx, cy - 10, 30, 20, 2, gold);
  s.fillRoundRect(cx - 21 + dx, cy + 8, 42, 7, 3, gold);
  s.fillCircle(cx - lroundf(6 * sw), cy + 18, 4, dark);
  if (fabsf(sw) > 0.5f) {
    const int side = sw > 0 ? -1 : 1;
    for (int i = 0; i < 2; i++)
      s.drawLine(cx + side * (27 + i * 5), cy - 12 + i * 4, cx + side * (30 + i * 5), cy + 2 + i * 4, gold);
  }
}

uint16_t accent(Scene sc) {
  switch (sc) {
    case Scene::Smiley: return rgb(255, 215, 80);
    case Scene::Heart: return rgb(255, 130, 160);
    case Scene::Coffee: return rgb(235, 195, 150);
    case Scene::Sun: return rgb(255, 205, 60);
    case Scene::Moon:
    case Scene::SleepyCat: return rgb(180, 200, 255);
    case Scene::Star: return rgb(255, 230, 120);
    case Scene::Cake: return rgb(255, 160, 200);
    case Scene::Confetti: return TFT_WHITE;
    case Scene::Tree: return rgb(140, 230, 140);
    case Scene::Cat: return rgb(255, 180, 110);
    case Scene::Rocket: return rgb(130, 200, 255);
    case Scene::Water: return rgb(140, 210, 255);
    case Scene::Bell: return rgb(255, 225, 130);
  }
  return TFT_WHITE;
}

void drawScene(TFT_eSprite& s, Scene sc, uint32_t t) {
  switch (sc) {
    case Scene::Smiley: smiley(s, t); break;
    case Scene::Heart: heart(s, t); break;
    case Scene::Coffee: coffee(s, t); break;
    case Scene::Sun: sun(s, t); break;
    case Scene::Moon: moon(s, t); break;
    case Scene::Star: wishStar(s, t); break;
    case Scene::Cake: cake(s, t); break;
    case Scene::Confetti: confetti(s, t); break;
    case Scene::Tree: tree(s, t); break;
    case Scene::Cat: cat(s, t, false); break;
    case Scene::SleepyCat: cat(s, t, true); break;
    case Scene::Rocket: rocket(s, t); break;
    case Scene::Water: water(s, t); break;
    case Scene::Bell: bell(s, t); break;
  }
}

bool ensureSprite() {
  if (spr) return true;
  if (spriteFailed) return false;
  spr = new TFT_eSprite(&displays.tft());
  spr->setColorDepth(16);
  if (!spr->createSprite(W, H)) {  // 25.6 KB
    log_e("fun panel: no memory for the sprite");
    delete spr;
    spr = nullptr;
    spriteFailed = true;
    return false;
  }
  return true;
}

}  // namespace

void invalidate() {
  needStatic = true;
  lastFrame = 0;
}

void showMessage(const String& text, uint16_t minutes) {
  message = text;
  messageUntil = text.length() ? millis() + (uint32_t)max<uint16_t>(minutes, 1) * 60000 : 0;
  log_i("fun panel message: %s (%u min)", text.c_str(), minutes);
}

bool hasMessage() {
  if (messageUntil && (int32_t)(millis() - messageUntil) >= 0) {
    messageUntil = 0;
    message = "";
  }
  return messageUntil != 0;
}

const String& currentText() { return cur.text; }

void loop(uint8_t panel, const struct tm& lt, bool dark) {
  const time_t now = time(nullptr);
  const uint32_t h = hashConfig();
  Pick want;
  if (overrideFor(lt, want)) {
    if (!have || !curIsOverride || want.text != cur.text || want.scene != cur.scene) {
      cur = want;
      have = curIsOverride = true;
      needStatic = true;
    }
  } else if (!have || curIsOverride || now >= nextPick || h != configHash) {
    pickNext(lt);
    have = true;
    curIsOverride = false;
    nextPick = now + settings.funEvery * 60;
    configHash = h;
    needStatic = true;
  }

  if (settings.funMode == "off" && !hasMessage()) {
    if (needStatic) displays.fill(panel, TFT_BLACK);
    needStatic = false;
    return;
  }
  if (dark) return;  // nothing to see; redraws once the panel is lit again
  const bool textOnly = settings.funMode == "text" && !hasMessage();
  if (!ensureSprite()) {
    if (needStatic) displays.drawLines(panel, cur.text.c_str());
    needStatic = false;
    return;
  }
  if (settings.funColors == "theme" && look.theme != settings.theme) {
    computeLook();  // ~150 ms, once per theme change
    needStatic = true;
  }
  const bool wantTint = settings.funColors == "theme" && look.valid;
  if (wantTint != tint) needStatic = true;
  tint = wantTint;
  if (textOnly) {
    if (!needStatic) return;
  } else if (millis() - lastFrame < kFrameMs) {
    return;
  }
  lastFrame = millis();
  needStatic = false;

  TFT_eSprite& s = *spr;
  clearBackground(s);
  const uint16_t textColor = tint ? look.ac565 : accent(cur.scene);
  if (textOnly) {
    drawText(s, cur.text, 4, H - 4, textColor, true);
  } else {
    drawScene(s, cur.scene, millis());
    drawText(s, cur.text, kSceneH, H - 2, textColor, false);
  }
  displays.push(panel, s);
}

}  // namespace funpanel
