#include <cstdint>
#include <cstdlib>
#include <iostream>

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <imgui.h>
#include <backends/imgui_impl_glfw.h>

#include "graphics_internal.hpp"
#include "application.hpp"

namespace {

constexpr int32_t default_window_width = 1280;
constexpr int32_t default_window_height = 720;

constexpr char default_window_title[] = "Vulkan Starter App";

GLFWwindow* glfw_window = nullptr;

void log(const char* message) {
    std::cerr << message << std::endl;
}

}

int main() {

    if (!glfwInit()) {
        return EXIT_FAILURE;
    }

    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);

    glfw_window = glfwCreateWindow(
        default_window_width,
        default_window_height,
        default_window_title,
        nullptr,
        nullptr
    );

    if (glfw_window == nullptr) {
        glfwTerminate();
        return EXIT_FAILURE;
    }

    glfwSetFramebufferSizeCallback(
        glfw_window,
        [](GLFWwindow*, int width, int height) {
            std::cerr << "Framebuffer resized: "
                      << width << "x" << height << std::endl;

            if (width > 0 && height > 0) {
                graphics::internal::resize(width, height);
            }
        }
    );

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();

    if (!ImGui_ImplGlfw_InitForVulkan(glfw_window, true)) {

        ImGui::DestroyContext();
        glfwDestroyWindow(glfw_window);
        glfwTerminate();

        return EXIT_FAILURE;
    }

    if (!graphics::internal::initialize(glfw_window)) {

        ImGui_ImplGlfw_Shutdown();
        ImGui::DestroyContext();
        glfwDestroyWindow(glfw_window);
        glfwTerminate();

        return EXIT_FAILURE;
    }

    if (!application::initialize()) {

        graphics::internal::shutdown();
        ImGui_ImplGlfw_Shutdown();
        ImGui::DestroyContext();
        glfwDestroyWindow(glfw_window);
        glfwTerminate();

        return EXIT_FAILURE;
    }

    while (!glfwWindowShouldClose(glfw_window)) {
        glfwPollEvents();

        ImGui_ImplGlfw_NewFrame();

        ImGui::NewFrame();
        application::update(glfwGetTime());
        ImGui::Render();

        graphics::internal::FrameData fd =
            graphics::internal::prepare();

        application::render(fd);

        graphics::internal::submitAndPresent();

    }


    application::shutdown();
    graphics::internal::shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    glfwDestroyWindow(glfw_window);
    glfwTerminate();

    return EXIT_SUCCESS;
}