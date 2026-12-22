#pragma once
#include <stdint.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>
#include <errno.h>

inline bool tokenConfigured(const char *token) {
  return token && *token && strcmp(token, "REPLACE_WITH_YOUR_TOKEN") != 0;
}

inline bool isFresh(uint32_t now, uint32_t received) {
  return now - received <= 150000UL;
}

inline bool parseSetting(const char *text, float low, float high, float &out) {
  if (!text || !*text) return false;
  char *end;
  errno = 0;
  float value = strtof(text, &end);
  if (errno || end == text || *end || !isfinite(value) || value < low || value > high)
    return false;
  out = value;
  return true;
}
