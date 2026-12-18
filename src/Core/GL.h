// Minimal OpenGL 3.3 core function loader.
// Declares the GL types, pulls constants from the generated Khronos list and
// resolves every entry point at runtime through the active platform.
#pragma once
#include <cstddef>
#include <cstdint>
#include "../../third_party/GLConstants.h"

typedef unsigned int  GLenum;
typedef unsigned char GLboolean;
typedef unsigned int  GLbitfield;
typedef signed char   GLbyte;
typedef short         GLshort;
typedef int           GLint;
typedef unsigned char GLubyte;
typedef unsigned short GLushort;
typedef unsigned int  GLuint;
typedef int           GLsizei;
typedef float         GLfloat;
typedef float         GLclampf;
typedef double        GLdouble;
typedef char          GLchar;
typedef ptrdiff_t     GLintptr;
typedef ptrdiff_t     GLsizeiptr;

#ifdef _WIN32
#  define GLAPIENTRY __stdcall
#else
#  define GLAPIENTRY
#endif

#define GL_FUNCTIONS(X) \
  X(void,        Clear,                    (GLbitfield mask)) \
  X(void,        ClearColor,               (GLfloat r, GLfloat g, GLfloat b, GLfloat a)) \
  X(void,        Viewport,                 (GLint x, GLint y, GLsizei w, GLsizei h)) \
  X(void,        Enable,                   (GLenum cap)) \
  X(void,        Disable,                  (GLenum cap)) \
  X(void,        BlendFunc,                (GLenum s, GLenum d)) \
  X(void,        DepthFunc,                (GLenum f)) \
  X(void,        DepthMask,                (GLboolean m)) \
  X(void,        CullFace,                 (GLenum m)) \
  X(void,        FrontFace,                (GLenum m)) \
  X(void,        DrawElements,             (GLenum mode, GLsizei count, GLenum type, const void* idx)) \
  X(void,        DrawArrays,               (GLenum mode, GLint first, GLsizei count)) \
  X(void,        GenBuffers,               (GLsizei n, GLuint* b)) \
  X(void,        BindBuffer,               (GLenum t, GLuint b)) \
  X(void,        BufferData,               (GLenum t, GLsizeiptr size, const void* data, GLenum usage)) \
  X(void,        DeleteBuffers,            (GLsizei n, const GLuint* b)) \
  X(void,        GenVertexArrays,          (GLsizei n, GLuint* a)) \
  X(void,        BindVertexArray,          (GLuint a)) \
  X(void,        DeleteVertexArrays,       (GLsizei n, const GLuint* a)) \
  X(void,        EnableVertexAttribArray,  (GLuint i)) \
  X(void,        DisableVertexAttribArray, (GLuint i)) \
  X(void,        VertexAttribPointer,      (GLuint i, GLint size, GLenum type, GLboolean norm, GLsizei stride, const void* p)) \
  X(GLuint,      CreateShader,             (GLenum t)) \
  X(void,        ShaderSource,             (GLuint s, GLsizei count, const GLchar* const* str, const GLint* len)) \
  X(void,        CompileShader,            (GLuint s)) \
  X(void,        GetShaderiv,              (GLuint s, GLenum p, GLint* v)) \
  X(void,        GetShaderInfoLog,         (GLuint s, GLsizei maxLen, GLsizei* len, GLchar* log)) \
  X(GLuint,      CreateProgram,            (void)) \
  X(void,        AttachShader,             (GLuint p, GLuint s)) \
  X(void,        LinkProgram,              (GLuint p)) \
  X(void,        GetProgramiv,             (GLuint p, GLenum n, GLint* v)) \
  X(void,        GetProgramInfoLog,        (GLuint p, GLsizei maxLen, GLsizei* len, GLchar* log)) \
  X(void,        UseProgram,               (GLuint p)) \
  X(void,        DeleteShader,             (GLuint s)) \
  X(void,        DeleteProgram,            (GLuint p)) \
  X(GLint,       GetUniformLocation,       (GLuint p, const GLchar* n)) \
  X(void,        Uniform1i,                (GLint l, GLint v)) \
  X(void,        Uniform1f,                (GLint l, GLfloat v)) \
  X(void,        Uniform2f,                (GLint l, GLfloat a, GLfloat b)) \
  X(void,        Uniform3f,                (GLint l, GLfloat a, GLfloat b, GLfloat c)) \
  X(void,        Uniform4f,                (GLint l, GLfloat a, GLfloat b, GLfloat c, GLfloat d)) \
  X(void,        Uniform1fv,               (GLint l, GLsizei n, const GLfloat* v)) \
  X(void,        Uniform2fv,               (GLint l, GLsizei n, const GLfloat* v)) \
  X(void,        Uniform3fv,               (GLint l, GLsizei n, const GLfloat* v)) \
  X(void,        Uniform4fv,               (GLint l, GLsizei n, const GLfloat* v)) \
  X(void,        UniformMatrix4fv,         (GLint l, GLsizei n, GLboolean t, const GLfloat* v)) \
  X(void,        GenTextures,              (GLsizei n, GLuint* t)) \
  X(void,        BindTexture,              (GLenum t, GLuint tex)) \
  X(void,        TexImage2D,               (GLenum t, GLint lvl, GLint ifmt, GLsizei w, GLsizei h, GLint border, GLenum fmt, GLenum type, const void* data)) \
  X(void,        TexSubImage2D,            (GLenum t, GLint lvl, GLint x, GLint y, GLsizei w, GLsizei h, GLenum fmt, GLenum type, const void* data)) \
  X(void,        TexParameteri,            (GLenum t, GLenum p, GLint v)) \
  X(void,        GenerateMipmap,           (GLenum t)) \
  X(void,        ActiveTexture,            (GLenum t)) \
  X(void,        DeleteTextures,           (GLsizei n, const GLuint* t)) \
  X(void,        PixelStorei,              (GLenum p, GLint v)) \
  X(void,        GenFramebuffers,          (GLsizei n, GLuint* f)) \
  X(void,        BindFramebuffer,          (GLenum t, GLuint f)) \
  X(void,        FramebufferTexture2D,     (GLenum t, GLenum att, GLenum text, GLuint tex, GLint lvl)) \
  X(GLenum,      CheckFramebufferStatus,   (GLenum t)) \
  X(void,        GenRenderbuffers,         (GLsizei n, GLuint* r)) \
  X(void,        BindRenderbuffer,         (GLenum t, GLuint r)) \
  X(void,        RenderbufferStorage,      (GLenum t, GLenum fmt, GLsizei w, GLsizei h)) \
  X(void,        FramebufferRenderbuffer,  (GLenum t, GLenum att, GLenum rt, GLuint rb)) \
  X(void,        DeleteFramebuffers,       (GLsizei n, const GLuint* f)) \
  X(void,        DeleteRenderbuffers,      (GLsizei n, const GLuint* r)) \
  X(void,        BlitFramebuffer,          (GLint sx0, GLint sy0, GLint sx1, GLint sy1, GLint dx0, GLint dy0, GLint dx1, GLint dy1, GLbitfield mask, GLenum filter)) \
  X(const GLubyte*, GetString,             (GLenum n)) \
  X(void,        GetIntegerv,              (GLenum n, GLint* v)) \
  X(void,        ReadPixels,               (GLint x, GLint y, GLsizei w, GLsizei h, GLenum fmt, GLenum type, void* data)) \
  X(GLenum,      GetError,                 (void)) \
  X(void,        Scissor,                  (GLint x, GLint y, GLsizei w, GLsizei h)) \
  X(void,        PolygonOffset,            (GLfloat f, GLfloat u)) \
  X(void,        Finish,                   (void)) \
  X(void,        DrawBuffer,               (GLenum b)) \
  X(void,        ReadBuffer,               (GLenum b))

#define GL_DECLARE(ret, name, params) typedef ret (GLAPIENTRY *PFN_##name) params; extern PFN_##name gl##name;
GL_FUNCTIONS(GL_DECLARE)
#undef GL_DECLARE

// getProc returns nullptr for unknown names. Returns false if a required
// function is missing.
bool glLoadFunctions(void* (*getProc)(const char*));
