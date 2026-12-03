#pragma once
#include <Arduino.h>

// Custom themes created through the web UI.
//
// A theme is /images/themes/<name>/Numbers/0.jpg .. 9.jpg (80x160, baseline
// JPEG). Themes created here get a marker file; only those can be changed or
// deleted, so the stock themes can never be overwritten.
namespace themes {

constexpr size_t kMaxJpegBytes = 100 * 1024;

// Filesystem usage. LittleFS.usedBytes() walks the whole filesystem (~4.5 s
// with the stock themes), so it runs once in a background task at boot and is
// then kept up to date with the sizes written and deleted here.
void begin();
int64_t fsUsed();  // -1 while the first count is still running
size_t fsTotal();
void adjustUsed(int64_t bytes);  // rounded to filesystem blocks
int64_t blocks(size_t bytes);    // bytes rounded up to whole blocks

bool validName(const String& name);
// Create an empty custom theme folder (or reuse an incomplete one of ours).
bool create(const String& name, String& error);
bool remove(const String& name, String& error);

// Path of a digit inside a custom theme (for the upload).
String digitPath(const String& name, uint8_t digit);
// AMPM/colon.jpg and AMPM/blank.jpg (used by the "hhmm" clock layout)
String ampmPath(const String& name, const String& which);
// True if `name` is a custom theme the web UI may write to.
bool writable(const String& name);

// Checks a stored JPEG: baseline (not progressive), exactly 80x160.
bool checkJpeg(const String& path, String& error);

// True once all ten digits exist; makes the theme visible (rescan).
bool finish(const String& name, String& error);

}  // namespace themes
