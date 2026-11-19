#pragma once
#include "canvas.h"

void epdInit();
// Sends the canvas to the panel. Uses a quick partial refresh when possible and a
// full (flashing) refresh periodically to clear ghosting.
void epdShow(Canvas &c, bool forceFull = false);

// Powers the panel down before the ESP32 deep-sleeps.
void epdSleep();
