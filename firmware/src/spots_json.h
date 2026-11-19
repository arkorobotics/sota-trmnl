#pragma once
#include <ArduinoJson.h>
#include "spots.h"

// Filter applied while parsing so only the fields we use are kept in memory.
void spotsJsonFilter(JsonDocument &filter);

// Copies one spot object; returns false if it's unusable.
bool parseSpot(JsonObjectConst o, RawSpot &s);

// Copies up to `max` spots from the SOTA /api/spots JSON array. Returns the count.
int parseSpots(JsonArrayConst arr, RawSpot *out, int max);
