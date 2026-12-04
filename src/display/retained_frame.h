#pragma once
// Moldura 200x200 1 bpp guardada na memoria RTC entre sonos profundos.
// Valida por magic + CRC-32: depois de boot frio ou queda de energia a
// memoria RTC contem lixo e o chamador deve fazer refresh completo.

#include <stddef.h>
#include <stdint.h>

static constexpr uint32_t kRetainedMagic = 0x54415246;
static constexpr size_t kRetainedFrameBytes = 5000;

struct RetainedFrame {
  uint32_t magic;
  uint32_t crc;
  uint32_t fullDay;  // Chave do dia do ultimo refresh completo.
  uint8_t partials;  // Parciais desde o ultimo refresh completo.
  uint8_t data[kRetainedFrameBytes];
};

// CRC-32 IEEE (polinomio refletido 0xEDB88320).
uint32_t crc32(const uint8_t *data, size_t len);
// `full` zera partials e grava fullDay = dayKey; parcial incrementa partials.
void retainedStore(RetainedFrame &f, const uint8_t *frame, bool full, uint32_t dayKey);
bool retainedValid(const RetainedFrame &f);
