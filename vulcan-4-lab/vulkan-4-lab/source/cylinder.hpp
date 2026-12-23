#pragma once

#include <vector>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <cstdint>

struct Vertex {
    glm::vec3 position;
    glm::vec3 normal;
    glm::vec2 uv;
};

struct CylinderMesh {
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
};

CylinderMesh createCylinder(
    float radius,
    float height,
    uint32_t segments
);
