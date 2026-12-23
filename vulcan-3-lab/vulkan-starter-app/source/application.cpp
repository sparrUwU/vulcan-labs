#include "application.hpp"
#include <iostream>
#include <imgui.h>
#include <fstream>
#include <vector>
#include <stdexcept>
#include <string>
#include <cstring>
#include <vk_mem_alloc.h>
#include <glm/mat4x4.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/ext/matrix_clip_space.hpp>
#include <glm/ext/matrix_transform.hpp>
#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>
#include "cylinder.hpp"

namespace application {

namespace {
    struct alignas(16) ModelData {
        glm::mat4 mvp;
        glm::mat4 model;
    };

    struct TextureData {
        int width = 0;
        int height = 0;
        std::vector<unsigned char> pixels;
    };

    TextureData loadTexture(const std::string& path) {
        TextureData texture;

        int channels = 0;
        stbi_uc* data = stbi_load(
            path.c_str(),
            &texture.width,
            &texture.height,
            &channels,
            STBI_rgb_alpha
        );

        if (!data) {
            throw std::runtime_error(
                "Failed to load texture: " + path
            );
        }

        size_t imageSize =
            static_cast<size_t>(texture.width) *
            texture.height * 4;

        texture.pixels.assign(data, data + imageSize);

        stbi_image_free(data);

        return texture;
    }

    struct alignas(16) SceneData {
        glm::vec4 lightDirection;
        glm::vec4 lightColor;
        glm::vec4 ambientColor;
        glm::vec4 materialColor;
        glm::vec4 specularColor;
        glm::vec4 cameraPosition;
        glm::vec4 parameters;
    };

    graphics::internal::MeshBuffers cylinder_buffers;
    graphics::internal::Texture cylinder_texture;

    VkPipeline cylinder_pipeline = VK_NULL_HANDLE;
    VkPipelineLayout cylinder_pipeline_layout = VK_NULL_HANDLE;
    VkShaderModule vertex_shader = VK_NULL_HANDLE;
    VkShaderModule fragment_shader = VK_NULL_HANDLE;
    VkDescriptorSetLayout scene_descriptor_set_layout = VK_NULL_HANDLE;
    VkBuffer scene_uniform_buffer = VK_NULL_HANDLE;
    VmaAllocation scene_uniform_allocation = VK_NULL_HANDLE;
    VkBuffer model_uniform_buffer = VK_NULL_HANDLE;
    VmaAllocation model_uniform_allocation = VK_NULL_HANDLE;
    void* model_uniform_mapped_data = nullptr;

    VkDeviceSize model_uniform_stride = 0;

    constexpr uint32_t MAX_MODELS = 100;
    VkDescriptorPool scene_descriptor_pool = VK_NULL_HANDLE;
    VkDescriptorSet scene_descriptor_set = VK_NULL_HANDLE;

    void* scene_uniform_mapped_data = nullptr;

    float rotation_x = 55.0f;
    float rotation_y = 0.0f;
    float rotation_z = 0.0f;

    float scale = 1.0f;
    glm::vec3 position(0.0f, 0.0f, 0.0f);
    glm::vec3 camera_position(0.0f, 0.0f, 5.0f);
    glm::vec3 camera_target(0.0f, 0.0f, 0.0f);
    glm::vec3 light_direction(-1.0f, 1.0f, 0.3f);
    glm::vec3 light_color(1.0f, 1.0f, 1.0f);
    glm::vec3 material_color(0.3f, 0.55f, 0.85f);
    glm::vec3 specular_color(0.5f, 0.5f, 0.5f);
    glm::vec3 ambient_color(0.15f, 0.15f, 0.15f);
    float ambient_intensity = 1.0f;
    float shininess = 32.0f;

    int projection_type = 0;


