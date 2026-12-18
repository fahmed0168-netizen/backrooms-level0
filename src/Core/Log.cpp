#include "Log.h"
#include <cstdarg>
#include <cstring>
#include <ctime>

static FILE* g_file = nullptr;
static char  g_path[1024] = "backrooms-log.txt";

void logInit(const char* fileName) {
    std::snprintf(g_path, sizeof(g_path), "%s", fileName);
    g_file = std::fopen(g_path, "w");
    if (!g_file) std::snprintf(g_path, sizeof(g_path), "%s", "backrooms-log.txt");
    logWrite("INFO ", "=== THE BACKROOMS: LEVEL 0 === log opened");
}

void logShutdown() {
    if (g_file) { std::fclose(g_file); g_file = nullptr; }
}

const char* logFilePath() { return g_path; }

void logWrite(const char* level, const char* fmt, ...) {
    char msg[4096];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);

    std::fprintf(stdout, "[%s] %s\n", level, msg);
    std::fflush(stdout);
    if (g_file) {
        std::fprintf(g_file, "[%s] %s\n", level, msg);
        std::fflush(g_file);
    }
}
