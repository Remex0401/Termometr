#pragma once
#include <stdlib.h>
#include <string.h>

// Temperature in hundredths of a degree. Missing battery data uses 0 mV.
inline bool parsePacket(const char *msg, long &temp, long &mv) {
  if (strncmp(msg, "TEMP=", 5) != 0) return false;
  const char *p = msg + 5;
  const char *digit = p + (*p == '-');
  if (*digit < '0' || *digit > '9') return false;
  char *end;
  temp = strtol(p, &end, 10);
  if (temp < -5000 || temp > 8000) return false;
  mv = 0;
  if (!*end) return true;
  if (strncmp(end, ";BAT=", 5) != 0) return false;
  p = end + 5;
  if (*p < '0' || *p > '9') return false;
  long value = strtol(p, &end, 10);
  if (*end) return false;
  if (value > 0 && value <= 5000) mv = value;
  return true;
}
