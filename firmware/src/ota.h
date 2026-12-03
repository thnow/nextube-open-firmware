#pragma once
// Over-the-air updates (ArduinoOTA / espota, password protected) plus a
// software rollback guard.
//
// An OTA image is written to the inactive app slot. The stock bootloader has
// no rollback support, so we do it ourselves: after an OTA the new image runs
// "on trial". Every boot during the trial is counted in NVS; if the image
// reboots kTrialMaxBoots times without staying up for kTrialHealthyMs, the
// other slot (the previous firmware) is selected and the device restarts.

namespace ota {

// Call very early in setup(): evaluates the trial counter and may roll back.
void checkRollback();

// Call once Wi-Fi is configured. Does nothing if no OTA password was built in.
void begin(const char* hostname);

// Call from loop(): handles OTA requests and ends the trial when healthy.
void loop();

// Mark the image that was just written (e.g. by the web upload) as "on trial".
void armTrial();

// Status text on the panels during an update (sets the display-dirty flag).
void showText(const char* msg);

// True once after OTA drew status text on the panels (caller must redraw).
bool takeDisplayDirty();

}  // namespace ota