    bool createSceneDescriptorSetLayout() {
        VkDescriptorSetLayoutBinding bindings[3]{};

        bindings[0].binding = 0;
        bindings[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        bindings[0].descriptorCount = 1;
        bindings[0].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;

        bindings[1].binding = 1;
        bindings[1].descriptorType =
            VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        bindings[1].descriptorCount = 1;
        bindings[1].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;

        bindings[2].binding = 2;
        bindings[2].descriptorType =
            VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
        bindings[2].descriptorCount = 1;
        bindings[2].stageFlags = VK_SHADER_STAGE_VERTEX_BIT;

        VkDescriptorSetLayoutCreateInfo layout_info{};
        layout_info.sType =
            VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
        layout_info.bindingCount = 3;
        layout_info.pBindings = bindings;

        if (vkCreateDescriptorSetLayout(
                graphics::internal::context.device,
                &layout_info,
                nullptr,
                &scene_descriptor_set_layout) != VK_SUCCESS) {
            std::cerr << "Failed to create scene descriptor set layout\n";
            return false;
        }

        return true;
    }

    std::vector<char> readShaderFile(const std::string& filename) {
        std::ifstream file(filename, std::ios::ate | std::ios::binary);

        if (!file.is_open()) {
            throw std::runtime_error("Failed to open shader file: " + filename);
        }

        const size_t file_size = static_cast<size_t>(file.tellg());

        std::vector<char> buffer(file_size);

        file.seekg(0);
        file.read(buffer.data(), static_cast<std::streamsize>(file_size));

        return buffer;
    }

    VkShaderModule createShaderModule(const std::vector<char>& code) {
        VkShaderModuleCreateInfo create_info{};
        create_info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
        create_info.codeSize = code.size();
        create_info.pCode =
            reinterpret_cast<const uint32_t*>(code.data());

        VkShaderModule shader_module = VK_NULL_HANDLE;

        if (vkCreateShaderModule(
            graphics::internal::context.device,
            &create_info,
            nullptr,
            &shader_module
        ) != VK_SUCCESS) {
            std::cerr << "Failed to create shader module\n";
            return VK_NULL_HANDLE;
        }

        return shader_module;
    }

    bool createCylinderPipelineLayout() {
        VkPipelineLayoutCreateInfo layout_info{};
        layout_info.sType =
            VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;

        layout_info.setLayoutCount = 1;
        layout_info.pSetLayouts = &scene_descriptor_set_layout;

        layout_info.pushConstantRangeCount = 0;
        layout_info.pPushConstantRanges = nullptr;

        if (vkCreatePipelineLayout(
                graphics::internal::context.device,
                &layout_info,
                nullptr,
                &cylinder_pipeline_layout
            ) != VK_SUCCESS) {
            std::cerr << "Failed to create pipeline layout\n";
            return false;
        }

        return true;
    }

    void getVertexInputInfo(
        VkPipelineVertexInputStateCreateInfo& vertex_input,
        VkVertexInputBindingDescription& binding,
        VkVertexInputAttributeDescription attributes[3]
    ) {
        binding.binding = 0;
        binding.stride = sizeof(Vertex);
        binding.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;

        attributes[0].binding = 0;
        attributes[0].location = 0;
        attributes[0].format = VK_FORMAT_R32G32B32_SFLOAT;
        attributes[0].offset = offsetof(Vertex, position);

        attributes[1].binding = 0;
        attributes[1].location = 1;
        attributes[1].format = VK_FORMAT_R32G32B32_SFLOAT;
        attributes[1].offset = offsetof(Vertex, normal);

        attributes[2].binding = 0;
        attributes[2].location = 2;
        attributes[2].format = VK_FORMAT_R32G32_SFLOAT;
        attributes[2].offset = offsetof(Vertex, uv);

        vertex_input = {};
        vertex_input.sType =
            VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
        vertex_input.vertexBindingDescriptionCount = 1;
        vertex_input.pVertexBindingDescriptions = &binding;
        vertex_input.vertexAttributeDescriptionCount = 3;
        vertex_input.pVertexAttributeDescriptions = attributes;
    }

    void getInputAssemblyInfo(
        VkPipelineInputAssemblyStateCreateInfo& input_assembly
    ) {
        input_assembly = {};
        input_assembly.sType =
            VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;

        input_assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        input_assembly.primitiveRestartEnable = VK_FALSE;
    }

    void getRasterizationInfo(
        VkPipelineRasterizationStateCreateInfo& rasterization
    ) {
        rasterization = {};
        rasterization.sType =
            VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;

        rasterization.depthClampEnable = VK_FALSE;
        rasterization.rasterizerDiscardEnable = VK_FALSE;
        rasterization.polygonMode = VK_POLYGON_MODE_FILL;
        rasterization.lineWidth = 1.0f;

        rasterization.cullMode = VK_CULL_MODE_NONE;
        rasterization.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;

        rasterization.depthBiasEnable = VK_FALSE;
    }

    void getDepthStencilInfo(
        VkPipelineDepthStencilStateCreateInfo& depth_stencil
    ) {
        depth_stencil = {};
        depth_stencil.sType =
            VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;

        depth_stencil.depthTestEnable = VK_TRUE;
        depth_stencil.depthWriteEnable = VK_TRUE;
        depth_stencil.depthCompareOp = VK_COMPARE_OP_LESS;

        depth_stencil.depthBoundsTestEnable = VK_FALSE;
        depth_stencil.stencilTestEnable = VK_FALSE;
    }

    void getColorBlendInfo(
        VkPipelineColorBlendAttachmentState& color_blend_attachment,
        VkPipelineColorBlendStateCreateInfo& color_blending
    ) {
        color_blend_attachment = {};
        color_blend_attachment.colorWriteMask =
            VK_COLOR_COMPONENT_R_BIT |
            VK_COLOR_COMPONENT_G_BIT |
            VK_COLOR_COMPONENT_B_BIT |
            VK_COLOR_COMPONENT_A_BIT;

        color_blend_attachment.blendEnable = VK_FALSE;

        color_blending = {};
        color_blending.sType =
            VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;

        color_blending.logicOpEnable = VK_FALSE;
        color_blending.attachmentCount = 1;
        color_blending.pAttachments = &color_blend_attachment;
    }

    void getDynamicStateInfo(
        VkPipelineDynamicStateCreateInfo& dynamic_state,
        VkDynamicState dynamic_states[2]
    ) {
        dynamic_states[0] = VK_DYNAMIC_STATE_VIEWPORT;
        dynamic_states[1] = VK_DYNAMIC_STATE_SCISSOR;

        dynamic_state = {};
        dynamic_state.sType =
            VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;

        dynamic_state.dynamicStateCount = 2;
        dynamic_state.pDynamicStates = dynamic_states;
    }

    void getMultisampleInfo(
        VkPipelineMultisampleStateCreateInfo& multisampling
    ) {
        multisampling = {};
        multisampling.sType =
            VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;

        multisampling.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
        multisampling.sampleShadingEnable = VK_FALSE;
    }

    bool createCylinderPipeline() {
        VkPipelineShaderStageCreateInfo shader_stages[2]{};

        shader_stages[0].sType =
            VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        shader_stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
        shader_stages[0].module = vertex_shader;
        shader_stages[0].pName = "main";

        shader_stages[1].sType =
            VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        shader_stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
        shader_stages[1].module = fragment_shader;
        shader_stages[1].pName = "main";

        // Vertex input
        VkPipelineVertexInputStateCreateInfo vertex_input{};
        VkVertexInputBindingDescription binding{};
        VkVertexInputAttributeDescription attributes[3]{};

        getVertexInputInfo(vertex_input, binding, attributes);

        // Input assembly
        VkPipelineInputAssemblyStateCreateInfo input_assembly{};
        getInputAssemblyInfo(input_assembly);

        // Viewport and scissor
        VkPipelineViewportStateCreateInfo viewport_state{};
        viewport_state.sType =
            VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
        viewport_state.viewportCount = 1;
        viewport_state.scissorCount = 1;

        // Rasterization
        VkPipelineRasterizationStateCreateInfo rasterization{};
        getRasterizationInfo(rasterization);

        // Multisampling
        VkPipelineMultisampleStateCreateInfo multisampling{};
        getMultisampleInfo(multisampling);

        // Depth testing
        VkPipelineDepthStencilStateCreateInfo depth_stencil{};
        getDepthStencilInfo(depth_stencil);

        // Color blending
        VkPipelineColorBlendAttachmentState color_attachment{};
        VkPipelineColorBlendStateCreateInfo color_blending{};

        getColorBlendInfo(color_attachment, color_blending);

        // Dynamic states
        VkPipelineDynamicStateCreateInfo dynamic_state{};
        VkDynamicState dynamic_states[2]{};

        getDynamicStateInfo(dynamic_state, dynamic_states);

        // Pipeline creation
        VkGraphicsPipelineCreateInfo pipeline_info{};
        pipeline_info.sType =
            VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;

        pipeline_info.stageCount = 2;
        pipeline_info.pStages = shader_stages;

        pipeline_info.pVertexInputState = &vertex_input;
        pipeline_info.pInputAssemblyState = &input_assembly;
        pipeline_info.pViewportState = &viewport_state;
        pipeline_info.pRasterizationState = &rasterization;
        pipeline_info.pMultisampleState = &multisampling;
        pipeline_info.pDepthStencilState = &depth_stencil;
        pipeline_info.pColorBlendState = &color_blending;
        pipeline_info.pDynamicState = &dynamic_state;

        pipeline_info.layout = cylinder_pipeline_layout;
        pipeline_info.renderPass =
            graphics::internal::context.render_pass;
        pipeline_info.subpass = 0;

        if (vkCreateGraphicsPipelines(
            graphics::internal::context.device,
            VK_NULL_HANDLE,
            1,
            &pipeline_info,
            nullptr,
            &cylinder_pipeline
        ) != VK_SUCCESS) {
            std::cerr << "Failed to create graphics pipeline\n";
            return false;
        }

        return true;
    }

    bool createSceneUniformBuffer() {
        VkBufferCreateInfo buffer_info{};
        buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
        buffer_info.size = sizeof(SceneData);
        buffer_info.usage = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT;
        buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

        VmaAllocationCreateInfo allocation_info{};
        allocation_info.usage = VMA_MEMORY_USAGE_AUTO;
        allocation_info.flags =
            VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT |
            VMA_ALLOCATION_CREATE_MAPPED_BIT;

        VmaAllocationInfo result_info{};

        if (vmaCreateBuffer(
                graphics::internal::context.allocator,
                &buffer_info,
                &allocation_info,
                &scene_uniform_buffer,
                &scene_uniform_allocation,
                &result_info
            ) != VK_SUCCESS) {
            std::cerr << "Failed to create scene uniform buffer\n";
            return false;
        }

        scene_uniform_mapped_data = result_info.pMappedData;

        return true;
    }

    bool createModelUniformBuffer() {
        auto& context = graphics::internal::context;

        // Получаем ограничения физического устройства
        VkPhysicalDeviceProperties properties{};
        vkGetPhysicalDeviceProperties(
            context.physical_device,
            &properties
        );

        VkDeviceSize alignment =
            properties.limits.minUniformBufferOffsetAlignment;

        if (alignment == 0) {
            alignment = 1;
        }

        // Выравниваем размер одной структуры
        model_uniform_stride =
            (sizeof(ModelData) + alignment - 1) / alignment * alignment;

        VkBufferCreateInfo buffer_info{};
        buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
        buffer_info.size = model_uniform_stride * MAX_MODELS;
        buffer_info.usage = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT;
        buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

        VmaAllocationCreateInfo allocation_info{};
        allocation_info.usage = VMA_MEMORY_USAGE_AUTO;
        allocation_info.flags =
            VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT |
            VMA_ALLOCATION_CREATE_MAPPED_BIT;

        VmaAllocationInfo result_info{};

        if (vmaCreateBuffer(
                context.allocator,
                &buffer_info,
                &allocation_info,
                &model_uniform_buffer,
                &model_uniform_allocation,
                &result_info
            ) != VK_SUCCESS) {
            std::cerr << "Failed to create model uniform buffer\n";
            return false;
        }

        model_uniform_mapped_data = result_info.pMappedData;

        return true;
    }

    bool createSceneDescriptorPool() {
        VkDescriptorPoolSize pool_sizes[3]{};

        pool_sizes[0].type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        pool_sizes[0].descriptorCount = 1;

        pool_sizes[1].type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        pool_sizes[1].descriptorCount = 1;

        pool_sizes[2].type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
        pool_sizes[2].descriptorCount = 1;

        VkDescriptorPoolCreateInfo pool_info{};
        pool_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
        pool_info.poolSizeCount = 3;
        pool_info.pPoolSizes = pool_sizes;
        pool_info.maxSets = 1;

        if (vkCreateDescriptorPool(
                graphics::internal::context.device,
                &pool_info,
                nullptr,
                &scene_descriptor_pool
            ) != VK_SUCCESS) {
            std::cerr << "Failed to create scene descriptor pool\n";
            return false;
        }

        return true;
    }

    bool createSceneDescriptorSet() {
        VkDescriptorSetAllocateInfo alloc_info{};
        alloc_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
        alloc_info.descriptorPool = scene_descriptor_pool;
        alloc_info.descriptorSetCount = 1;
        alloc_info.pSetLayouts = &scene_descriptor_set_layout;

        if (vkAllocateDescriptorSets(
                graphics::internal::context.device,
                &alloc_info,
                &scene_descriptor_set
            ) != VK_SUCCESS) {
            std::cerr << "Failed to allocate scene descriptor set\n";
            return false;
        }

        // Binding 0: данные освещения
        VkDescriptorBufferInfo scene_buffer_info{};
        scene_buffer_info.buffer = scene_uniform_buffer;
        scene_buffer_info.offset = 0;
        scene_buffer_info.range = sizeof(SceneData);

        // Binding 1: текстура
        VkDescriptorImageInfo image_info{};
        image_info.sampler = cylinder_texture.sampler;
        image_info.imageView = cylinder_texture.image_view;
        image_info.imageLayout =
            VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

        // Binding 2: динамический буфер моделей
        VkDescriptorBufferInfo model_buffer_info{};
        model_buffer_info.buffer = model_uniform_buffer;
        model_buffer_info.offset = 0;
        model_buffer_info.range = sizeof(ModelData);

        VkWriteDescriptorSet writes[3]{};

        writes[0].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[0].dstSet = scene_descriptor_set;
        writes[0].dstBinding = 0;
        writes[0].descriptorCount = 1;
        writes[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        writes[0].pBufferInfo = &scene_buffer_info;

        writes[1].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[1].dstSet = scene_descriptor_set;
        writes[1].dstBinding = 1;
        writes[1].descriptorCount = 1;
        writes[1].descriptorType =
            VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        writes[1].pImageInfo = &image_info;

        writes[2].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[2].dstSet = scene_descriptor_set;
        writes[2].dstBinding = 2;
        writes[2].descriptorCount = 1;
        writes[2].descriptorType =
            VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
        writes[2].pBufferInfo = &model_buffer_info;

        vkUpdateDescriptorSets(
            graphics::internal::context.device,
            3,
            writes,
            0,
            nullptr
        );

        return true;
    }

    void updateSceneData() {
        SceneData scene{};

        scene.lightDirection = glm::vec4(
            glm::normalize(light_direction),
            0.0f
        );

        scene.lightColor = glm::vec4(light_color, 1.0f);

        scene.ambientColor = glm::vec4(
            ambient_color * ambient_intensity,
            1.0f
        );

        scene.materialColor = glm::vec4(material_color, 1.0f);

        scene.specularColor = glm::vec4(specular_color, 1.0f);

        scene.parameters = glm::vec4(shininess, 0.0f, 0.0f, 0.0f);

        scene.cameraPosition = glm::vec4(
            0.0f, 0.0f, 5.0f, 1.0f
        );

        std::memcpy(
            scene_uniform_mapped_data,
            &scene,
            sizeof(SceneData)
        );

        vmaFlushAllocation(
            graphics::internal::context.allocator,
            scene_uniform_allocation,
            0,
            sizeof(SceneData)
        );
    }
}

bool initialize() {
    const CylinderMesh cylinder =
        createCylinder(1.0f, 2.0f, 50);

    if (!graphics::internal::createMeshBuffers(
        cylinder.vertices.data(),
        sizeof(Vertex) * cylinder.vertices.size(),
        cylinder.indices.data(),
        static_cast<uint32_t>(cylinder.indices.size()),
        cylinder_buffers
    )) {
        std::cerr << "Failed to create cylinder buffers\n";
        return false;
    }

    TextureData texture = loadTexture("textures/texture.jpg");

    if (!graphics::internal::createTexture(
        texture.pixels.data(),
        static_cast<uint32_t>(texture.width),
        static_cast<uint32_t>(texture.height),
        cylinder_texture
    )) {
        throw std::runtime_error("Failed to create Vulkan texture");
    }

    std::cout << "Vulkan texture created" << std::endl;

    std::cout << "Texture loaded: "
            << texture.width << "x"
            << texture.height << std::endl;

    std::cout << "Cylinder uploaded to GPU\n";

    const auto vertex_code = readShaderFile("shaders/cylinder.vert.spv");
    const auto fragment_code = readShaderFile("shaders/cylinder.frag.spv");

    vertex_shader = createShaderModule(vertex_code);
    fragment_shader = createShaderModule(fragment_code);

    if (vertex_shader == VK_NULL_HANDLE ||
        fragment_shader == VK_NULL_HANDLE) {
        return false;
    }

    std::cout << "Shader modules created\n";

    if (!createSceneDescriptorSetLayout()) {
        return false;
    }

    if (!createSceneUniformBuffer()) {
        return false;
    }

    if (!createModelUniformBuffer()) {
        return false;
    }

    if (!createSceneDescriptorPool()) {
        return false;
    }

    if (!createSceneDescriptorSet()) {
        return false;
    }

    updateSceneData();

    if (!createCylinderPipelineLayout()) {
        return false;
    }

    std::cout << "Pipeline layout created\n";

    if (!createCylinderPipeline()) {
        return false;
    }

    std::cout << "Graphics pipeline created\n";

    return true;
}

void shutdown() {
    auto& context = graphics::internal::context;

    vkDeviceWaitIdle(context.device);

    graphics::internal::destroyMeshBuffers(cylinder_buffers);
    graphics::internal::destroyTexture(cylinder_texture);

    if (vertex_shader != VK_NULL_HANDLE) {
        vkDestroyShaderModule(context.device, vertex_shader, nullptr);
        vertex_shader = VK_NULL_HANDLE;
    }

    if (fragment_shader != VK_NULL_HANDLE) {
        vkDestroyShaderModule(context.device, fragment_shader, nullptr);
        fragment_shader = VK_NULL_HANDLE;
    }

    if (cylinder_pipeline != VK_NULL_HANDLE) {
        vkDestroyPipeline(
            context.device,
            cylinder_pipeline,
            nullptr
        );
        cylinder_pipeline = VK_NULL_HANDLE;
    }

    if (cylinder_pipeline_layout != VK_NULL_HANDLE) {
        vkDestroyPipelineLayout(
            context.device,
            cylinder_pipeline_layout,
            nullptr
        );
        cylinder_pipeline_layout = VK_NULL_HANDLE;
    }

    if (scene_descriptor_pool != VK_NULL_HANDLE) {
        vkDestroyDescriptorPool(
            context.device,
            scene_descriptor_pool,
            nullptr
        );
        scene_descriptor_pool = VK_NULL_HANDLE;
        scene_descriptor_set = VK_NULL_HANDLE;
    }

    if (scene_descriptor_set_layout != VK_NULL_HANDLE) {
        vkDestroyDescriptorSetLayout(
            context.device,
            scene_descriptor_set_layout,
            nullptr
        );
        scene_descriptor_set_layout = VK_NULL_HANDLE;
    }

    if (scene_uniform_buffer != VK_NULL_HANDLE) {
        vmaDestroyBuffer(
            context.allocator,
            scene_uniform_buffer,
            scene_uniform_allocation
        );

        scene_uniform_buffer = VK_NULL_HANDLE;
        scene_uniform_allocation = VK_NULL_HANDLE;
        scene_uniform_mapped_data = nullptr;
    }

    if (model_uniform_buffer != VK_NULL_HANDLE) {
        vmaDestroyBuffer(
            context.allocator,
            model_uniform_buffer,
            model_uniform_allocation
        );

        model_uniform_buffer = VK_NULL_HANDLE;
        model_uniform_allocation = VK_NULL_HANDLE;
        model_uniform_mapped_data = nullptr;
        model_uniform_stride = 0;
    }
}

void update([[maybe_unused]] double time) {
    ImGui::GetIO().FontGlobalScale = 1.25f;

    ImGui::Begin("Cylinder controls");

    ImGui::Text("Projection");

    ImGui::RadioButton(
        "Perspective",
        &projection_type,
        0
    );

    ImGui::SameLine();

    ImGui::RadioButton(
        "Orthographic",
        &projection_type,
        1
    );

    ImGui::Separator();

    ImGui::Text("Rotation");

    ImGui::SliderFloat(
        "X",
        &rotation_x,
        -180.0f,
        180.0f
    );

    ImGui::SliderFloat(
        "Y",
        &rotation_y,
        -180.0f,
        180.0f
    );

    ImGui::SliderFloat(
        "Z",
        &rotation_z,
        -180.0f,
        180.0f
    );

    ImGui::Separator();

    ImGui::Text("Transformation");

    ImGui::SliderFloat(
        "Scale",
        &scale,
        0.1f,
        2.5f
    );

    ImGui::SliderFloat3(
        "Position",
        &position.x,
        -2.5f,
        2.5f
    );

    if (ImGui::Button("Reset")) {
        rotation_x = 55.0f;
        rotation_y = 0.0f;
        rotation_z = 0.0f;
        scale = 1.0f;
        position = glm::vec3(0.0f);
    }

    ImGui::Separator();
    ImGui::Text("Camera");

    ImGui::DragFloat3(
        "Camera position",
        &camera_position.x,
        0.05f
    );

    ImGui::DragFloat3(
        "Camera target",
        &camera_target.x,
        0.05f
    );

    ImGui::Separator();
    ImGui::Text("Directional Light");

    ImGui::DragFloat3(
        "Light direction",
        &light_direction.x,
        0.05f
    );

    ImGui::ColorEdit3(
        "Light color",
        &light_color.x
    );

    ImGui::Separator();
    ImGui::Text("Material");

    ImGui::ColorEdit3(
        "Material color",
        &material_color.x
    );

    ImGui::ColorEdit3(
        "Specular color",
        &specular_color.x
    );

    ImGui::SliderFloat(
        "Shininess",
        &shininess,
        1.0f,
        128.0f
    );

    ImGui::Separator();
    ImGui::Text("Ambient Light");

    ImGui::ColorEdit3(
        "Ambient color",
        &ambient_color.x
    );

    ImGui::SliderFloat(
        "Ambient intensity",
        &ambient_intensity,
        0.0f,
        1.0f
    );

    ImGui::End();

    updateSceneData();
}

void render(const graphics::internal::FrameData& fd) {
    if (fd.command_buffer == VK_NULL_HANDLE ||
        fd.framebuffer == VK_NULL_HANDLE) {
        return;
    }

    if (vkResetCommandBuffer(fd.command_buffer, 0) != VK_SUCCESS) {
        std::cerr << "Failed to reset command buffer\n";
        return;
    }

    VkCommandBufferBeginInfo begin_info{};
    begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;

    if (vkBeginCommandBuffer(fd.command_buffer, &begin_info) != VK_SUCCESS) {
        std::cerr << "Failed to begin command buffer\n";
        return;
    }

    VkClearValue clear_values[2]{};
    clear_values[0].color = {{0.08f, 0.09f, 0.12f, 1.0f}};
    clear_values[1].depthStencil = {1.0f, 0};

    VkRenderPassBeginInfo render_pass_info{};
    render_pass_info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
    render_pass_info.renderPass = graphics::internal::context.render_pass;
    render_pass_info.framebuffer = fd.framebuffer;
    render_pass_info.renderArea.offset = {0, 0};
    render_pass_info.renderArea.extent =
        graphics::internal::context.swapchain_extent;
    render_pass_info.clearValueCount = 2;
    render_pass_info.pClearValues = clear_values;

    vkCmdBeginRenderPass(
        fd.command_buffer,
        &render_pass_info,
        VK_SUBPASS_CONTENTS_INLINE
    );

    auto extent = graphics::internal::context.swapchain_extent;

    VkViewport viewport{};
    viewport.x = 0.0f;
    viewport.y = 0.0f;
    viewport.width = static_cast<float>(extent.width);
    viewport.height = static_cast<float>(extent.height);
    viewport.minDepth = 0.0f;
    viewport.maxDepth = 1.0f;

    vkCmdSetViewport(fd.command_buffer, 0, 1, &viewport);

    VkRect2D scissor{};
    scissor.offset = {0, 0};
    scissor.extent = extent;

    vkCmdSetScissor(fd.command_buffer, 0, 1, &scissor);

    vkCmdBindPipeline(
        fd.command_buffer,
        VK_PIPELINE_BIND_POINT_GRAPHICS,
        cylinder_pipeline
    );

    VkDeviceSize offset = 0;
    
    vkCmdBindVertexBuffers(
        fd.command_buffer,
        0,
        1,
        &cylinder_buffers.vertex_buffer,
        &offset
    );

    vkCmdBindIndexBuffer(
        fd.command_buffer,
        cylinder_buffers.index_buffer,
        0,
        VK_INDEX_TYPE_UINT32
    );

    glm::mat4 model(1.0f);

    model = glm::translate(model, position);

    model = glm::rotate(
        model,
        glm::radians(rotation_z),
        glm::vec3(0.0f, 0.0f, 1.0f)
    );

    model = glm::rotate(
        model,
        glm::radians(rotation_y),
        glm::vec3(0.0f, 1.0f, 0.0f)
    );

    model = glm::rotate(
        model,
        glm::radians(rotation_x),
        glm::vec3(1.0f, 0.0f, 0.0f)
    );

    model = glm::scale(
        model,
        glm::vec3(scale)
    );

    glm::mat4 view = glm::lookAt(
        camera_position,
        camera_target,
        glm::vec3(0.0f, 1.0f, 0.0f)
    );

    float aspect = static_cast<float>(
        graphics::internal::context.swapchain_extent.width
    ) / static_cast<float>(
        graphics::internal::context.swapchain_extent.height
    );

    static float previous_aspect = 0.0f;

    glm::mat4 projection(1.0f);

    if (projection_type == 0) {
        projection = glm::perspectiveRH_ZO(
            glm::radians(45.0f),
            aspect,
            0.1f,
            100.0f
        );
    }
    else {
        float half_height = 1.8f;
        float half_width = half_height * aspect;

        projection = glm::orthoRH_ZO(
            -half_width, half_width,
            -half_height, half_height,
            0.1f, 100.0f
        );
    }

    projection[1][1] *= -1.0f;

    // Данные текущей модели
    ModelData model_data{};
    model_data.mvp = projection * view * model;
    model_data.model = model;

    // Записываем данные в динамический uniform buffer.
    // Нулевой offset соответствует первой модели.
    const VkDeviceSize model_offset = 0;

    std::memcpy(
        static_cast<char*>(model_uniform_mapped_data) + model_offset,
        &model_data,
        sizeof(ModelData)
    );

    vmaFlushAllocation(
        graphics::internal::context.allocator,
        model_uniform_allocation,
        model_offset,
        sizeof(ModelData)
    );

    // Dynamic offset должен быть кратен выравниванию.
    const uint32_t dynamic_offset =
        static_cast<uint32_t>(model_offset);

    vkCmdBindDescriptorSets(
        fd.command_buffer,
        VK_PIPELINE_BIND_POINT_GRAPHICS,
        cylinder_pipeline_layout,
        0,
        1,
        &scene_descriptor_set,
        1,
        &dynamic_offset
    );

    vkCmdDrawIndexed(
        fd.command_buffer,
        cylinder_buffers.index_count,
        1,
        0,
        0,
        0
    );

    vkCmdEndRenderPass(fd.command_buffer);

    if (vkEndCommandBuffer(fd.command_buffer) != VK_SUCCESS) {
        std::cerr << "Failed to end command buffer\n";
    }
}
}