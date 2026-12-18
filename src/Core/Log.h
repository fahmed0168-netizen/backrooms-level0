#pragma once
#include <cstdio>
#include <string>

// Thread-unsafe, single-threaded logging: console + a log file next to the exe
// so a crash on a machine we cannot debug leaves a trace.
void logInit(const char* fileName);
void logShutdown();
void logWrite(const char* level, const char* fmt, ...);
const char* logFilePath();

#define LOG_INFO(...)  logWrite("INFO ", __VA_ARGS__)
#define LOG_WARN(...)  logWrite("WARN ", __VA_ARGS__)
#define LOG_ERROR(...) logWrite("ERROR", __VA_ARGS__)
