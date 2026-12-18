#pragma once
#include "../Core/GL.h"
#include <glm/glm.hpp>
#include <vector>

struct Vertex {
    glm::vec3 pos;
    glm::vec3 normal;
    glm::vec2 uv;
};

// One static geometry batch: a single VAO/VBO/IBO pair.
class Mesh {
public:
    void upload(const std::vector<Vertex>& vertices, const std::vector<uint32_t>& indices);
    void destroy();
    void draw() const;
    bool valid() const { return vao_ != 0 && indexCount_ > 0; }
    GLsizei indexCount() const { return indexCount_; }
    const glm::vec3& boundsMin() const { return boundsMin_; }
    const glm::vec3& boundsMax() const { return boundsMax_; }
    glm::vec3 boundsCenter() const { return (boundsMin_ + boundsMax_) * 0.5f; }
    float boundsRadius() const { return glm::length(boundsMax_ - boundsCenter()); }

private:
    GLuint vao_ = 0, vbo_ = 0, ibo_ = 0;
    GLsizei indexCount_ = 0;
    glm::vec3 boundsMin_{0.0f}, boundsMax_{0.0f};
};
