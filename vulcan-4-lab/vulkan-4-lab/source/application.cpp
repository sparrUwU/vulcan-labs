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
        glm::mat4 lightMvp;
        glm::mat4 model;

        glm::vec4 materialColor;
        glm::vec4 materialParams;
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
    graphics::internal::MeshBuffers floor_buffers;
    graphics::internal::Texture cylinder_texture;

    struct ShadowMap {
        VkImage image = VK_NULL_HANDLE;
        VmaAllocation allocation = VK_NULL_HANDLE;
        VkImageView image_view = VK_NULL_HANDLE;
        VkSampler sampler = VK_NULL_HANDLE;
        VkFormat format = VK_FORMAT_UNDEFINED;
    };

    ShadowMap shadow_map;
    bool shadow_map_initialized = false;

    constexpr uint32_t SHADOW_MAP_SIZE = 2048;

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
    VkPipeline shadow_pipeline = VK_NULL_HANDLE;
    VkShaderModule shadow_vertex_shader = VK_NULL_HANDLE;
    VkDeviceSize model_uniform_stride = 0;

    constexpr uint32_t MAX_MODELS = 100;
    VkDescriptorPool scene_descriptor_pool = VK_NULL_HANDLE;
    VkDescriptorSet scene_descriptor_set = VK_NULL_HANDLE;

    void* scene_uniform_mapped_data = nullptr;

    float rotation_x = 55.0f;
    float rotation_y = 0.0f;
    float rotation_z = 0.0f;

    float scale = 1.0f;
    glm::vec3 position(0.0f, 0.7f, 0.0f);
    glm::vec3 camera_position(5.0f, 2.0f, 5.0f);
    glm::vec3 camera_target(0.0f, 0.0f, 0.0f);
    glm::vec3 light_direction(-1.0f, 1.0f, 0.3f);
    glm::vec3 light_color(1.0f, 1.0f, 1.0f);
    glm::vec3 material_color(0.3f, 0.55f, 0.85f);
    glm::vec3 specular_color(0.5f, 0.5f, 0.5f);
    glm::vec3 ambient_color(0.15f, 0.15f, 0.15f);
    float ambient_intensity = 1.0f;
    float shininess = 32.0f;
    int projection_type = 0;
    float shadow_ortho_size = 6.0f;
    float shadow_depth_bias = 1.25f;


    bool createSceneDescriptorSetLayout() {
        VkDescriptorSetLayoutBinding bindings[4]{};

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

        // Binding 3: карта теней
        bindings[3].binding = 3;
        bindings[3].descriptorType =
            VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        bindings[3].descriptorCount = 1;
        bindings[3].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;

        VkDescriptorSetLayoutCreateInfo layout_info{};
        layout_info.sType =
            VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
        layout_info.bindingCount = 4;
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

    bool createShadowPipeline() {
        VkPipelineShaderStageCreateInfo shader_stage{};
        shader_stage.sType =
            VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        shader_stage.stage = VK_SHADER_STAGE_VERTEX_BIT;
        shader_stage.module = shadow_vertex_shader;
        shader_stage.pName = "main";

        VkPipelineVertexInputStateCreateInfo vertex_input{};
        VkVertexInputBindingDescription binding{};
        VkVertexInputAttributeDescription attributes[3]{};

        getVertexInputInfo(vertex_input, binding, attributes);

        VkPipelineInputAssemblyStateCreateInfo input_assembly{};
        getInputAssemblyInfo(input_assembly);

        VkPipelineViewportStateCreateInfo viewport_state{};
        viewport_state.sType =
            VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
        viewport_state.viewportCount = 1;
        viewport_state.scissorCount = 1;

        VkPipelineRasterizationStateCreateInfo rasterization{};
        getRasterizationInfo(rasterization);
        rasterization.depthBiasEnable = VK_TRUE;

        VkPipelineMultisampleStateCreateInfo multisampling{};
        getMultisampleInfo(multisampling);

        VkPipelineDepthStencilStateCreateInfo depth_stencil{};
        getDepthStencilInfo(depth_stencil);

        VkPipelineColorBlendStateCreateInfo color_blending{};
        color_blending.sType =
            VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
        color_blending.attachmentCount = 0;
        color_blending.pAttachments = nullptr;

        VkDynamicState dynamic_states[] = {
            VK_DYNAMIC_STATE_VIEWPORT,
            VK_DYNAMIC_STATE_SCISSOR,
            VK_DYNAMIC_STATE_DEPTH_BIAS
        };

        VkPipelineDynamicStateCreateInfo dynamic_state{};
        dynamic_state.sType =
            VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
        dynamic_state.dynamicStateCount = 3;
        dynamic_state.pDynamicStates = dynamic_states;

        VkPipelineRenderingCreateInfo rendering_info{};
        rendering_info.sType =
            VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
        rendering_info.depthAttachmentFormat = shadow_map.format;
        rendering_info.stencilAttachmentFormat = VK_FORMAT_UNDEFINED;
        rendering_info.colorAttachmentCount = 0;
        rendering_info.pColorAttachmentFormats = nullptr;

        VkGraphicsPipelineCreateInfo pipeline_info{};
        pipeline_info.sType =
            VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
        pipeline_info.pNext = &rendering_info;

        pipeline_info.stageCount = 1;
        pipeline_info.pStages = &shader_stage;

        pipeline_info.pVertexInputState = &vertex_input;
        pipeline_info.pInputAssemblyState = &input_assembly;
        pipeline_info.pViewportState = &viewport_state;
        pipeline_info.pRasterizationState = &rasterization;
        pipeline_info.pMultisampleState = &multisampling;
        pipeline_info.pDepthStencilState = &depth_stencil;
        pipeline_info.pColorBlendState = &color_blending;
        pipeline_info.pDynamicState = &dynamic_state;

        pipeline_info.layout = cylinder_pipeline_layout;
        pipeline_info.renderPass = VK_NULL_HANDLE;
        pipeline_info.subpass = 0;

        if (vkCreateGraphicsPipelines(
            graphics::internal::context.device,
            VK_NULL_HANDLE,
            1,
            &pipeline_info,
            nullptr,
            &shadow_pipeline
        ) != VK_SUCCESS) {
            std::cerr << "Failed to create shadow pipeline\n";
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

    bool createShadowMap() {
        auto& context = graphics::internal::context;

        // Выбираем формат, поддерживающий запись и чтение глубины
        const VkFormat candidates[] = {
            VK_FORMAT_D32_SFLOAT,
            VK_FORMAT_D24_UNORM_S8_UINT,
            VK_FORMAT_D16_UNORM
        };

        for (VkFormat format : candidates) {
            VkFormatProperties properties{};

            vkGetPhysicalDeviceFormatProperties(
                context.physical_device,
                format,
                &properties
            );

            const VkFormatFeatureFlags required =
                VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT |
                VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT;

            if ((properties.optimalTilingFeatures & required) == required) {
                shadow_map.format = format;
                break;
            }
        }

        if (shadow_map.format == VK_FORMAT_UNDEFINED) {
            std::cerr << "No suitable shadow map format found\n";
            return false;
        }

        // Создаём изображение глубины
        VkImageCreateInfo image_info{};
        image_info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        image_info.imageType = VK_IMAGE_TYPE_2D;
        image_info.format = shadow_map.format;
        image_info.extent = {
            SHADOW_MAP_SIZE,
            SHADOW_MAP_SIZE,
            1
        };
        image_info.mipLevels = 1;
        image_info.arrayLayers = 1;
        image_info.samples = VK_SAMPLE_COUNT_1_BIT;
        image_info.tiling = VK_IMAGE_TILING_OPTIMAL;
        image_info.usage =
            VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT |
            VK_IMAGE_USAGE_SAMPLED_BIT;
        image_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        image_info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;

        VmaAllocationCreateInfo allocation_info{};
        allocation_info.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;

        if (vmaCreateImage(
            context.allocator,
            &image_info,
            &allocation_info,
            &shadow_map.image,
            &shadow_map.allocation,
            nullptr
        ) != VK_SUCCESS) {
            std::cerr << "Failed to create shadow map image\n";
            return false;
        }

        // Создаём Image View
        VkImageViewCreateInfo view_info{};
        view_info.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        view_info.image = shadow_map.image;
        view_info.viewType = VK_IMAGE_VIEW_TYPE_2D;
        view_info.format = shadow_map.format;

        view_info.subresourceRange.aspectMask =
            VK_IMAGE_ASPECT_DEPTH_BIT;

        view_info.subresourceRange.baseMipLevel = 0;
        view_info.subresourceRange.levelCount = 1;
        view_info.subresourceRange.baseArrayLayer = 0;
        view_info.subresourceRange.layerCount = 1;

        if (vkCreateImageView(
            context.device,
            &view_info,
            nullptr,
            &shadow_map.image_view
        ) != VK_SUCCESS) {
            std::cerr << "Failed to create shadow map image view\n";
            return false;
        }

        // Создаём sampler с сравнением глубины
        VkSamplerCreateInfo sampler_info{};
        sampler_info.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;

        sampler_info.magFilter = VK_FILTER_LINEAR;
        sampler_info.minFilter = VK_FILTER_LINEAR;
        sampler_info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;

        sampler_info.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
        sampler_info.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
        sampler_info.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;

        sampler_info.borderColor = VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE;

        sampler_info.anisotropyEnable = VK_FALSE;
        sampler_info.compareEnable = VK_TRUE;
        sampler_info.compareOp = VK_COMPARE_OP_LESS;

        sampler_info.minLod = 0.0f;
        sampler_info.maxLod = 0.0f;

        if (vkCreateSampler(
            context.device,
            &sampler_info,
            nullptr,
            &shadow_map.sampler
        ) != VK_SUCCESS) {
            std::cerr << "Failed to create shadow map sampler\n";
            return false;
        }

        std::cout << "Shadow map created: "
                << SHADOW_MAP_SIZE << "x"
                << SHADOW_MAP_SIZE << '\n';

        return true;
    }

    bool createSceneDescriptorPool() {
        VkDescriptorPoolSize pool_sizes[3]{};

        pool_sizes[0].type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        pool_sizes[0].descriptorCount = 1;

        pool_sizes[1].type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        // Одна обычная текстура + одна shadow map
        pool_sizes[1].descriptorCount = 2;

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

        // Binding 1: обычная текстура
        VkDescriptorImageInfo texture_image_info{};
        texture_image_info.sampler = cylinder_texture.sampler;
        texture_image_info.imageView = cylinder_texture.image_view;
        texture_image_info.imageLayout =
            VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

        // Binding 2: динамический буфер моделей
        VkDescriptorBufferInfo model_buffer_info{};
        model_buffer_info.buffer = model_uniform_buffer;
        model_buffer_info.offset = 0;
        model_buffer_info.range = sizeof(ModelData);

        // Binding 3: карта теней
        VkDescriptorImageInfo shadow_image_info{};
        shadow_image_info.sampler = shadow_map.sampler;
        shadow_image_info.imageView = shadow_map.image_view;
        shadow_image_info.imageLayout =
            VK_IMAGE_LAYOUT_DEPTH_READ_ONLY_OPTIMAL;

        VkWriteDescriptorSet writes[4]{};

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
        writes[1].pImageInfo = &texture_image_info;

        writes[2].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[2].dstSet = scene_descriptor_set;
        writes[2].dstBinding = 2;
        writes[2].descriptorCount = 1;
        writes[2].descriptorType =
            VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
        writes[2].pBufferInfo = &model_buffer_info;

        writes[3].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[3].dstSet = scene_descriptor_set;
        writes[3].dstBinding = 3;
        writes[3].descriptorCount = 1;
        writes[3].descriptorType =
            VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        writes[3].pImageInfo = &shadow_image_info;

        vkUpdateDescriptorSets(
            graphics::internal::context.device,
            4,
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

        scene.cameraPosition = glm::vec4(camera_position, 1.0f);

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

    bool createFloor() {
        const std::vector<Vertex> vertices = {
            {{-10.0f, -1.0f, -10.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f}},
            {{ 10.0f, -1.0f, -10.0f}, {0.0f, 1.0f, 0.0f}, {5.0f, 0.0f}},
            {{ 10.0f, -1.0f,  10.0f}, {0.0f, 1.0f, 0.0f}, {5.0f, 5.0f}},
            {{-10.0f, -1.0f,  10.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 5.0f}}
        };

        const std::vector<uint32_t> indices = {
            0, 2, 1,
            0, 3, 2
        };

        return graphics::internal::createMeshBuffers(
            vertices.data(),
            sizeof(Vertex) * vertices.size(),
            indices.data(),
            static_cast<uint32_t>(indices.size()),
            floor_buffers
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

    if (!createFloor()) {
        std::cerr << "Failed to create floor buffers\n";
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

    if (!createShadowMap()) {
        return false;
    }

    std::cout << "Texture loaded: "
            << texture.width << "x"
            << texture.height << std::endl;

    std::cout << "Cylinder uploaded to GPU\n";

    const auto vertex_code = readShaderFile("shaders/cylinder.vert.spv");
    const auto fragment_code = readShaderFile("shaders/cylinder.frag.spv");

    vertex_shader = createShaderModule(vertex_code);
    fragment_shader = createShaderModule(fragment_code);

    const auto shadow_vertex_code =
        readShaderFile("shaders/shadow.vert.spv");

    shadow_vertex_shader = createShaderModule(shadow_vertex_code);

    if (shadow_vertex_shader == VK_NULL_HANDLE) {
        return false;
    }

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

    if (!createShadowPipeline()) {
        return false;
    }

    std::cout << "Shadow pipeline created\n";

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
    graphics::internal::destroyMeshBuffers(floor_buffers);
    graphics::internal::destroyTexture(cylinder_texture);

    if (shadow_map.sampler != VK_NULL_HANDLE) {
        vkDestroySampler(context.device, shadow_map.sampler, nullptr);
    }

    if (shadow_map.image_view != VK_NULL_HANDLE) {
        vkDestroyImageView(context.device, shadow_map.image_view, nullptr);
    }

    if (shadow_map.image != VK_NULL_HANDLE) {
        vmaDestroyImage(
            context.allocator,
            shadow_map.image,
            shadow_map.allocation
        );
    }

    shadow_map = {};

    if (vertex_shader != VK_NULL_HANDLE) {
        vkDestroyShaderModule(context.device, vertex_shader, nullptr);
        vertex_shader = VK_NULL_HANDLE;
    }

    if (fragment_shader != VK_NULL_HANDLE) {
        vkDestroyShaderModule(context.device, fragment_shader, nullptr);
        fragment_shader = VK_NULL_HANDLE;
    }

    if (shadow_pipeline != VK_NULL_HANDLE) {
        vkDestroyPipeline(context.device, shadow_pipeline, nullptr);
        shadow_pipeline = VK_NULL_HANDLE;
    }

    if (shadow_vertex_shader != VK_NULL_HANDLE) {
        vkDestroyShaderModule(
            context.device,
            shadow_vertex_shader,
            nullptr
        );
        shadow_vertex_shader = VK_NULL_HANDLE;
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
        position = glm::vec3(0.0f, 0.7f, 0.0f);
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

    ImGui::Separator();
    ImGui::Text("Shadows");

    ImGui::SliderFloat(
        "Shadow area",
        &shadow_ortho_size,
        2.0f,
        15.0f
    );

    ImGui::SliderFloat(
        "Depth bias",
        &shadow_depth_bias,
        0.0f,
        15.0f
    );

    ImGui::End();

    updateSceneData();
}

void render(const graphics::internal::FrameData& fd) {
    if (fd.command_buffer == VK_NULL_HANDLE ||
        fd.framebuffer == VK_NULL_HANDLE) {
        return;
    }

    auto& context = graphics::internal::context;
    VkCommandBuffer command_buffer = fd.command_buffer;

    if (vkResetCommandBuffer(command_buffer, 0) != VK_SUCCESS) {
        std::cerr << "Failed to reset command buffer\n";
        return;
    }

    VkCommandBufferBeginInfo begin_info{};
    begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;

    if (vkBeginCommandBuffer(command_buffer, &begin_info) != VK_SUCCESS) {
        std::cerr << "Failed to begin command buffer\n";
        return;
    }

    glm::mat4 cylinder_model(1.0f);

    cylinder_model = glm::translate(cylinder_model, position);

    cylinder_model = glm::rotate(
        cylinder_model,
        glm::radians(rotation_z),
        glm::vec3(0.0f, 0.0f, 1.0f)
    );

    cylinder_model = glm::rotate(
        cylinder_model,
        glm::radians(rotation_y),
        glm::vec3(0.0f, 1.0f, 0.0f)
    );

    cylinder_model = glm::rotate(
        cylinder_model,
        glm::radians(rotation_x),
        glm::vec3(1.0f, 0.0f, 0.0f)
    );

    cylinder_model = glm::scale(
        cylinder_model,
        glm::vec3(scale)
    );

    glm::mat4 view = glm::lookAt(
        camera_position,
        camera_target,
        glm::vec3(0.0f, 1.0f, 0.0f)
    );

    float aspect = static_cast<float>(context.swapchain_extent.width) /
                   static_cast<float>(context.swapchain_extent.height);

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
            -half_width,
            half_width,
            -half_height,
            half_height,
            0.1f,
            100.0f
        );
    }

    projection[1][1] *= -1.0f;

    glm::vec3 normalized_light =
        glm::normalize(light_direction);

    // Центр области, которую освещает направленный свет.
    glm::vec3 light_target(0.0f, 1.0f, 0.0f);

    glm::vec3 light_position =
        light_target + normalized_light * 20.0f;

    glm::mat4 light_view = glm::lookAt(
        light_position,
        light_target,
        glm::vec3(0.0f, 1.0f, 0.0f)
    );

    glm::mat4 light_projection = glm::orthoRH_ZO(
        -shadow_ortho_size,
        shadow_ortho_size,
        -shadow_ortho_size,
        shadow_ortho_size,
        0.1f,
        50.0f
    );

    light_projection[1][1] *= -1.0f;

    glm::mat4 light_view_projection =
        light_projection * light_view;

    auto writeModelData = [&](uint32_t index,
                              const glm::mat4& model) -> uint32_t {
        ModelData data{};

        data.mvp = projection * view * model;
        data.lightMvp = light_view_projection * model;
        data.model = model;

        if (index == 0) {
            data.materialColor = glm::vec4(1.0f);
            data.materialParams = glm::vec4(1.0f, 0.0f, 0.0f, 0.0f);
        }
        else {
            data.materialColor = glm::vec4(0.7f, 0.7f, 0.7f, 1.0f);
            data.materialParams = glm::vec4(0.0f);
        }

        VkDeviceSize model_offset =
            model_uniform_stride * index;

        std::memcpy(
            static_cast<char*>(model_uniform_mapped_data) +
                model_offset,
            &data,
            sizeof(ModelData)
        );

        vmaFlushAllocation(
            context.allocator,
            model_uniform_allocation,
            model_offset,
            sizeof(ModelData)
        );

        return static_cast<uint32_t>(model_offset);
    };

    // Индекс 0 — цилиндр.
    const uint32_t cylinder_dynamic_offset =
        writeModelData(0, cylinder_model);

    // Индекс 1 — пол.
    const glm::mat4 floor_model(1.0f);

    const uint32_t floor_dynamic_offset =
        writeModelData(1, floor_model);

    VkImageMemoryBarrier to_depth_attachment{};
    to_depth_attachment.sType =
        VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;

    to_depth_attachment.srcAccessMask =
        shadow_map_initialized
            ? VK_ACCESS_SHADER_READ_BIT
            : 0;

    to_depth_attachment.dstAccessMask =
        VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;

    to_depth_attachment.oldLayout =
        shadow_map_initialized
            ? VK_IMAGE_LAYOUT_DEPTH_READ_ONLY_OPTIMAL
            : VK_IMAGE_LAYOUT_UNDEFINED;

    to_depth_attachment.newLayout =
        VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;

    to_depth_attachment.srcQueueFamilyIndex =
        VK_QUEUE_FAMILY_IGNORED;

    to_depth_attachment.dstQueueFamilyIndex =
        VK_QUEUE_FAMILY_IGNORED;

    to_depth_attachment.image = shadow_map.image;

    to_depth_attachment.subresourceRange.aspectMask =
        VK_IMAGE_ASPECT_DEPTH_BIT;

    to_depth_attachment.subresourceRange.baseMipLevel = 0;
    to_depth_attachment.subresourceRange.levelCount = 1;
    to_depth_attachment.subresourceRange.baseArrayLayer = 0;
    to_depth_attachment.subresourceRange.layerCount = 1;

    vkCmdPipelineBarrier(
        command_buffer,
        shadow_map_initialized
            ? VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT
            : VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
        VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
            VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
        0,
        0, nullptr,
        0, nullptr,
        1, &to_depth_attachment
    );

    VkRenderingAttachmentInfo shadow_depth_attachment{};
    shadow_depth_attachment.sType =
        VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;

    shadow_depth_attachment.imageView = shadow_map.image_view;
    shadow_depth_attachment.imageLayout =
        VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;

    shadow_depth_attachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    shadow_depth_attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;

    shadow_depth_attachment.clearValue.depthStencil = {
        1.0f, 0
    };

    VkRenderingInfo shadow_rendering_info{};
    shadow_rendering_info.sType =
        VK_STRUCTURE_TYPE_RENDERING_INFO;

    shadow_rendering_info.renderArea.offset = {0, 0};
    shadow_rendering_info.renderArea.extent = {
        SHADOW_MAP_SIZE,
        SHADOW_MAP_SIZE
    };

    shadow_rendering_info.layerCount = 1;
    shadow_rendering_info.colorAttachmentCount = 0;
    shadow_rendering_info.pColorAttachments = nullptr;
    shadow_rendering_info.pDepthAttachment =
        &shadow_depth_attachment;

    vkCmdBeginRendering(
        command_buffer,
        &shadow_rendering_info
    );

    VkViewport shadow_viewport{};
    shadow_viewport.x = 0.0f;
    shadow_viewport.y = 0.0f;
    shadow_viewport.width =
        static_cast<float>(SHADOW_MAP_SIZE);
    shadow_viewport.height =
        static_cast<float>(SHADOW_MAP_SIZE);
    shadow_viewport.minDepth = 0.0f;
    shadow_viewport.maxDepth = 1.0f;

    vkCmdSetViewport(
        command_buffer,
        0,
        1,
        &shadow_viewport
    );

    VkRect2D shadow_scissor{};
    shadow_scissor.offset = {0, 0};
    shadow_scissor.extent = {
        SHADOW_MAP_SIZE,
        SHADOW_MAP_SIZE
    };

    vkCmdSetScissor(
        command_buffer,
        0,
        1,
        &shadow_scissor
    );

    vkCmdBindPipeline(
        command_buffer,
        VK_PIPELINE_BIND_POINT_GRAPHICS,
        shadow_pipeline
    );
        
    vkCmdSetDepthBias(
        command_buffer,
        0.0f,
        0.0f,
        shadow_depth_bias
    );

    VkDeviceSize vertex_offset = 0;

    // Рисуем цилиндр с точки зрения света.
    vkCmdBindVertexBuffers(
        command_buffer,
        0,
        1,
        &cylinder_buffers.vertex_buffer,
        &vertex_offset
    );

    vkCmdBindIndexBuffer(
        command_buffer,
        cylinder_buffers.index_buffer,
        0,
        VK_INDEX_TYPE_UINT32
    );

    vkCmdBindDescriptorSets(
        command_buffer,
        VK_PIPELINE_BIND_POINT_GRAPHICS,
        cylinder_pipeline_layout,
        0,
        1,
        &scene_descriptor_set,
        1,
        &cylinder_dynamic_offset
    );

    vkCmdDrawIndexed(
        command_buffer,
        cylinder_buffers.index_count,
        1,
        0,
        0,
        0
    );

    vkCmdBindVertexBuffers(
        command_buffer,
        0,
        1,
        &floor_buffers.vertex_buffer,
        &vertex_offset
    );

    vkCmdBindIndexBuffer(
        command_buffer,
        floor_buffers.index_buffer,
        0,
        VK_INDEX_TYPE_UINT32
    );

    vkCmdBindDescriptorSets(
        command_buffer,
        VK_PIPELINE_BIND_POINT_GRAPHICS,
        cylinder_pipeline_layout,
        0,
        1,
        &scene_descriptor_set,
        1,
        &floor_dynamic_offset
    );

    vkCmdDrawIndexed(
        command_buffer,
        floor_buffers.index_count,
        1,
        0,
        0,
        0
    );

    vkCmdEndRendering(command_buffer);

    VkImageMemoryBarrier to_shader_read{};
    to_shader_read.sType =
        VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;

    to_shader_read.srcAccessMask =
        VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;

    to_shader_read.dstAccessMask =
        VK_ACCESS_SHADER_READ_BIT;

    to_shader_read.oldLayout =
        VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;

    to_shader_read.newLayout =
        VK_IMAGE_LAYOUT_DEPTH_READ_ONLY_OPTIMAL;

    to_shader_read.srcQueueFamilyIndex =
        VK_QUEUE_FAMILY_IGNORED;

    to_shader_read.dstQueueFamilyIndex =
        VK_QUEUE_FAMILY_IGNORED;

    to_shader_read.image = shadow_map.image;

    to_shader_read.subresourceRange.aspectMask =
        VK_IMAGE_ASPECT_DEPTH_BIT;

    to_shader_read.subresourceRange.baseMipLevel = 0;
    to_shader_read.subresourceRange.levelCount = 1;
    to_shader_read.subresourceRange.baseArrayLayer = 0;
    to_shader_read.subresourceRange.layerCount = 1;

    vkCmdPipelineBarrier(
        command_buffer,
        VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
            VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
        VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
        0,
        0, nullptr,
        0, nullptr,
        1, &to_shader_read
    );

    shadow_map_initialized = true;

    VkClearValue clear_values[2]{};
    clear_values[0].color = {{0.08f, 0.09f, 0.12f, 1.0f}};
    clear_values[1].depthStencil = {1.0f, 0};

    VkRenderPassBeginInfo render_pass_info{};
    render_pass_info.sType =
        VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;

    render_pass_info.renderPass = context.render_pass;
    render_pass_info.framebuffer = fd.framebuffer;
    render_pass_info.renderArea.offset = {0, 0};
    render_pass_info.renderArea.extent = context.swapchain_extent;
    render_pass_info.clearValueCount = 2;
    render_pass_info.pClearValues = clear_values;

    vkCmdBeginRenderPass(
        command_buffer,
        &render_pass_info,
        VK_SUBPASS_CONTENTS_INLINE
    );

    VkViewport viewport{};
    viewport.x = 0.0f;
    viewport.y = 0.0f;
    viewport.width =
        static_cast<float>(context.swapchain_extent.width);
    viewport.height =
        static_cast<float>(context.swapchain_extent.height);
    viewport.minDepth = 0.0f;
    viewport.maxDepth = 1.0f;

    vkCmdSetViewport(command_buffer, 0, 1, &viewport);

    VkRect2D scissor{};
    scissor.offset = {0, 0};
    scissor.extent = context.swapchain_extent;

    vkCmdSetScissor(command_buffer, 0, 1, &scissor);

    vkCmdBindPipeline(
        command_buffer,
        VK_PIPELINE_BIND_POINT_GRAPHICS,
        cylinder_pipeline
    );

    // Основная отрисовка цилиндра.
    vkCmdBindVertexBuffers(
        command_buffer,
        0,
        1,
        &cylinder_buffers.vertex_buffer,
        &vertex_offset
    );

    vkCmdBindIndexBuffer(
        command_buffer,
        cylinder_buffers.index_buffer,
        0,
        VK_INDEX_TYPE_UINT32
    );

    vkCmdBindDescriptorSets(
        command_buffer,
        VK_PIPELINE_BIND_POINT_GRAPHICS,
        cylinder_pipeline_layout,
        0,
        1,
        &scene_descriptor_set,
        1,
        &cylinder_dynamic_offset
    );

    vkCmdDrawIndexed(
        command_buffer,
        cylinder_buffers.index_count,
        1,
        0,
        0,
        0
    );

    // Основная отрисовка пола.
    vkCmdBindVertexBuffers(
        command_buffer,
        0,
        1,
        &floor_buffers.vertex_buffer,
        &vertex_offset
    );

    vkCmdBindIndexBuffer(
        command_buffer,
        floor_buffers.index_buffer,
        0,
        VK_INDEX_TYPE_UINT32
    );

    vkCmdBindDescriptorSets(
        command_buffer,
        VK_PIPELINE_BIND_POINT_GRAPHICS,
        cylinder_pipeline_layout,
        0,
        1,
        &scene_descriptor_set,
        1,
        &floor_dynamic_offset
    );

    vkCmdDrawIndexed(
        command_buffer,
        floor_buffers.index_count,
        1,
        0,
        0,
        0
    );

    vkCmdEndRenderPass(command_buffer);

    if (vkEndCommandBuffer(command_buffer) != VK_SUCCESS) {
        std::cerr << "Failed to end command buffer\n";
    }
}
}