#include "voiceqr.h"
#include <android/bitmap.h>
#include <cstdio>
#include <cstring>
#include <jni.h>
#include <vector>
#define API(name)                                                              \
  extern "C" JNIEXPORT jbyteArray JNICALL Java_dev_voiceqr_player_Core_##name
using Bytes = std::vector<uint8_t>;
static jbyteArray error(JNIEnv *env, int code) {
  char msg[16];
  snprintf(msg, sizeof msg, "%d", code);
  env->ThrowNew(env->FindClass("java/lang/IllegalArgumentException"), msg);
  return nullptr;
}
static jbyteArray result(JNIEnv *env, const void *bytes, int n) {
  if (n < 0)
    return error(env, n);
  jbyteArray a = env->NewByteArray(n);
  if (a && n)
    env->SetByteArrayRegion(a, 0, n, (const jbyte *)bytes);
  return a;
}
static Bytes from(JNIEnv *env, jbyteArray a) {
  int n = a ? env->GetArrayLength(a) : 0;
  if (n <= 0 || n > VQ_OPUS_LIMIT + 28 * VQ_MAX_PARTS)
    return {};
  Bytes data(n);
  env->GetByteArrayRegion(a, 0, n, (jbyte *)data.data());
  return data;
}
static jbyteArray scanImage(JNIEnv *env, jobject image, bool camera,
                            bool live) {
  AndroidBitmapInfo info{};
  void *pixels = nullptr;
  if (!image || AndroidBitmap_getInfo(env, image, &info) ||
      info.format != ANDROID_BITMAP_FORMAT_RGBA_8888 ||
      AndroidBitmap_lockPixels(env, image, &pixels))
    return error(env, VQ_FORMAT);
  Bytes bytes(VQ_LIMIT);
  const auto *rgba = static_cast<const uint8_t *>(pixels);
  int n = 0;
  if (!camera && info.width == info.height)
    n = vq_hex_scan(rgba, info.width, info.stride, bytes.data(), bytes.size());
  if (n == 0 || n == VQ_CORRUPT) {
    int captured = vq_hex_camera(rgba, info.width, info.height, info.stride,
                                 bytes.data(), bytes.size(), live);
    if (n == 0 || captured > 0)
      n = captured;
  }
  // A full-resolution still is exclusively for HexMatrix. Keep JAB's
  // existing image limit and detector for preview frames and imported PNGs.
  if (n == 0)
    n = camera && !live
            ? VQ_MISSING
            : vq_scan_document(rgba, info.width, info.height, info.stride,
                               bytes.data(), bytes.size());
  AndroidBitmap_unlockPixels(env, image);
  return result(env, bytes.data(), n);
}
API(scan)(JNIEnv *env, jobject, jobject image) {
  return scanImage(env, image, false, false);
}
API(scanCamera)(JNIEnv *env, jobject, jobject image, jboolean live) {
  return scanImage(env, image, true, live);
}
API(info)(JNIEnv *env, jobject, jbyteArray a, jlongArray details) {
  auto d = from(env, a);
  int n = d.size();
  if (!details || env->GetArrayLength(details) < 6)
    return error(env, VQ_SIZE);
  VQPiece piece{};
  VQInfo info{};
  jlong meta[6] = {};
  int r = vq_piece(d.data(), n, &piece);
  if (r > 0) {
    meta[3] = (jlong)piece.id;
    meta[4] = piece.index;
    meta[5] = piece.count;
  } else if (r == VQ_FORMAT) {
    r = vq_inspect(d.data(), n, &info);
    if (r < 0)
      return error(env, r);
    meta[0] = info.samples;
    meta[1] = info.mode;
    meta[2] = info.timestamp;
  } else
    return error(env, r);
  env->SetLongArrayRegion(details, 0, 6, meta);
  if (env->GetArrayLength(details) >= 7) {
    jlong rate = vq_sample_rate(d.data(), n);
    env->SetLongArrayRegion(details, 6, 1, &rate);
  }
  return result(env, info.title, strlen(info.title));
}
API(pcm)(JNIEnv *env, jobject, jbyteArray a) {
  auto d = from(env, a);
  VQInfo info{};
  int n = vq_inspect(d.data(), d.size(), &info);
  if (n < 0)
    return error(env, n);
  std::vector<int16_t> pcm(info.samples);
  n = vq_decode(d.data(), d.size(), pcm.data(), info.samples);
  return result(env, pcm.data(), n < 0 ? n : n * 2);
}
API(join)(JNIEnv *env, jobject, jbyteArray a) {
  auto d = from(env, a);
  Bytes out(VQ_OPUS_LIMIT);
  int n = vq_join(d.data(), d.size(), out.data(), out.size());
  return result(env, out.data(), n);
}
