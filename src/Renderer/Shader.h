#pragma once
#include "../Core/GL.h"
#include <glm/glm.hpp>
#include <string>

class Shader {
public:
    bool build(const char* vertexSrc, const char* fragmentSrc, const char* debugName);
    void destroy();
    void use() const;
    GLuint id() const { return program_; }
    GLint loc(const char* name) const;

    void setInt(const char* n, int v) const;
    void setFloat(const char* n, float v) const;
    void setVec2(const char* n, const glm::vec2& v) const;
    void setVec3(const char* n, const glm::vec3& v) const;
    void setVec4(const char* n, const glm::vec4& v) const;
    void setMat4(const char* n, const glm::mat4& m) const;
    void setFloatArray(const char* n, const float* v, int count) const;
    void setVec3Array(const char* n, const float* v, int count) const;

private:
    GLuint program_ = 0;
    std::string name_;
};
