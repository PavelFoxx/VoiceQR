#pragma once
#include "voiceqr.h"

namespace voiceopus {
constexpr int rate = 48000;
constexpr int maxSamples = rate * 600;
bool valid(int bitrate);
int audioBytes(int bitrate, int count);
int maxCount(int bitrate, int budget);
int encode(const int16_t *pcm, int count, int bitrate, const char *title,
           uint32_t timestamp, uint8_t *out, int capacity);
int read(const uint8_t *data, int n, VQInfo *info, int16_t *pcm = nullptr,
         int capacity = 0);
} // namespace voiceopus
