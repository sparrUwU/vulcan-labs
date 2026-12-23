
#include "cylinder.hpp"

#include <cmath>
#include <numbers>

CylinderMesh createCylinder(
    float radius,
    float height,
    uint32_t segments
) {
    CylinderMesh mesh;

    if (radius <= 0.0f || height <= 0.0f || segments < 3) {
        return mesh;
    }

    const float halfHeight = height / 2.0f;

    for (uint32_t i = 0; i <= segments; ++i) {
        const float angle =
            2.0f * std::numbers::pi_v<float> * i / segments;

        const float x = radius * std::cos(angle);
        const float z = radius * std::sin(angle);

        const float colorFactor =
            static_cast<float>(i) / segments;

        glm::vec3 color(
            0.2f + 0.8f * colorFactor,
            0.3f,
            1.0f - 0.8f * colorFactor
        );

        mesh.vertices.push_back({
            {x, -halfHeight, z},
            color
        });

        mesh.vertices.push_back({
            {x, halfHeight, z},
            color
        });
    }

    for (uint32_t i = 0; i < segments; ++i) {
        uint32_t bottom = 2 * i;
        uint32_t top = bottom + 1;

        uint32_t nextBottom = bottom + 2;
        uint32_t nextTop = bottom + 3;

        mesh.indices.insert(mesh.indices.end(), {
            bottom, top, nextBottom,
            nextBottom, top, nextTop
        });
    }

    const uint32_t bottomStart =
        static_cast<uint32_t>(mesh.vertices.size());

    for (uint32_t i = 0; i <= segments; ++i) {
        const float angle =
            2.0f * std::numbers::pi_v<float> * i / segments;

        const float x = radius * std::cos(angle);
        const float z = radius * std::sin(angle);

        mesh.vertices.push_back({
            {x, -halfHeight, z},
            {0.2f, 0.7f, 1.0f}
        });
    }

    const uint32_t bottomCenter =
        static_cast<uint32_t>(mesh.vertices.size());

    mesh.vertices.push_back({
        {0.0f, -halfHeight, 0.0f},
        {0.2f, 0.7f, 1.0f}
    });

    const uint32_t topStart =
        static_cast<uint32_t>(mesh.vertices.size());

    for (uint32_t i = 0; i <= segments; ++i) {
        const float angle =
            2.0f * std::numbers::pi_v<float> * i / segments;

        const float x = radius * std::cos(angle);
        const float z = radius * std::sin(angle);

        mesh.vertices.push_back({
            {x, halfHeight, z},
            {1.0f, 0.5f, 0.2f}
        });
    }

    const uint32_t topCenter =
        static_cast<uint32_t>(mesh.vertices.size());

    mesh.vertices.push_back({
        {0.0f, halfHeight, 0.0f},
        {1.0f, 0.5f, 0.2f}
    });

    for (uint32_t i = 0; i < segments; ++i) {
        mesh.indices.insert(mesh.indices.end(), {
            bottomCenter,
            bottomStart + i + 1,
            bottomStart + i
        });

        mesh.indices.insert(mesh.indices.end(), {
            topCenter,
            topStart + i,
            topStart + i + 1
        });
    }


    return mesh;
}
