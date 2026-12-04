#include "retained_frame.h"
#include <string.h>

uint32_t crc32(const uint8_t *data, size_t len) {
  uint32_t crc = 0xFFFFFFFFu;
  for (size_t i = 0; i < len; ++i) {
    crc ^= data[i];
    for (int bit = 0; bit < 8; ++bit) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
  }
  return ~crc;
}

void retainedStore(RetainedFrame &f, const uint8_t *frame, bool full, uint32_t dayKey) {
  memcpy(f.data, frame, kRetainedFrameBytes);
  if (full) {
    f.partials = 0;
    f.fullDay = dayKey;
  } else if (f.partials < 255) {
    ++f.partials;
  }
  f.crc = crc32(f.data, kRetainedFrameBytes);
  f.magic = kRetainedMagic;
}

bool retainedValid(const RetainedFrame &f) {
  return f.magic == kRetainedMagic && crc32(f.data, kRetainedFrameBytes) == f.crc;
}
