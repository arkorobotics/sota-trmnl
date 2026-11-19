#include "epd.h"
#include <Arduino.h>
#include <bb_epaper.h>
#include <esp_attr.h>
#include <time.h>
#include "board.h"

static BBEPAPER bbep;  // default ctor (the panel-type ctor leaves the sleep pin at GPIO 0 = BUSY here)

// Kept in RTC memory so the partial/full schedule survives deep sleep.
// (RTC_DATA_ATTR variables are zeroed on a cold boot, so the first draw is full.)
RTC_DATA_ATTR static int partials = 0;
RTC_DATA_ATTR static bool hasImage = false;
RTC_DATA_ATTR static time_t lastFullAt = 0;  // system time survives deep sleep

// Full refresh after this many partial ones, or after this long, to clear ghosting.
// The clock redraws every minute, so this is roughly a full refresh every half hour.
static const int MAX_PARTIALS = 30;
static const time_t FULL_EVERY_S = 60 * 60;

void epdInit() {
  bbep.setPanelType(EP75_800x480);  // must precede initIO
  bbep.initIO(PIN_EPD_DC, PIN_EPD_RST, PIN_EPD_BUSY, PIN_EPD_CS, PIN_EPD_MOSI, PIN_EPD_SCK, 8000000);
  bbep.setMemoryMode(BBEP_MODE_1BPP);
}

void epdShow(Canvas &c, bool forceFull) {
  bbep.setBuffer(c.buf);
  time_t now = time(nullptr);
  bool full = forceFull || !hasImage || partials >= MAX_PARTIALS || now - lastFullAt > FULL_EVERY_S;
  uint32_t t = millis();
  bbep.writePlane();
  bbep.refresh(full ? REFRESH_FULL : REFRESH_PARTIAL, true);
  if (full) { partials = 0; lastFullAt = now; }
  else partials++;
  hasImage = true;
  Serial.printf("[epd] %s refresh in %lu ms\n", full ? "full" : "partial", (unsigned long)(millis() - t));
}

void epdSleep() {
  bbep.sleep(LIGHT_SLEEP);  // panel off, image stays; same as the official firmware before deep sleep
}
