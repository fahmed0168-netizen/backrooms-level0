#include "Shader.h"
#include "../Core/Log.h"
#include <glm/gtc/type_ptr.hpp>
#include <vector>

static GLuint compileStage(GLenum type, const char* src, const char* debugName) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        GLint len = 0;
        glGetShaderiv(s, GL_INFO_LOG_LENGTH, &len);
        std::vector<char> log((size_t)(len > 1 ? len : 1));
        glGetShaderInfoLog(s, len, nullptr, log.data());
        LOG_ERROR("shader compile failed (%s, %s):\n%s", debugName,
                  type == GL_VERTEX_SHADER ? "vertex" : "fragment", log.data());
        glDeleteShader(s);
        return 0;
    }
    return s;
}

bool Shader::build(const char* vertexSrc, const char* fragmentSrc, const char* debugName) {
    name_ = debugName ? debugName : "shader";
    GLuint vs = compileStage(GL_VERTEX_SHADER, vertexSrc, name_.c_str());
    GLuint fs = compileStage(GL_FRAGMENT_SHADER, fragmentSrc, name_.c_str());
    if (!vs || !fs) { if (vs) glDeleteShader(vs); if (fs) glDeleteShader(fs); return false; }

    program_ = glCreateProgram();
    glAttachShader(program_, vs);
    glAttachShader(program_, fs);
    glLinkProgram(program_);
    glDeleteShader(vs);
    glDeleteShader(fs);

    GLint ok = 0;
    glGetProgramiv(program_, GL_LINK_STATUS, &ok);
    if (!ok) {
        GLint len = 0;
        glGetProgramiv(program_, GL_INFO_LOG_LENGTH, &len);
        std::vector<char> log((size_t)(len > 1 ? len : 1));
        glGetProgramInfoLog(program_, len, nullptr, log.data());
        LOG_ERROR("program link failed (%s):\n%s", name_.c_str(), log.data());
        glDeleteProgram(program_);
        program_ = 0;
        return false;
    }
    return true;
}

void Shader::destroy() { if (program_) { glDeleteProgram(program_); program_ = 0; } }
void Shader::use() const { glUseProgram(program_); }
GLint Shader::loc(const char* n) const { return glGetUniformLocation(program_, n); }

void Shader::setInt(const char* n, int v) const { glUniform1i(loc(n), v); }
void Shader::setFloat(const char* n, float v) const { glUniform1f(loc(n), v); }
void Shader::setVec2(const char* n, const glm::vec2& v) const { glUniform2f(loc(n), v.x, v.y); }
void Shader::setVec3(const char* n, const glm::vec3& v) const { glUniform3f(loc(n), v.x, v.y, v.z); }
void Shader::setVec4(const char* n, const glm::vec4& v) const { glUniform4f(loc(n), v.x, v.y, v.z, v.w); }
void Shader::setMat4(const char* n, const glm::mat4& m) const { glUniformMatrix4fv(loc(n), 1, GL_FALSE, glm::value_ptr(m)); }
void Shader::setFloatArray(const char* n, const float* v, int count) const { glUniform1fv(loc(n), count, v); }
void Shader::setVec3Array(const char* n, const float* v, int count) const { glUniform3fv(loc(n), count, v); }
