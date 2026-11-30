#pragma once

// Cross-platform logging macros. On Android they forward to logcat; on other
// platforms (used for host-side tests) they print to stdout.
#if defined(__ANDROID__)
#include <android/log.h>
#define LOG_TAG "NativeFps"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)
#else
#include <cstdio>
#define LOGI(...) do { std::printf("[I] "); std::printf(__VA_ARGS__); std::printf("\n"); } while (0)
#define LOGW(...) do { std::printf("[W] "); std::printf(__VA_ARGS__); std::printf("\n"); } while (0)
#define LOGE(...) do { std::printf("[E] "); std::printf(__VA_ARGS__); std::printf("\n"); } while (0)
#endif
