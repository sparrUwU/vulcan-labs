#pragma once

#include <vector>
#include <glm/vec3.hpp>
#include <cstdint>

struct Vertex {
    glm::vec3 position;
    glm::vec3 normal;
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
