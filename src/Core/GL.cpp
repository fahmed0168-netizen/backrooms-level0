#include "GL.h"
#include "Log.h"

#define GL_DEFINE(ret, name, params) PFN_##name gl##name = nullptr;
GL_FUNCTIONS(GL_DEFINE)
#undef GL_DEFINE

bool glLoadFunctions(void* (*getProc)(const char*)) {
    int missing = 0;
#define GL_LOAD(ret, name, params) \
    gl##name = (PFN_##name)getProc("gl" #name); \
    if (!gl##name) { LOG_ERROR("OpenGL entry point missing: gl%s", #name); missing++; }
    GL_FUNCTIONS(GL_LOAD)
#undef GL_LOAD
    return missing == 0;
}
