#pragma once
#include <chrono>
#include <stdio.h>
inline uint32_t millis() { static auto t0 = std::chrono::steady_clock::now(); return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count(); }
struct Ser { void println(const char* s) { puts(s); } template <class... A> void printf(const char* f, A... a) { ::printf(f, a...); } }; static Ser Serial;
