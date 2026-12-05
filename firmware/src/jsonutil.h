#pragma once
#include <math.h>

// A number rounded to `decimals` places for JSON. Non-finite values become
// NaN, which ArduinoJson writes as null, so the output always stays valid
// JSON (unlike serialized(String(x)), which can produce "nan" or "ovf").
inline double jnum(double v, int decimals) {
  if (!isfinite(v)) return NAN;
  const double f = pow(10.0, decimals);
  return round(v * f) / f;
}
