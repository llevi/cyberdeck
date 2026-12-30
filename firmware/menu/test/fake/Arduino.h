// Just enough Arduino to run storage.cpp on a PC.
#pragma once
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
extern std::string serialOut;
struct FakeSerial {
  void println(const char* s) { serialOut += s; serialOut += '\n'; }
  void printf(const char* f, ...) { char b[256]; va_list a; va_start(a, f); vsnprintf(b, sizeof b, f, a); va_end(a); serialOut += b; }
};
extern FakeSerial Serial;
