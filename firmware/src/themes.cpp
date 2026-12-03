#include "themes.h"

#include <LittleFS.h>

#include <vector>

#include "settings.h"

namespace themes {
namespace {

constexpr size_t kBlock = 4096;
volatile int64_t used = -1;
size_t total = 0;

void countTask(void*) {
  const uint32_t t0 = millis();
  used = LittleFS.usedBytes();
  log_i("filesystem: %lld of %u bytes used (counted in %u ms)", (long long)used, (unsigned)total,
        (unsigned)(millis() - t0));
  vTaskDelete(nullptr);
}

String dirOf(const String& name) { return String(Settings::kThemesDir) + "/" + name; }
String markerOf(const String& name) { return dirOf(name) + "/" + Settings::kCustomMarker; }

}  // namespace

void begin() {
  total = LittleFS.totalBytes();
  xTaskCreatePinnedToCore(countTask, "fsused", 4096, nullptr, 1, nullptr, 0);
}

int64_t fsUsed() { return used; }
size_t fsTotal() { return total; }
int64_t blocks(size_t bytes) { return (int64_t)((bytes + kBlock - 1) / kBlock) * kBlock; }
void adjustUsed(int64_t bytes) {
  if (used >= 0) used = used + bytes;
}

bool validName(const String& name) {
  if (name.isEmpty() || name.length() > 24) return false;
  for (char c : name)
    if (!isalnum((unsigned char)c) && c != '-' && c != '_') return false;
  return true;
}

bool writable(const String& name) { return validName(name) && LittleFS.exists(markerOf(name)); }

String digitPath(const String& name, uint8_t digit) { return dirOf(name) + "/Numbers/" + String(digit) + ".jpg"; }
String ampmPath(const String& name, const String& which) { return dirOf(name) + "/AMPM/" + which + ".jpg"; }

bool create(const String& name, String& error) {
  if (!validName(name)) return error = "bad_name", false;
  const String dir = dirOf(name);
  if (LittleFS.exists(dir) && !writable(name)) return error = "name_taken", false;  // stock theme
  if (!LittleFS.exists(dir)) adjustUsed(4 * kBlock);  // three directories + marker
  LittleFS.mkdir(dir);
  LittleFS.mkdir(dir + "/Numbers");
  LittleFS.mkdir(dir + "/AMPM");
  File m = LittleFS.open(markerOf(name), "w");
  if (!m) return error = "fs_error", false;
  m.print("created by the Nextube open firmware web UI\n");
  m.close();
  log_i("theme %s created", name.c_str());
  return true;
}

bool remove(const String& name, String& error) {
  if (!writable(name)) return error = "not_custom", false;
  const String dir = dirOf(name);
  int64_t freed = 4 * kBlock;
  std::vector<String> files;
  for (uint8_t d = 0; d < 10; d++) files.push_back(digitPath(name, d));
  files.push_back(ampmPath(name, "colon"));
  files.push_back(ampmPath(name, "blank"));
  for (const String& p : files) {
    File f = LittleFS.open(p, "r");
    if (f) {
      freed += blocks(f.size());
      f.close();
    }
    LittleFS.remove(p);
    String tmp = p;  // leftovers of an interrupted upload
    tmp.replace(".jpg", ".tmp");
    LittleFS.remove(tmp);
  }
  adjustUsed(-freed);
  LittleFS.rmdir(dir + "/Numbers");
  LittleFS.rmdir(dir + "/AMPM");
  LittleFS.remove(markerOf(name));
  LittleFS.rmdir(dir);
  settings.removeTheme(name);
  log_i("theme %s deleted", name.c_str());
  return true;
}

bool checkJpeg(const String& path, String& error) {
  File f = LittleFS.open(path, "r");
  if (!f) return error = "fs_error", false;
  uint8_t b[4];
  if (f.read(b, 2) != 2 || b[0] != 0xFF || b[1] != 0xD8) return error = "not_jpeg", false;
  // Walk the marker segments up to the frame header.
  while (f.available()) {
    if (f.read(b, 4) != 4 || b[0] != 0xFF) return error = "not_jpeg", false;
    const uint8_t marker = b[1];
    const uint16_t len = (b[2] << 8) | b[3];
    if (marker == 0xC0 || marker == 0xC1) {  // baseline / extended sequential
      uint8_t sof[5];
      if (f.read(sof, 5) != 5) return error = "not_jpeg", false;
      const uint16_t h = (sof[1] << 8) | sof[2], w = (sof[3] << 8) | sof[4];
      if (w != 80 || h != 160) return error = "wrong_size", false;
      return true;
    }
    if (marker == 0xC2 || marker == 0xC3 || (marker >= 0xC5 && marker <= 0xCF && marker != 0xC8 && marker != 0xCC))
      return error = "progressive_jpeg", false;  // TJpgDec can only decode baseline
    if (len < 2 || !f.seek(f.position() + len - 2)) return error = "not_jpeg", false;
  }
  return error = "not_jpeg", false;
}

bool finish(const String& name, String& error) {
  if (!writable(name)) return error = "not_custom", false;
  for (uint8_t d = 0; d < 10; d++)
    if (!LittleFS.exists(digitPath(name, d))) return error = "missing_digit_" + String(d), false;
  settings.addTheme(name, true);
  return true;
}

}  // namespace themes
