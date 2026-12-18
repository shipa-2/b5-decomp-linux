#include "VulkanBackend.h"
#include "D3D9ShaderCompiler.h"
#include "FixedFunctionShaders.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>
#include <vulkan/vulkan.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <unordered_map>
#include <vector>

namespace VulkanBackend
{
    namespace
    {
        struct ReflectedResource
        {
            uint32_t set = 0;
            uint32_t binding = 0;
            VkDescriptorType type = VK_DESCRIPTOR_TYPE_MAX_ENUM;
            uint32_t imageDim = 1;
        };

        struct ShaderReflection
        {
            std::vector<ReflectedResource> resources;
            uint32_t inputLocations = 0;
        };

        struct PipelineKey
        {
            const void* vs = nullptr;
            const void* ps = nullptr;
            uint64_t vsHash = 0;
            uint64_t psHash = 0;
            VkRenderPass renderPass = VK_NULL_HANDLE;
            uint32_t stride = 0;
            uint32_t topology = 0;
            uint64_t attributesHash = 0;
            uint64_t statesHash = 0;

            bool operator==(const PipelineKey& other) const
            {
                return vs == other.vs && ps == other.ps && vsHash == other.vsHash && psHash == other.psHash &&
                    renderPass == other.renderPass && stride == other.stride &&
                    topology == other.topology && attributesHash == other.attributesHash &&
                    statesHash == other.statesHash;
            }
        };

        struct PipelineKeyHash
        {
            size_t operator()(const PipelineKey& key) const
            {
                size_t hash = reinterpret_cast<size_t>(key.vs);
                hash ^= reinterpret_cast<size_t>(key.ps) + 0x9e3779b9 + (hash << 6) + (hash >> 2);
                hash ^= key.vsHash + 0x9e3779b9 + (hash << 6) + (hash >> 2);
                hash ^= key.psHash + 0x9e3779b9 + (hash << 6) + (hash >> 2);
                hash ^= reinterpret_cast<size_t>(key.renderPass) + 0x9e3779b9 + (hash << 6) + (hash >> 2);
                hash ^= key.stride + 0x9e3779b9 + (hash << 6) + (hash >> 2);
                hash ^= key.topology + 0x9e3779b9 + (hash << 6) + (hash >> 2);
                hash ^= key.attributesHash + 0x9e3779b9 + (hash << 6) + (hash >> 2);
                hash ^= key.statesHash + 0x9e3779b9 + (hash << 6) + (hash >> 2);
                return hash;
            }
        };

        struct PipelineEntry
        {
            VkPipelineLayout layout = VK_NULL_HANDLE;
            VkShaderModule vertexModule = VK_NULL_HANDLE;
            VkShaderModule pixelModule = VK_NULL_HANDLE;
            VkDescriptorSetLayout layouts[2] = {};
            VkPipeline pipeline = VK_NULL_HANDLE;
            uint32_t setMask = 0;
            uint32_t dynamicUniforms[2] = {};
            bool fixedFunction = false;
            std::vector<ReflectedResource> layoutResources;
        };

        struct HostBufferChunk
        {
            VkBuffer buffer = VK_NULL_HANDLE;
            VkDeviceMemory memory = VK_NULL_HANDLE;
            void* mapping = nullptr;
            VkDeviceSize capacity = 0;
            VkDeviceSize used = 0;
        };

        struct GpuTexture
        {
            VkImage image = VK_NULL_HANDLE;
            VkDeviceMemory memory = VK_NULL_HANDLE;
            VkImageView view = VK_NULL_HANDLE;
            VkRenderPass clearPass = VK_NULL_HANDLE;
            VkRenderPass loadPass = VK_NULL_HANDLE;
            VkFramebuffer framebuffer = VK_NULL_HANDLE;
            uint64_t revision = 0;
            uint32_t width = 0;
            uint32_t height = 0;
            VkFormat format = VK_FORMAT_UNDEFINED;
            bool renderTarget = false;
        };

        struct DrawDiagnostics
        {
            uint32_t clears = 0;
            uint32_t drawAttempts = 0;
            uint32_t drawRecorded = 0;
            uint32_t presentFrames = 0;
            uint32_t pipelineFailures = 0;
        };
        DrawDiagnostics gDiag;

        VkInstance gInstance = VK_NULL_HANDLE;
        VkPhysicalDevice gPhysicalDevice = VK_NULL_HANDLE;
        VkDevice gDevice = VK_NULL_HANDLE;
        VkSurfaceKHR gSurface = VK_NULL_HANDLE;
        VkSwapchainKHR gSwapchain = VK_NULL_HANDLE;
        VkQueue gQueue = VK_NULL_HANDLE;
        VkCommandPool gCommandPool = VK_NULL_HANDLE;
        VkCommandBuffer gCommandBuffer = VK_NULL_HANDLE;
        VkFence gFence = VK_NULL_HANDLE;
        VkSemaphore gSemaphore = VK_NULL_HANDLE;
        std::vector<VkImage> gImages;
        std::vector<VkImageView> gImageViews;
        std::vector<VkFramebuffer> gFramebuffers;
        VkRenderPass gRenderPass = VK_NULL_HANDLE;
        VkRenderPass gLoadRenderPass = VK_NULL_HANDLE;
        uint32_t gQueueFamily = 0;
        uint32_t gImageIndex = 0;
        VkFormat gFormat = VK_FORMAT_B8G8R8A8_UNORM;
        VkExtent2D gSwapchainExtent = {};
        bool gInitialized = false;
        bool gDeviceLost = false;
        bool gHasSubmission = false;
        bool gFrameActive = false;
        bool gPassActive = false;
        const void* gActiveTargetIdentity = nullptr;
        VkRenderPass gActivePipelineRenderPass = VK_NULL_HANDLE;
        VkBuffer gUploadBuffer = VK_NULL_HANDLE;
        VkDeviceMemory gUploadMemory = VK_NULL_HANDLE;
        void* gpUploadMapping = nullptr;
        VkDeviceSize gUploadCapacity = 0;
        std::vector<HostBufferChunk> gUpChunks;
        size_t gUpChunkIndex = 0;
        std::vector<HostBufferChunk> gTransferChunks;
        size_t gTransferChunkIndex = 0;
        VkBuffer gConstantBuffer = VK_NULL_HANDLE;
        VkDeviceMemory gConstantMemory = VK_NULL_HANDLE;
        void* gpConstantMapping = nullptr;
        VkDeviceSize gConstantCapacity = 0;
        VkDeviceSize gConstantOffset = 0;
        VkDeviceSize gConstantAlignment = 256;
        VkImage gWhiteImage = VK_NULL_HANDLE;
        VkDeviceMemory gWhiteMemory = VK_NULL_HANDLE;
        VkImageView gWhiteView = VK_NULL_HANDLE;
        VkImage gWhiteVolumeImage = VK_NULL_HANDLE;
        VkDeviceMemory gWhiteVolumeMemory = VK_NULL_HANDLE;
        VkImageView gWhiteVolumeView = VK_NULL_HANDLE;
        VkImage gWhiteCubeImage = VK_NULL_HANDLE;
        VkDeviceMemory gWhiteCubeMemory = VK_NULL_HANDLE;
        VkImageView gWhiteCubeView = VK_NULL_HANDLE;
        VkSampler gFallbackSampler = VK_NULL_HANDLE;
        VkDescriptorPool gDescriptorPool = VK_NULL_HANDLE;
        VkDescriptorSetLayout gEmptyLayout = VK_NULL_HANDLE;
        std::unordered_map<PipelineKey, PipelineEntry, PipelineKeyHash> gPipelines;
        std::unordered_map<const void*, GpuTexture> gTextures;
        std::vector<GpuTexture> gRetiredTextures;

        uint32_t FindMemoryType(uint32_t bits, VkMemoryPropertyFlags wanted)
        {
            VkPhysicalDeviceMemoryProperties properties;
            vkGetPhysicalDeviceMemoryProperties(gPhysicalDevice, &properties);
            for (uint32_t index = 0; index < properties.memoryTypeCount; ++index)
            {
                if ((bits & (1u << index)) && (properties.memoryTypes[index].propertyFlags & wanted) == wanted)
                    return index;
            }
            return UINT32_MAX;
        }

        bool CreateHostBuffer(VkDeviceSize size, VkBufferUsageFlags usage, VkBuffer* buffer,
                              VkDeviceMemory* memory, void** mapping)
        {
            VkBufferCreateInfo create = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
            create.size = size;
            create.usage = usage;
            create.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
            if (vkCreateBuffer(gDevice, &create, nullptr, buffer) != VK_SUCCESS) return false;
            VkMemoryRequirements requirements;
            vkGetBufferMemoryRequirements(gDevice, *buffer, &requirements);
            const uint32_t type = FindMemoryType(requirements.memoryTypeBits,
                VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
            if (type == UINT32_MAX) return false;
            VkMemoryAllocateInfo allocate = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
            allocate.allocationSize = requirements.size;
            allocate.memoryTypeIndex = type;
            if (vkAllocateMemory(gDevice, &allocate, nullptr, memory) != VK_SUCCESS) return false;
            if (vkBindBufferMemory(gDevice, *buffer, *memory, 0) != VK_SUCCESS) return false;
            return vkMapMemory(gDevice, *memory, 0, size, 0, mapping) == VK_SUCCESS;
        }

        bool PrepareUpload(VkDeviceSize size)
        {
            if (size <= gUploadCapacity) return true;
            if (gpUploadMapping) vkUnmapMemory(gDevice, gUploadMemory);
            if (gUploadBuffer) vkDestroyBuffer(gDevice, gUploadBuffer, nullptr);
            if (gUploadMemory) vkFreeMemory(gDevice, gUploadMemory, nullptr);
            gUploadBuffer = VK_NULL_HANDLE;
            gUploadMemory = VK_NULL_HANDLE;
            gpUploadMapping = nullptr;
            gUploadCapacity = 0;
            if (!CreateHostBuffer(size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, &gUploadBuffer, &gUploadMemory, &gpUploadMapping))
                return false;
            gUploadCapacity = size;
            return true;
        }

        VkDeviceSize AlignUp(VkDeviceSize value, VkDeviceSize alignment)
        {
            return (value + alignment - 1) & ~(alignment - 1);
        }

        void DestroyGpuTexture(GpuTexture& texture)
        {
            if (texture.framebuffer) vkDestroyFramebuffer(gDevice, texture.framebuffer, nullptr);
            if (texture.clearPass) vkDestroyRenderPass(gDevice, texture.clearPass, nullptr);
            if (texture.loadPass) vkDestroyRenderPass(gDevice, texture.loadPass, nullptr);
            if (texture.view) vkDestroyImageView(gDevice, texture.view, nullptr);
            if (texture.image) vkDestroyImage(gDevice, texture.image, nullptr);
            if (texture.memory) vkFreeMemory(gDevice, texture.memory, nullptr);
            texture = {};
        }

        void ResetFrameArenas()
        {
            for (HostBufferChunk& chunk : gUpChunks) chunk.used = 0;
            gUpChunkIndex = 0;
            for (HostBufferChunk& chunk : gTransferChunks) chunk.used = 0;
            gTransferChunkIndex = 0;
            for (GpuTexture& texture : gRetiredTextures) DestroyGpuTexture(texture);
            gRetiredTextures.clear();
            if (gDescriptorPool) vkResetDescriptorPool(gDevice, gDescriptorPool, 0);
            gConstantOffset = 0;
        }

        bool AllocateChunk(std::vector<HostBufferChunk>& chunks, size_t& chunkIndex,
                           VkBufferUsageFlags usage, VkDeviceSize size,
                           VkBuffer* buffer, VkDeviceSize* offset, void** mapping)
        {
            for (;;)
            {
                if (chunkIndex >= chunks.size())
                {
                    HostBufferChunk chunk;
                    chunk.capacity = std::max<VkDeviceSize>(size + 16, 1024 * 1024);
                    if (!CreateHostBuffer(chunk.capacity, usage, &chunk.buffer, &chunk.memory, &chunk.mapping))
                        return false;
                    chunks.push_back(chunk);
                }
                HostBufferChunk& chunk = chunks[chunkIndex];
                const VkDeviceSize aligned = AlignUp(chunk.used, 16);
                if (aligned + size <= chunk.capacity)
                {
                    *buffer = chunk.buffer;
                    *offset = aligned;
                    *mapping = static_cast<char*>(chunk.mapping) + aligned;
                    chunk.used = aligned + size;
                    return true;
                }
                ++chunkIndex;
            }
        }

        bool AllocateUp(VkDeviceSize size, VkBuffer* buffer, VkDeviceSize* offset, void** mapping)
        {
            return AllocateChunk(gUpChunks, gUpChunkIndex, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                size, buffer, offset, mapping);
        }

        bool AllocateTransfer(VkDeviceSize size, VkBuffer* buffer, VkDeviceSize* offset, void** mapping)
        {
            return AllocateChunk(gTransferChunks, gTransferChunkIndex, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                size, buffer, offset, mapping);
        }

        bool FailFrame(VkResult result, const char* operation)
        {
            if (!gDeviceLost)
                std::fprintf(stderr, "[vk-diag] %s failed: result=%d; native submission stopped\n", operation, result);
            gDeviceLost = true;
            gFrameActive = false;
            gPassActive = false;
            return false;
        }

        bool CreateSwapchain(SDL_Window* window)
        {
            int width = 0;
            int height = 0;
            SDL_GetWindowSize(window, &width, &height);
            if (width <= 0 || height <= 0) return false;
            VkSurfaceCapabilitiesKHR capabilities;
            if (vkGetPhysicalDeviceSurfaceCapabilitiesKHR(gPhysicalDevice, gSurface, &capabilities) != VK_SUCCESS) return false;
            const VkExtent2D extent = capabilities.currentExtent.width == UINT32_MAX
                ? VkExtent2D{static_cast<uint32_t>(width), static_cast<uint32_t>(height)}
                : capabilities.currentExtent;
            uint32_t formatCount = 0;
            vkGetPhysicalDeviceSurfaceFormatsKHR(gPhysicalDevice, gSurface, &formatCount, nullptr);
            std::vector<VkSurfaceFormatKHR> formats(formatCount);
            vkGetPhysicalDeviceSurfaceFormatsKHR(gPhysicalDevice, gSurface, &formatCount, formats.data());
            if (formats.empty()) return false;
            const VkSurfaceFormatKHR surfaceFormat = formats[0];
            gFormat = surfaceFormat.format;
            gSwapchainExtent = extent;

            VkSwapchainCreateInfoKHR create = {VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
            create.surface = gSurface;
            create.minImageCount = std::max(2u, capabilities.minImageCount);
            create.imageFormat = surfaceFormat.format;
            create.imageColorSpace = surfaceFormat.colorSpace;
            create.imageExtent = extent;
            create.imageArrayLayers = 1;
            create.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
            create.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
            create.preTransform = capabilities.currentTransform;
            create.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
            create.presentMode = VK_PRESENT_MODE_FIFO_KHR;
            create.clipped = VK_TRUE;
            if (vkCreateSwapchainKHR(gDevice, &create, nullptr, &gSwapchain) != VK_SUCCESS) return false;
            uint32_t count = 0;
            vkGetSwapchainImagesKHR(gDevice, gSwapchain, &count, nullptr);
            gImages.resize(count);
            vkGetSwapchainImagesKHR(gDevice, gSwapchain, &count, gImages.data());
            gImageViews.resize(count);
            gFramebuffers.resize(count);
            for (uint32_t index = 0; index < count; ++index)
            {
                VkImageViewCreateInfo view = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
                view.image = gImages[index];
                view.viewType = VK_IMAGE_VIEW_TYPE_2D;
                view.format = gFormat;
                view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
                if (vkCreateImageView(gDevice, &view, nullptr, &gImageViews[index]) != VK_SUCCESS) return false;
            }
            return true;
        }

        bool CreateRenderPass()
        {
            VkAttachmentDescription color = {};
            color.format = gFormat;
            color.samples = VK_SAMPLE_COUNT_1_BIT;
            color.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
            color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
            color.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
            color.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
            VkAttachmentReference reference = {0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
            VkSubpassDescription subpass = {};
            subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
            subpass.colorAttachmentCount = 1;
            subpass.pColorAttachments = &reference;
            VkRenderPassCreateInfo create = {VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
            create.attachmentCount = 1;
            create.pAttachments = &color;
            create.subpassCount = 1;
            create.pSubpasses = &subpass;
            if (vkCreateRenderPass(gDevice, &create, nullptr, &gRenderPass) != VK_SUCCESS) return false;
            color.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
            color.initialLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
            if (vkCreateRenderPass(gDevice, &create, nullptr, &gLoadRenderPass) != VK_SUCCESS) return false;
            for (size_t index = 0; index < gImageViews.size(); ++index)
            {
                VkFramebufferCreateInfo framebuffer = {VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
                framebuffer.renderPass = gRenderPass;
                framebuffer.attachmentCount = 1;
                framebuffer.pAttachments = &gImageViews[index];
                framebuffer.width = gSwapchainExtent.width;
                framebuffer.height = gSwapchainExtent.height;
                framebuffer.layers = 1;
                if (vkCreateFramebuffer(gDevice, &framebuffer, nullptr, &gFramebuffers[index]) != VK_SUCCESS) return false;
            }
            return true;
        }

        VkShaderModule CreateShaderModule(const std::vector<uint32_t>& spirv)
        {
            if (spirv.size() < 5) return VK_NULL_HANDLE;
            VkShaderModuleCreateInfo create = {VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
            create.codeSize = spirv.size() * sizeof(uint32_t);
            create.pCode = spirv.data();
            VkShaderModule module = VK_NULL_HANDLE;
            if (vkCreateShaderModule(gDevice, &create, nullptr, &module) != VK_SUCCESS) return VK_NULL_HANDLE;
            return module;
        }

        ShaderReflection ReflectShader(const std::vector<uint32_t>& spirv)
        {
            ShaderReflection reflection;
            std::unordered_map<uint32_t, uint32_t> sets;
            std::unordered_map<uint32_t, uint32_t> bindings;
            std::unordered_map<uint32_t, uint32_t> imageDimensions;
            std::unordered_map<uint32_t, uint32_t> pointerTypes;
            for (size_t offset = 5; offset < spirv.size();)
            {
                const uint32_t word = spirv[offset];
                const uint32_t count = word >> 16;
                const uint32_t opcode = word & 0xffff;
                if (count == 0 || offset + count > spirv.size()) break;
                if (opcode == 71 && count >= 4)
                {
                    if (spirv[offset + 2] == 33) bindings[spirv[offset + 1]] = spirv[offset + 3];
                    if (spirv[offset + 2] == 34) sets[spirv[offset + 1]] = spirv[offset + 3];
                }
                else if (opcode == 25 && count >= 4)
                {
                    imageDimensions[spirv[offset + 1]] = spirv[offset + 3];
                }
                else if (opcode == 32 && count >= 4)
                {
                    pointerTypes[spirv[offset + 1]] = spirv[offset + 3];
                }
                else if (opcode == 54 && count >= 4)
                {
                    reflection.inputLocations = std::max(reflection.inputLocations, spirv[offset + 2] + 1);
                }
                else if (opcode == 59 && count >= 4)
                {
                    const uint32_t storage = spirv[offset + 3];
                    if (storage == 0 || storage == 2)
                    {
                        ReflectedResource resource;
                        resource.binding = bindings[spirv[offset + 2]];
                        resource.set = sets[spirv[offset + 2]];
                        resource.type = storage == 2 ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER
                                                     : VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
                        const uint32_t imageType = pointerTypes[spirv[offset + 1]];
                        const auto dimension = imageDimensions.find(imageType);
                        if (dimension != imageDimensions.end()) resource.imageDim = dimension->second;
                        reflection.resources.push_back(resource);
                    }
                }
                offset += count;
            }
            return reflection;
        }

        bool CreateDimensionFallback(VkImageType imageType, VkImageViewType viewType, uint32_t layers,
            VkImage* imageHandle, VkDeviceMemory* memoryHandle, VkImageView* viewHandle)
        {
            VkImageCreateInfo image = {VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
            image.imageType = imageType;
            if (viewType == VK_IMAGE_VIEW_TYPE_CUBE) image.flags = VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT;
            image.format = VK_FORMAT_R8G8B8A8_UNORM;
            image.extent = {1, 1, 1};
            image.mipLevels = 1;
            image.arrayLayers = layers;
            image.samples = VK_SAMPLE_COUNT_1_BIT;
            image.tiling = VK_IMAGE_TILING_OPTIMAL;
            image.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
            image.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
            if (vkCreateImage(gDevice, &image, nullptr, imageHandle) != VK_SUCCESS) return false;
            VkMemoryRequirements requirements;
            vkGetImageMemoryRequirements(gDevice, *imageHandle, &requirements);
            VkMemoryAllocateInfo allocate = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
            allocate.allocationSize = requirements.size;
            allocate.memoryTypeIndex = FindMemoryType(requirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
            if (allocate.memoryTypeIndex == UINT32_MAX ||
                vkAllocateMemory(gDevice, &allocate, nullptr, memoryHandle) != VK_SUCCESS ||
                vkBindImageMemory(gDevice, *imageHandle, *memoryHandle, 0) != VK_SUCCESS)
                return false;
            if (!PrepareUpload(layers * 4)) return false;
            std::vector<uint32_t> white(layers, 0xffffffffu);
            std::memcpy(gpUploadMapping, white.data(), white.size() * 4);
            VkCommandBufferBeginInfo begin = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
            if (vkBeginCommandBuffer(gCommandBuffer, &begin) != VK_SUCCESS) return false;
            VkImageMemoryBarrier barrier = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
            barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
            barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            barrier.image = *imageHandle;
            barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, layers};
            barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            vkCmdPipelineBarrier(gCommandBuffer, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &barrier);
            VkBufferImageCopy copy = {};
            copy.imageExtent = {1, 1, 1};
            copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, layers};
            vkCmdCopyBufferToImage(gCommandBuffer, gUploadBuffer, *imageHandle,
                VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
            barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
            vkCmdPipelineBarrier(gCommandBuffer, VK_PIPELINE_STAGE_TRANSFER_BIT,
                VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1, &barrier);
            if (vkEndCommandBuffer(gCommandBuffer) != VK_SUCCESS) return false;
            VkSubmitInfo submit = {VK_STRUCTURE_TYPE_SUBMIT_INFO};
            submit.commandBufferCount = 1;
            submit.pCommandBuffers = &gCommandBuffer;
            if (vkQueueSubmit(gQueue, 1, &submit, VK_NULL_HANDLE) != VK_SUCCESS) return false;
            vkQueueWaitIdle(gQueue);
            VkImageViewCreateInfo view = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
            view.image = *imageHandle;
            view.viewType = viewType;
            view.format = VK_FORMAT_R8G8B8A8_UNORM;
            view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, layers};
            return vkCreateImageView(gDevice, &view, nullptr, viewHandle) == VK_SUCCESS;
        }

        bool EnsureFallbackSampler()
        {
            if (gFallbackSampler && gWhiteView && gWhiteVolumeView && gWhiteCubeView) return true;
            if (!gWhiteImage)
            {
                VkImageCreateInfo image = {VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
                image.imageType = VK_IMAGE_TYPE_2D;
                image.format = VK_FORMAT_R8G8B8A8_UNORM;
                image.extent = {1, 1, 1};
                image.mipLevels = 1;
                image.arrayLayers = 1;
                image.samples = VK_SAMPLE_COUNT_1_BIT;
                image.tiling = VK_IMAGE_TILING_OPTIMAL;
                image.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
                image.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
                if (vkCreateImage(gDevice, &image, nullptr, &gWhiteImage) != VK_SUCCESS) return false;
                VkMemoryRequirements requirements;
                vkGetImageMemoryRequirements(gDevice, gWhiteImage, &requirements);
                VkMemoryAllocateInfo allocate = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
                allocate.allocationSize = requirements.size;
                allocate.memoryTypeIndex = FindMemoryType(requirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
                if (allocate.memoryTypeIndex == UINT32_MAX ||
                    vkAllocateMemory(gDevice, &allocate, nullptr, &gWhiteMemory) != VK_SUCCESS ||
                    vkBindImageMemory(gDevice, gWhiteImage, gWhiteMemory, 0) != VK_SUCCESS)
                    return false;
                if (PrepareUpload(4))
                {
                    const uint32_t white = 0xffffffffu;
                    std::memcpy(gpUploadMapping, &white, 4);
                }
                VkCommandBufferBeginInfo begin = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
                if (vkBeginCommandBuffer(gCommandBuffer, &begin) == VK_SUCCESS)
                {
                    VkImageMemoryBarrier barrier = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
                    barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
                    barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
                    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                    barrier.image = gWhiteImage;
                    barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
                    vkCmdPipelineBarrier(gCommandBuffer, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                        VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &barrier);
                    VkBufferImageCopy copy = {};
                    copy.imageExtent = {1, 1, 1};
                    copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
                    vkCmdCopyBufferToImage(gCommandBuffer, gUploadBuffer, gWhiteImage,
                        VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
                    barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
                    barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
                    vkCmdPipelineBarrier(gCommandBuffer, VK_PIPELINE_STAGE_TRANSFER_BIT,
                        VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1, &barrier);
                    vkEndCommandBuffer(gCommandBuffer);
                    VkSubmitInfo submit = {VK_STRUCTURE_TYPE_SUBMIT_INFO};
                    submit.commandBufferCount = 1;
                    submit.pCommandBuffers = &gCommandBuffer;
                    vkQueueSubmit(gQueue, 1, &submit, VK_NULL_HANDLE);
                    vkQueueWaitIdle(gQueue);
                }
                VkImageViewCreateInfo view = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
                view.image = gWhiteImage;
                view.viewType = VK_IMAGE_VIEW_TYPE_2D;
                view.format = VK_FORMAT_R8G8B8A8_UNORM;
                view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
                if (vkCreateImageView(gDevice, &view, nullptr, &gWhiteView) != VK_SUCCESS) return false;
            }
            if (!gWhiteVolumeView && !CreateDimensionFallback(VK_IMAGE_TYPE_3D, VK_IMAGE_VIEW_TYPE_3D, 1,
                &gWhiteVolumeImage, &gWhiteVolumeMemory, &gWhiteVolumeView)) return false;
            if (!gWhiteCubeView && !CreateDimensionFallback(VK_IMAGE_TYPE_2D, VK_IMAGE_VIEW_TYPE_CUBE, 6,
                &gWhiteCubeImage, &gWhiteCubeMemory, &gWhiteCubeView)) return false;
            if (!gFallbackSampler)
            {
                VkSamplerCreateInfo sampler = {VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
                sampler.magFilter = VK_FILTER_LINEAR;
                sampler.minFilter = VK_FILTER_LINEAR;
                sampler.addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT;
                sampler.addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT;
                sampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
                if (vkCreateSampler(gDevice, &sampler, nullptr, &gFallbackSampler) != VK_SUCCESS) return false;
            }
            return true;
        }

        bool ResumeRenderPass()
        {
            if (gPassActive) return true;
            VkRenderPassBeginInfo pass = {VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
            pass.renderPass = gLoadRenderPass;
            pass.framebuffer = gFramebuffers[gImageIndex];
            pass.renderArea.extent = gSwapchainExtent;
            gActivePipelineRenderPass = gRenderPass;
            if (gActiveTargetIdentity)
            {
                const auto target = gTextures.find(gActiveTargetIdentity);
                if (target == gTextures.end() || !target->second.renderTarget) return false;
                pass.renderPass = target->second.loadPass;
                pass.framebuffer = target->second.framebuffer;
                pass.renderArea.extent = {target->second.width, target->second.height};
                gActivePipelineRenderPass = target->second.clearPass;
            }
            vkCmdBeginRenderPass(gCommandBuffer, &pass, VK_SUBPASS_CONTENTS_INLINE);
            gPassActive = true;
            return true;
        }

        VkFormat ConvertTextureFormat(uint32_t format)
        {
            switch (format)
            {
            case D3DFMT_A8R8G8B8:
            case D3DFMT_X8R8G8B8: return VK_FORMAT_B8G8R8A8_UNORM;
            case D3DFMT_DXT1: return VK_FORMAT_BC1_RGBA_UNORM_BLOCK;
            case D3DFMT_DXT3: return VK_FORMAT_BC2_UNORM_BLOCK;
            case D3DFMT_DXT5: return VK_FORMAT_BC3_UNORM_BLOCK;
            default: return VK_FORMAT_UNDEFINED;
            }
        }

        VkDeviceSize TextureBytes(const TextureBinding& binding)
        {
            if (binding.format == D3DFMT_DXT1)
                return static_cast<VkDeviceSize>((binding.width + 3) / 4) * ((binding.height + 3) / 4) * 8;
            if (binding.format == D3DFMT_DXT3 || binding.format == D3DFMT_DXT5)
                return static_cast<VkDeviceSize>((binding.width + 3) / 4) * ((binding.height + 3) / 4) * 16;
            return static_cast<VkDeviceSize>(binding.width) * binding.height * 4;
        }

        bool EnsureRenderTarget(const TextureBinding& binding)
        {
            const VkFormat format = ConvertTextureFormat(binding.format);
            if (format == VK_FORMAT_UNDEFINED || !binding.identity || !binding.width || !binding.height) return false;
            auto found = gTextures.find(binding.identity);
            if (found == gTextures.end())
            {
                GpuTexture texture;
                texture.width = binding.width;
                texture.height = binding.height;
                texture.format = format;
                texture.revision = 1;
                texture.renderTarget = true;
                VkImageCreateInfo image = {VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
                image.imageType = VK_IMAGE_TYPE_2D;
                image.format = format;
                image.extent = {binding.width, binding.height, 1};
                image.mipLevels = 1;
                image.arrayLayers = 1;
                image.samples = VK_SAMPLE_COUNT_1_BIT;
                image.tiling = VK_IMAGE_TILING_OPTIMAL;
                image.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
                image.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
                if (vkCreateImage(gDevice, &image, nullptr, &texture.image) != VK_SUCCESS) return false;
                VkMemoryRequirements requirements;
                vkGetImageMemoryRequirements(gDevice, texture.image, &requirements);
                VkMemoryAllocateInfo allocate = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
                allocate.allocationSize = requirements.size;
                allocate.memoryTypeIndex = FindMemoryType(requirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
                if (allocate.memoryTypeIndex == UINT32_MAX ||
                    vkAllocateMemory(gDevice, &allocate, nullptr, &texture.memory) != VK_SUCCESS ||
                    vkBindImageMemory(gDevice, texture.image, texture.memory, 0) != VK_SUCCESS)
                {
                    DestroyGpuTexture(texture);
                    return false;
                }
                VkImageViewCreateInfo view = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
                view.image = texture.image;
                view.viewType = VK_IMAGE_VIEW_TYPE_2D;
                view.format = format;
                view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
                if (vkCreateImageView(gDevice, &view, nullptr, &texture.view) != VK_SUCCESS)
                {
                    DestroyGpuTexture(texture);
                    return false;
                }
                found = gTextures.emplace(binding.identity, texture).first;
            }
            GpuTexture& texture = found->second;
            if (texture.renderTarget && texture.framebuffer) return true;
            VkAttachmentDescription color = {};
            color.format = texture.format;
            color.samples = VK_SAMPLE_COUNT_1_BIT;
            color.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
            color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
            color.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
            color.finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            VkAttachmentReference reference = {0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
            VkSubpassDescription subpass = {};
            subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
            subpass.colorAttachmentCount = 1;
            subpass.pColorAttachments = &reference;
            VkRenderPassCreateInfo create = {VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
            create.attachmentCount = 1;
            create.pAttachments = &color;
            create.subpassCount = 1;
            create.pSubpasses = &subpass;
            if (vkCreateRenderPass(gDevice, &create, nullptr, &texture.clearPass) != VK_SUCCESS) return false;
            color.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
            color.initialLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            if (vkCreateRenderPass(gDevice, &create, nullptr, &texture.loadPass) != VK_SUCCESS) return false;
            VkFramebufferCreateInfo framebuffer = {VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
            framebuffer.renderPass = texture.clearPass;
            framebuffer.attachmentCount = 1;
            framebuffer.pAttachments = &texture.view;
            framebuffer.width = texture.width;
            framebuffer.height = texture.height;
            framebuffer.layers = 1;
            if (vkCreateFramebuffer(gDevice, &framebuffer, nullptr, &texture.framebuffer) != VK_SUCCESS) return false;
            texture.renderTarget = true;
            if (!texture.revision) texture.revision = 1;
            static uint32_t sTargetLogs = 0;
            if (sTargetLogs++ < 24)
                std::fprintf(stderr, "[vk-target] %ux%u format=%u\n", texture.width, texture.height, binding.format);
            return true;
        }

        bool EnsureTexture(const TextureBinding& binding, VkImageView* view)
        {
            *view = gWhiteView;
            if (binding.identity)
            {
                const auto existing = gTextures.find(binding.identity);
                if (existing != gTextures.end() && existing->second.renderTarget)
                {
                    *view = existing->second.view;
                    return true;
                }
            }
            if (!binding.identity || !binding.pixels || !binding.width || !binding.height) return true;
            const VkFormat format = ConvertTextureFormat(binding.format);
            if (format == VK_FORMAT_UNDEFINED)
            {
                static uint32_t sUnsupportedLogs = 0;
                if (sUnsupportedLogs++ < 16)
                    std::fprintf(stderr, "[vk-texture] unsupported format=%u %ux%u; using white\n",
                        binding.format, binding.width, binding.height);
                return true;
            }
            auto found = gTextures.find(binding.identity);
            if (found != gTextures.end() && found->second.revision == binding.revision)
            {
                *view = found->second.view;
                return true;
            }
            if (found == gTextures.end())
            {
                GpuTexture texture;
                texture.width = binding.width;
                texture.height = binding.height;
                texture.format = format;
                VkImageCreateInfo image = {VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
                image.imageType = VK_IMAGE_TYPE_2D;
                image.format = format;
                image.extent = {binding.width, binding.height, 1};
                image.mipLevels = 1;
                image.arrayLayers = 1;
                image.samples = VK_SAMPLE_COUNT_1_BIT;
                image.tiling = VK_IMAGE_TILING_OPTIMAL;
                image.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
                image.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
                if (vkCreateImage(gDevice, &image, nullptr, &texture.image) != VK_SUCCESS) return false;
                VkMemoryRequirements requirements;
                vkGetImageMemoryRequirements(gDevice, texture.image, &requirements);
                VkMemoryAllocateInfo allocate = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
                allocate.allocationSize = requirements.size;
                allocate.memoryTypeIndex = FindMemoryType(requirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
                if (allocate.memoryTypeIndex == UINT32_MAX ||
                    vkAllocateMemory(gDevice, &allocate, nullptr, &texture.memory) != VK_SUCCESS ||
                    vkBindImageMemory(gDevice, texture.image, texture.memory, 0) != VK_SUCCESS)
                {
                    DestroyGpuTexture(texture);
                    return false;
                }
                VkImageViewCreateInfo viewCreate = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
                viewCreate.image = texture.image;
                viewCreate.viewType = VK_IMAGE_VIEW_TYPE_2D;
                viewCreate.format = format;
                if (binding.format == D3DFMT_X8R8G8B8)
                    viewCreate.components.a = VK_COMPONENT_SWIZZLE_ONE;
                viewCreate.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
                if (vkCreateImageView(gDevice, &viewCreate, nullptr, &texture.view) != VK_SUCCESS)
                {
                    DestroyGpuTexture(texture);
                    return false;
                }
                found = gTextures.emplace(binding.identity, texture).first;
            }

            GpuTexture& texture = found->second;
            if (gPassActive)
            {
                vkCmdEndRenderPass(gCommandBuffer);
                gPassActive = false;
            }
            const VkDeviceSize bytes = TextureBytes(binding);
            VkBuffer transferBuffer = VK_NULL_HANDLE;
            VkDeviceSize transferOffset = 0;
            void* transferMapping = nullptr;
            if (!AllocateTransfer(bytes, &transferBuffer, &transferOffset, &transferMapping)) return false;
            std::memcpy(transferMapping, binding.pixels, bytes);

            VkImageMemoryBarrier barrier = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
            barrier.oldLayout = texture.revision ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED;
            barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            barrier.image = texture.image;
            barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            barrier.srcAccessMask = texture.revision ? VK_ACCESS_SHADER_READ_BIT : 0;
            barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            vkCmdPipelineBarrier(gCommandBuffer,
                texture.revision ? VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT : VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &barrier);
            VkBufferImageCopy copy = {};
            copy.bufferOffset = transferOffset;
            copy.imageExtent = {binding.width, binding.height, 1};
            copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            vkCmdCopyBufferToImage(gCommandBuffer, transferBuffer, texture.image,
                VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
            barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
            vkCmdPipelineBarrier(gCommandBuffer, VK_PIPELINE_STAGE_TRANSFER_BIT,
                VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1, &barrier);
            texture.revision = binding.revision;
            static uint32_t sUploadLogs = 0;
            if (sUploadLogs++ < 32)
                std::fprintf(stderr, "[vk-texture] upload %ux%u format=%u revision=%llu\n",
                    binding.width, binding.height, binding.format,
                    static_cast<unsigned long long>(binding.revision));
            *view = texture.view;
            return true;
        }

        VkCompareOp ConvertCompare(uint32_t func)
        {
            switch (func)
            {
            case 1: return VK_COMPARE_OP_NEVER;
            case 2: return VK_COMPARE_OP_LESS;
            case 3: return VK_COMPARE_OP_EQUAL;
            case 4: return VK_COMPARE_OP_LESS_OR_EQUAL;
            case 5: return VK_COMPARE_OP_GREATER;
            case 6: return VK_COMPARE_OP_NOT_EQUAL;
            case 7: return VK_COMPARE_OP_GREATER_OR_EQUAL;
            default: return VK_COMPARE_OP_ALWAYS;
            }
        }

        VkBlendFactor ConvertBlend(uint32_t factor)
        {
            switch (factor)
            {
            case 1: return VK_BLEND_FACTOR_ZERO;
            case 2: return VK_BLEND_FACTOR_ONE;
            case 3: return VK_BLEND_FACTOR_SRC_COLOR;
            case 4: return VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
            case 5: return VK_BLEND_FACTOR_SRC_ALPHA;
            case 6: return VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
            case 7: return VK_BLEND_FACTOR_DST_ALPHA;
            case 8: return VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA;
            case 9: return VK_BLEND_FACTOR_DST_COLOR;
            case 10: return VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR;
            default: return VK_BLEND_FACTOR_ONE;
            }
        }

        VkBlendOp ConvertBlendOp(uint32_t op)
        {
            switch (op)
            {
            case 2: return VK_BLEND_OP_SUBTRACT;
            case 3: return VK_BLEND_OP_REVERSE_SUBTRACT;
            case 4: return VK_BLEND_OP_MIN;
            case 5: return VK_BLEND_OP_MAX;
            default: return VK_BLEND_OP_ADD;
            }
        }

        VkFormat ConvertDeclFormat(uint8_t type)
        {
            switch (type)
            {
            case D3DDECLTYPE_FLOAT1: return VK_FORMAT_R32_SFLOAT;
            case D3DDECLTYPE_FLOAT2: return VK_FORMAT_R32G32_SFLOAT;
            case D3DDECLTYPE_FLOAT3: return VK_FORMAT_R32G32B32_SFLOAT;
            case D3DDECLTYPE_FLOAT4: return VK_FORMAT_R32G32B32A32_SFLOAT;
            case D3DDECLTYPE_D3DCOLOR: return VK_FORMAT_B8G8R8A8_UNORM;
            case D3DDECLTYPE_UBYTE4: return VK_FORMAT_R8G8B8A8_USCALED;
            case D3DDECLTYPE_UBYTE4N: return VK_FORMAT_R8G8B8A8_UNORM;
            case D3DDECLTYPE_SHORT2: return VK_FORMAT_R16G16_SSCALED;
            case D3DDECLTYPE_SHORT4: return VK_FORMAT_R16G16B16A16_SSCALED;
            case D3DDECLTYPE_SHORT2N: return VK_FORMAT_R16G16_SNORM;
            case D3DDECLTYPE_SHORT4N: return VK_FORMAT_R16G16B16A16_SNORM;
            case D3DDECLTYPE_FLOAT16_2: return VK_FORMAT_R16G16_SFLOAT;
            case D3DDECLTYPE_FLOAT16_4: return VK_FORMAT_R16G16B16A16_SFLOAT;
            default: return VK_FORMAT_R32G32B32A32_SFLOAT;
            }
        }

        VkPrimitiveTopology ConvertTopology(D3DPRIMITIVETYPE type)
        {
            switch (type)
            {
            case D3DPT_POINTLIST: return VK_PRIMITIVE_TOPOLOGY_POINT_LIST;
            case D3DPT_LINELIST: return VK_PRIMITIVE_TOPOLOGY_LINE_LIST;
            case D3DPT_LINESTRIP: return VK_PRIMITIVE_TOPOLOGY_LINE_STRIP;
            case D3DPT_TRIANGLESTRIP: return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
            default: return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
            }
        }

        bool HasVertexColor(const DrawCall& call);
        bool HasTextureCoordinates(const DrawCall& call);

        const std::vector<uint32_t>& ActiveVertexShader(const DrawCall& call)
        {
            static const std::vector<uint32_t> fallback(std::begin(gFixedFunctionVs), std::end(gFixedFunctionVs));
            static const std::vector<uint32_t> noColor(std::begin(gFixedFunctionNoColorVs), std::end(gFixedFunctionNoColorVs));
            static const std::vector<uint32_t> noUv(std::begin(gFixedFunctionNoUvVs), std::end(gFixedFunctionNoUvVs));
            static const std::vector<uint32_t> positionOnly(std::begin(gFixedFunctionPositionOnlyVs), std::end(gFixedFunctionPositionOnlyVs));
            if (call.vertexSpirv && !call.vertexSpirv->empty() && call.pixelSpirv && !call.pixelSpirv->empty())
                return *call.vertexSpirv;
            const bool hasColor = HasVertexColor(call);
            const bool hasUv = HasTextureCoordinates(call);
            if (hasColor && hasUv) return fallback;
            if (!hasColor && hasUv) return noColor;
            if (hasColor) return noUv;
            return positionOnly;
        }

        const std::vector<uint32_t>& ActivePixelShader(const DrawCall& call)
        {
            static const std::vector<uint32_t> fallback(std::begin(gFixedFunctionPs), std::end(gFixedFunctionPs));
            return (call.pixelSpirv && !call.pixelSpirv->empty()) ? *call.pixelSpirv : fallback;
        }

        bool UsesScreenSpace(const DrawCall& call)
        {
            for (const D3DVERTEXELEMENT9& element : *call.elements)
            {
                if (element.Stream == 0xff) break;
                if (element.Usage == D3DDECLUSAGE_POSITIONT) return true;
            }
            return false;
        }

        bool HasVertexColor(const DrawCall& call)
        {
            for (const D3DVERTEXELEMENT9& element : *call.elements)
            {
                if (element.Stream == 0xff) break;
                if (element.Usage == D3DDECLUSAGE_COLOR) return true;
            }
            return false;
        }

        bool HasTextureCoordinates(const DrawCall& call)
        {
            for (const D3DVERTEXELEMENT9& element : *call.elements)
            {
                if (element.Stream == 0xff) break;
                if (element.Usage == D3DDECLUSAGE_TEXCOORD) return true;
            }
            return false;
        }

        PipelineEntry* GetOrCreatePipeline(const DrawCall& call, VkPrimitiveTopology topology)
        {
            if (!call.elements || call.elements->empty()) return nullptr;
            const std::vector<uint32_t>& baseVsCode = ActiveVertexShader(call);
            const std::vector<uint32_t>& psCode = ActivePixelShader(call);
            const bool useFixedFunction = !call.vertexSpirv || call.vertexSpirv->empty() ||
                !call.pixelSpirv || call.pixelSpirv->empty();
            PipelineKey key;
            key.vs = baseVsCode.data();
            key.ps = psCode.data();
            const auto hashShader = [](const std::vector<uint32_t>& code) {
                uint64_t hash = 1469598103934665603ull;
                for (uint32_t word : code) hash = (hash ^ word) * 1099511628211ull;
                return hash;
            };
            key.vsHash = hashShader(baseVsCode);
            key.psHash = hashShader(psCode);
            key.renderPass = gActivePipelineRenderPass;
            key.stride = call.stride;
            key.topology = topology;
            uint64_t attrHash = 1469598103934665603ull;
            std::vector<VkVertexInputAttributeDescription> attributes;
            uint32_t location = 0;
            for (const D3DVERTEXELEMENT9& element : *call.elements)
            {
                if (element.Stream == 0xff) break;
                VkVertexInputAttributeDescription attribute = {};
                if (useFixedFunction)
                {
                    const bool hasColor = HasVertexColor(call);
                    if (element.Usage == D3DDECLUSAGE_POSITION || element.Usage == D3DDECLUSAGE_POSITIONT)
                        attribute.location = 0;
                    else if (element.Usage == D3DDECLUSAGE_COLOR && element.UsageIndex == 0)
                        attribute.location = 1;
                    else if (element.Usage == D3DDECLUSAGE_TEXCOORD && element.UsageIndex == 0)
                        attribute.location = hasColor ? 2 : 1;
                    else
                        continue;
                }
                else
                {
                    attribute.location = location++;
                }
                attribute.binding = 0;
                attribute.format = ConvertDeclFormat(element.Type);
                attribute.offset = element.Offset;
                attributes.push_back(attribute);
                attrHash = (attrHash ^ element.Offset) * 1099511628211ull;
                attrHash = (attrHash ^ element.Type) * 1099511628211ull;
                attrHash = (attrHash ^ element.Usage) * 1099511628211ull;
                attrHash = (attrHash ^ element.UsageIndex) * 1099511628211ull;
            }
            uint64_t stateHash = 0;
            for (uint32_t state : {7u, 14u, 19u, 20u, 22u, 23u, 27u, 168u, 171u, 206u, 207u, 208u, 209u})
                stateHash = (stateHash ^ call.renderStates[state]) * 1099511628211ull;
            key.attributesHash = attrHash;
            key.statesHash = stateHash;
            const auto found = gPipelines.find(key);
            if (found != gPipelines.end()) return &found->second;

            std::vector<uint32_t> linkedVsCode;
            const std::vector<uint32_t>* vsCodePtr = &baseVsCode;
            if (call.vertexSpirv && !call.vertexSpirv->empty() && call.pixelSpirv && !call.pixelSpirv->empty() &&
                call.vertexBytecode && call.vertexSignatures && call.pixelSignatures &&
                call.vertexSignatures->output.elements && call.pixelSignatures->input.elements &&
                call.pixelSignatures->input.element_count)
            {
                std::vector<vkd3d_shader_varying_map> varyingMap(call.pixelSignatures->input.element_count);
                uint32_t varyingCount = 0;
                vkd3d_shader_build_varying_map(&call.vertexSignatures->output, &call.pixelSignatures->input,
                    &varyingCount, varyingMap.data());
                linkedVsCode = D3D9TranslateShader(*call.vertexBytecode, false, varyingMap.data(), varyingCount);
                if (!linkedVsCode.empty()) vsCodePtr = &linkedVsCode;
            }
            const std::vector<uint32_t>& vsCode = *vsCodePtr;
            VkShaderModule vsModule = CreateShaderModule(vsCode);
            VkShaderModule psModule = CreateShaderModule(psCode);
            if (!vsModule || !psModule)
            {
                if (vsModule) vkDestroyShaderModule(gDevice, vsModule, nullptr);
                if (psModule) vkDestroyShaderModule(gDevice, psModule, nullptr);
                return nullptr;
            }
            const ShaderReflection vsReflection = ReflectShader(vsCode);
            const ShaderReflection psReflection = ReflectShader(psCode);
            std::unordered_map<uint64_t, VkDescriptorSetLayoutBinding> mergedBindings;
            std::unordered_map<uint64_t, uint32_t> mergedDimensions;
            auto addResources = [&](const ShaderReflection& reflection, VkShaderStageFlags stage) {
                for (const ReflectedResource& resource : reflection.resources)
                {
                    const uint64_t key = (static_cast<uint64_t>(resource.set) << 32) | resource.binding;
                    const VkDescriptorType type = resource.type == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER
                        ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC : resource.type;
                    mergedDimensions[key] = resource.imageDim;
                    auto found = mergedBindings.find(key);
                    if (found == mergedBindings.end())
                        mergedBindings.emplace(key, VkDescriptorSetLayoutBinding{resource.binding, type, 1, stage, nullptr});
                    else
                        found->second.stageFlags |= stage;
                }
            };
            addResources(vsReflection, VK_SHADER_STAGE_VERTEX_BIT);
            addResources(psReflection, VK_SHADER_STAGE_FRAGMENT_BIT);
            PipelineEntry entry;
            entry.fixedFunction = useFixedFunction;
            for (const auto& pair : mergedBindings)
            {
                entry.layoutResources.push_back({static_cast<uint32_t>(pair.first >> 32), pair.second.binding,
                    pair.second.descriptorType, mergedDimensions[pair.first]});
                if (pair.second.descriptorType == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC && pair.first >> 32 < 2)
                    ++entry.dynamicUniforms[pair.first >> 32];
            }
            static uint32_t sLoggedReal = 0;
            if (!entry.fixedFunction && sLoggedReal++ < 4)
            {
                std::fprintf(stderr, "[vk-diag] real pipeline %u resources:", sLoggedReal);
                for (const ReflectedResource& res : entry.layoutResources)
                    std::fprintf(stderr, " (set=%u bind=%u type=%u)", res.set, res.binding, res.type);
                std::fprintf(stderr, "\n");
            }
            for (uint32_t set = 0; set < 2; ++set)
            {
                std::vector<VkDescriptorSetLayoutBinding> bindings;
                for (const auto& pair : mergedBindings)
                    if (pair.first >> 32 == set) bindings.push_back(pair.second);
                if (bindings.empty()) continue;
                std::sort(bindings.begin(), bindings.end(), [](const auto& a, const auto& b) { return a.binding < b.binding; });
                VkDescriptorSetLayoutCreateInfo layoutInfo = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
                layoutInfo.bindingCount = static_cast<uint32_t>(bindings.size());
                layoutInfo.pBindings = bindings.data();
                if (vkCreateDescriptorSetLayout(gDevice, &layoutInfo, nullptr, &entry.layouts[set]) != VK_SUCCESS)
                {
                    vkDestroyShaderModule(gDevice, vsModule, nullptr);
                    vkDestroyShaderModule(gDevice, psModule, nullptr);
                    return nullptr;
                }
                entry.setMask |= 1u << set;
            }
            if (!gEmptyLayout)
            {
                VkDescriptorSetLayoutCreateInfo emptyInfo = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
                if (vkCreateDescriptorSetLayout(gDevice, &emptyInfo, nullptr, &gEmptyLayout) != VK_SUCCESS) return nullptr;
            }
            VkPipelineLayoutCreateInfo layoutCreate = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
            VkDescriptorSetLayout setLayouts[2] = {
                entry.layouts[0] ? entry.layouts[0] : gEmptyLayout,
                entry.layouts[1] ? entry.layouts[1] : gEmptyLayout};
            layoutCreate.setLayoutCount = 2;
            layoutCreate.pSetLayouts = setLayouts;
            const VkPushConstantRange fixedFunctionRange = {VK_SHADER_STAGE_VERTEX_BIT, 0, 8 * sizeof(float)};
            if (entry.fixedFunction)
            {
                layoutCreate.pushConstantRangeCount = 1;
                layoutCreate.pPushConstantRanges = &fixedFunctionRange;
            }
            if (vkCreatePipelineLayout(gDevice, &layoutCreate, nullptr, &entry.layout) != VK_SUCCESS)
            {
                vkDestroyShaderModule(gDevice, vsModule, nullptr);
                vkDestroyShaderModule(gDevice, psModule, nullptr);
                return nullptr;
            }

            VkPipelineShaderStageCreateInfo stages[2] = {
                {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, vsModule, "main", nullptr},
                {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, psModule, "main", nullptr}};
            VkVertexInputBindingDescription vertexBinding = {0, call.stride, VK_VERTEX_INPUT_RATE_VERTEX};
            VkPipelineVertexInputStateCreateInfo vertexInput = {VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
            vertexInput.vertexBindingDescriptionCount = 1;
            vertexInput.pVertexBindingDescriptions = &vertexBinding;
            vertexInput.vertexAttributeDescriptionCount = static_cast<uint32_t>(attributes.size());
            vertexInput.pVertexAttributeDescriptions = attributes.data();
            VkPipelineInputAssemblyStateCreateInfo assembly = {VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
            assembly.topology = topology;
            VkPipelineViewportStateCreateInfo viewportState = {VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
            viewportState.viewportCount = 1;
            viewportState.scissorCount = 1;
            VkPipelineRasterizationStateCreateInfo raster = {VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
            const uint32_t cull = call.renderStates[22];
            raster.cullMode = cull == D3DCULL_CW ? VK_CULL_MODE_FRONT_BIT
                : cull == D3DCULL_CCW ? VK_CULL_MODE_BACK_BIT : VK_CULL_MODE_NONE;
            raster.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
            raster.lineWidth = 1.0f;
            VkPipelineMultisampleStateCreateInfo multisample = {VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
            multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
            VkPipelineDepthStencilStateCreateInfo depthStencil = {VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
            depthStencil.depthTestEnable = call.renderStates[7] ? VK_TRUE : VK_FALSE;
            depthStencil.depthWriteEnable = call.renderStates[14] ? VK_TRUE : VK_FALSE;
            depthStencil.depthCompareOp = ConvertCompare(call.renderStates[23]);
            VkPipelineColorBlendAttachmentState blendAttachment = {};
            blendAttachment.blendEnable = call.renderStates[27] ? VK_TRUE : VK_FALSE;
            blendAttachment.srcColorBlendFactor = ConvertBlend(call.renderStates[19]);
            blendAttachment.dstColorBlendFactor = ConvertBlend(call.renderStates[20]);
            blendAttachment.colorBlendOp = ConvertBlendOp(call.renderStates[171]);
            const bool separateAlpha = call.renderStates[206] != 0;
            blendAttachment.srcAlphaBlendFactor = ConvertBlend(separateAlpha ? call.renderStates[207] : call.renderStates[19]);
            blendAttachment.dstAlphaBlendFactor = ConvertBlend(separateAlpha ? call.renderStates[208] : call.renderStates[20]);
            blendAttachment.alphaBlendOp = ConvertBlendOp(separateAlpha ? call.renderStates[209] : call.renderStates[171]);
            const uint32_t writeMask = call.renderStates[168];
            blendAttachment.colorWriteMask = writeMask & 0xf;
            VkPipelineColorBlendStateCreateInfo colorBlend = {VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
            colorBlend.attachmentCount = 1;
            colorBlend.pAttachments = &blendAttachment;
            const VkDynamicState dynamicStates[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
            VkPipelineDynamicStateCreateInfo dynamicState = {VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
            dynamicState.dynamicStateCount = 2;
            dynamicState.pDynamicStates = dynamicStates;
            VkGraphicsPipelineCreateInfo pipelineInfo = {VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
            pipelineInfo.stageCount = 2;
            pipelineInfo.pStages = stages;
            pipelineInfo.pVertexInputState = &vertexInput;
            pipelineInfo.pInputAssemblyState = &assembly;
            pipelineInfo.pViewportState = &viewportState;
            pipelineInfo.pRasterizationState = &raster;
            pipelineInfo.pMultisampleState = &multisample;
            pipelineInfo.pDepthStencilState = &depthStencil;
            pipelineInfo.pColorBlendState = &colorBlend;
            pipelineInfo.pDynamicState = &dynamicState;
            pipelineInfo.layout = entry.layout;
            pipelineInfo.renderPass = key.renderPass;
            static bool sLoggedFallback = false;
            if (!sLoggedFallback && entry.fixedFunction)
            {
                sLoggedFallback = true;
                std::fprintf(stderr, "[vk-diag] fallback pipeline: stride=%u attrs=%u z=%u zw=%u cull=%u zfunc=%u blend=%u src=%u dst=%u\n",
                    call.stride, static_cast<unsigned>(attributes.size()), call.renderStates[7], call.renderStates[14],
                    call.renderStates[22], call.renderStates[23], call.renderStates[27], call.renderStates[19], call.renderStates[20]);
                for (const VkVertexInputAttributeDescription& attribute : attributes)
                    std::fprintf(stderr, "[vk-diag]   attr loc=%u fmt=%u offset=%u\n", attribute.location, attribute.format, attribute.offset);
            }
            const VkResult result = vkCreateGraphicsPipelines(gDevice, VK_NULL_HANDLE, 1, &pipelineInfo, nullptr, &entry.pipeline);
            if (result != VK_SUCCESS)
            {
                vkDestroyShaderModule(gDevice, vsModule, nullptr);
                vkDestroyShaderModule(gDevice, psModule, nullptr);
                if (gDiag.pipelineFailures++ < 5)
                    std::fprintf(stderr, "[vk-diag] vkCreateGraphicsPipelines failed: result=%d\n", result);
                for (uint32_t set = 0; set < 2; ++set)
                    if (entry.layouts[set]) vkDestroyDescriptorSetLayout(gDevice, entry.layouts[set], nullptr);
                vkDestroyPipelineLayout(gDevice, entry.layout, nullptr);
                return nullptr;
            }
            entry.vertexModule = vsModule;
            entry.pixelModule = psModule;
            std::fprintf(stderr, "[vk-pipeline] id=%zu fixed=%u vsWords=%zu psWords=%zu stride=%u topology=%u attrs=%zu z=%u zw=%u cull=%u blend=%u src=%u dst=%u\n",
                gPipelines.size(), entry.fixedFunction ? 1u : 0u, vsCode.size(), psCode.size(), call.stride,
                key.topology, attributes.size(), call.renderStates[7], call.renderStates[14], call.renderStates[22],
                call.renderStates[27], call.renderStates[19], call.renderStates[20]);
            auto inserted = gPipelines.emplace(key, entry);
            return &inserted.first->second;
        }

        bool UpdateDescriptors(PipelineEntry& entry, const DrawCall& call, const VkImageView textureViews[16],
                               uint32_t dynamicOffsets[2], VkDescriptorSet sets[2])
        {
            sets[0] = VK_NULL_HANDLE;
            sets[1] = VK_NULL_HANDLE;
            dynamicOffsets[0] = 0;
            dynamicOffsets[1] = 0;
            const bool hasUniforms = entry.dynamicUniforms[0] || entry.dynamicUniforms[1];
            if (hasUniforms)
            {
                const VkDeviceSize base = AlignUp(gConstantOffset, gConstantAlignment);
                if (base + 8192 > gConstantCapacity)
                {
                    std::fprintf(stderr, "[vk-diag] per-frame constant arena exhausted (%llu KiB)\n",
                        static_cast<unsigned long long>(gConstantCapacity / 1024));
                    return false;
                }
                std::memcpy(static_cast<char*>(gpConstantMapping) + base, call.vertexConstants, 4096);
                std::memcpy(static_cast<char*>(gpConstantMapping) + base + 4096, call.pixelConstants, 4096);
                gConstantOffset = base + 8192;
                dynamicOffsets[0] = static_cast<uint32_t>(base);
                dynamicOffsets[1] = static_cast<uint32_t>(base + 4096);
            }
            if (!entry.setMask) return true;
            for (uint32_t set = 0; set < 2; ++set)
            {
                if (!entry.layouts[set]) continue;
                VkDescriptorSetAllocateInfo allocate = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
                allocate.descriptorPool = gDescriptorPool;
                allocate.descriptorSetCount = 1;
                allocate.pSetLayouts = &entry.layouts[set];
                const VkResult result = vkAllocateDescriptorSets(gDevice, &allocate, &sets[set]);
                if (result != VK_SUCCESS)
                {
                    std::fprintf(stderr, "[vk-diag] descriptor allocation failed: result=%d\n", result);
                    return false;
                }
            }
            VkDescriptorBufferInfo vsInfo = {gConstantBuffer, 0, 4096};
            VkDescriptorBufferInfo psInfo = {gConstantBuffer, 0, 4096};
            std::vector<VkDescriptorImageInfo> imageInfos;
            imageInfos.reserve(entry.layoutResources.size());
            std::vector<VkWriteDescriptorSet> writes;
            for (const ReflectedResource& resource : entry.layoutResources)
            {
                if (resource.set >= 2 || !sets[resource.set]) continue;
                VkWriteDescriptorSet write = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
                write.dstSet = sets[resource.set];
                write.dstBinding = resource.binding;
                write.descriptorCount = 1;
                write.descriptorType = resource.type;
                write.pBufferInfo = resource.set == 1 ? &psInfo : &vsInfo;
                const uint32_t stage = resource.binding > 0 && resource.binding <= 16 ? resource.binding - 1 : 15;
                VkImageView imageView = textureViews[stage];
                if (imageView == gWhiteView && resource.imageDim == 2) imageView = gWhiteVolumeView;
                if (imageView == gWhiteView && resource.imageDim == 3) imageView = gWhiteCubeView;
                imageInfos.push_back({gFallbackSampler, imageView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL});
                write.pImageInfo = &imageInfos.back();
                writes.push_back(write);
            }
            if (!writes.empty())
                vkUpdateDescriptorSets(gDevice, static_cast<uint32_t>(writes.size()), writes.data(), 0, nullptr);
            return true;
        }

        bool BeginFrame(const float clearColor[4])
        {
            if (!gInitialized || gDeviceLost) return false;
            if (gFrameActive && gPassActive) return true;
            if (!gFrameActive)
            {
            if (gHasSubmission)
            {
                vkWaitForFences(gDevice, 1, &gFence, VK_TRUE, UINT64_MAX);
                vkResetFences(gDevice, 1, &gFence);
            }
            const VkResult acquired = vkAcquireNextImageKHR(gDevice, gSwapchain, UINT64_MAX, gSemaphore, VK_NULL_HANDLE, &gImageIndex);
            if (acquired != VK_SUCCESS && acquired != VK_SUBOPTIMAL_KHR) return false;
            ResetFrameArenas();
            vkResetCommandBuffer(gCommandBuffer, 0);
            VkCommandBufferBeginInfo begin = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
            begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
            if (vkBeginCommandBuffer(gCommandBuffer, &begin) != VK_SUCCESS) return false;
            VkImageMemoryBarrier barrier = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
            barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
            barrier.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
            barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            barrier.image = gImages[gImageIndex];
            barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            vkCmdPipelineBarrier(gCommandBuffer, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0, 0, nullptr, 0, nullptr, 1, &barrier);
            }
            VkClearValue clear = {};
            if (clearColor)
            {
                clear.color.float32[0] = clearColor[0];
                clear.color.float32[1] = clearColor[1];
                clear.color.float32[2] = clearColor[2];
                clear.color.float32[3] = clearColor[3];
            }
            else
            {
                clear.color.float32[0] = 0.025f;
                clear.color.float32[1] = 0.04f;
                clear.color.float32[2] = 0.08f;
                clear.color.float32[3] = 1.0f;
            }
            VkRenderPassBeginInfo pass = {VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
            pass.renderPass = gRenderPass;
            pass.framebuffer = gFramebuffers[gImageIndex];
            pass.renderArea.extent = gSwapchainExtent;
            pass.clearValueCount = 1;
            pass.pClearValues = &clear;
            gActivePipelineRenderPass = gRenderPass;
            if (gActiveTargetIdentity)
            {
                const auto target = gTextures.find(gActiveTargetIdentity);
                if (target == gTextures.end() || !target->second.renderTarget) return false;
                pass.renderPass = target->second.clearPass;
                pass.framebuffer = target->second.framebuffer;
                pass.renderArea.extent = {target->second.width, target->second.height};
                gActivePipelineRenderPass = target->second.clearPass;
            }
            vkCmdBeginRenderPass(gCommandBuffer, &pass, VK_SUBPASS_CONTENTS_INLINE);
            gFrameActive = true;
            gPassActive = true;
            return true;
        }
    }

    bool Initialize(HWND window)
    {
        if (gInitialized) return true;
        SDL_Window* sdlWindow = reinterpret_cast<SDL_Window*>(window);
        unsigned extensionCount = 0;
        const char* const* extensions = SDL_Vulkan_GetInstanceExtensions(&extensionCount);
        if (!extensions) return false;
        VkApplicationInfo application = {VK_STRUCTURE_TYPE_APPLICATION_INFO};
        application.pApplicationName = "Burnout Paradise";
        application.applicationVersion = VK_MAKE_VERSION(1, 0, 0);
        application.apiVersion = VK_API_VERSION_1_1;
        VkInstanceCreateInfo instanceCreate = {VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
        instanceCreate.pApplicationInfo = &application;
        instanceCreate.enabledExtensionCount = extensionCount;
        instanceCreate.ppEnabledExtensionNames = extensions;
        if (vkCreateInstance(&instanceCreate, nullptr, &gInstance) != VK_SUCCESS) return false;
        if (!SDL_Vulkan_CreateSurface(sdlWindow, gInstance, nullptr, &gSurface)) return false;

        uint32_t physicalCount = 0;
        vkEnumeratePhysicalDevices(gInstance, &physicalCount, nullptr);
        std::vector<VkPhysicalDevice> physicalDevices(physicalCount);
        vkEnumeratePhysicalDevices(gInstance, &physicalCount, physicalDevices.data());
        for (VkPhysicalDevice physical : physicalDevices)
        {
            uint32_t familyCount = 0;
            vkGetPhysicalDeviceQueueFamilyProperties(physical, &familyCount, nullptr);
            std::vector<VkQueueFamilyProperties> families(familyCount);
            vkGetPhysicalDeviceQueueFamilyProperties(physical, &familyCount, families.data());
            for (uint32_t family = 0; family < familyCount; ++family)
            {
                VkBool32 present = VK_FALSE;
                vkGetPhysicalDeviceSurfaceSupportKHR(physical, family, gSurface, &present);
                if ((families[family].queueFlags & VK_QUEUE_GRAPHICS_BIT) && present)
                {
                    gPhysicalDevice = physical;
                    gQueueFamily = family;
                    break;
                }
            }
            if (gPhysicalDevice) break;
        }
        if (!gPhysicalDevice) return false;
        VkPhysicalDeviceProperties physicalProperties;
        vkGetPhysicalDeviceProperties(gPhysicalDevice, &physicalProperties);
        gConstantAlignment = std::max<VkDeviceSize>(256, physicalProperties.limits.minUniformBufferOffsetAlignment);
        uint32_t deviceExtensionCount = 0;
        vkEnumerateDeviceExtensionProperties(gPhysicalDevice, nullptr, &deviceExtensionCount, nullptr);
        std::vector<VkExtensionProperties> availableDeviceExtensions(deviceExtensionCount);
        vkEnumerateDeviceExtensionProperties(gPhysicalDevice, nullptr, &deviceExtensionCount, availableDeviceExtensions.data());
        const bool hasMaintenance1 = std::any_of(availableDeviceExtensions.begin(), availableDeviceExtensions.end(),
            [](const VkExtensionProperties& extension) {
                return std::strcmp(extension.extensionName, VK_KHR_MAINTENANCE1_EXTENSION_NAME) == 0;
            });
        const bool hasMaintenance4 = std::any_of(availableDeviceExtensions.begin(), availableDeviceExtensions.end(),
            [](const VkExtensionProperties& extension) {
                return std::strcmp(extension.extensionName, "VK_KHR_maintenance4") == 0;
            });
        if (!hasMaintenance1 || !hasMaintenance4)
        {
            std::fprintf(stderr, "[vk-diag] VK_KHR_maintenance1 and VK_KHR_maintenance4 are required\n");
            return false;
        }
        const float priority = 1.0f;
        VkDeviceQueueCreateInfo queueCreate = {VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
        queueCreate.queueFamilyIndex = gQueueFamily;
        queueCreate.queueCount = 1;
        queueCreate.pQueuePriorities = &priority;
        const char* deviceExtensions[] = {VK_KHR_SWAPCHAIN_EXTENSION_NAME, VK_KHR_MAINTENANCE1_EXTENSION_NAME,
            "VK_KHR_maintenance4"};
        VkPhysicalDeviceMaintenance4Features maintenance4Features = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MAINTENANCE_4_FEATURES};
        maintenance4Features.maintenance4 = VK_TRUE;
        VkDeviceCreateInfo deviceCreate = {VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
        deviceCreate.pNext = &maintenance4Features;
        deviceCreate.queueCreateInfoCount = 1;
        deviceCreate.pQueueCreateInfos = &queueCreate;
        deviceCreate.enabledExtensionCount = 3;
        deviceCreate.ppEnabledExtensionNames = deviceExtensions;
        if (vkCreateDevice(gPhysicalDevice, &deviceCreate, nullptr, &gDevice) != VK_SUCCESS) return false;
        vkGetDeviceQueue(gDevice, gQueueFamily, 0, &gQueue);
        if (!CreateSwapchain(sdlWindow) || !CreateRenderPass()) return false;
        gActivePipelineRenderPass = gRenderPass;

        VkDescriptorPoolSize poolSizes[] = {
            {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 65536},
            {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 131072}};
        VkDescriptorPoolCreateInfo poolCreate = {VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        poolCreate.maxSets = 65536;
        poolCreate.poolSizeCount = 2;
        poolCreate.pPoolSizes = poolSizes;
        if (vkCreateDescriptorPool(gDevice, &poolCreate, nullptr, &gDescriptorPool) != VK_SUCCESS) return false;

        VkCommandPoolCreateInfo pool = {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        pool.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        pool.queueFamilyIndex = gQueueFamily;
        if (vkCreateCommandPool(gDevice, &pool, nullptr, &gCommandPool) != VK_SUCCESS) return false;
        VkCommandBufferAllocateInfo allocate = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        allocate.commandPool = gCommandPool;
        allocate.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        allocate.commandBufferCount = 1;
        if (vkAllocateCommandBuffers(gDevice, &allocate, &gCommandBuffer) != VK_SUCCESS) return false;
        VkFenceCreateInfo fence = {VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        if (vkCreateFence(gDevice, &fence, nullptr, &gFence) != VK_SUCCESS) return false;
        VkSemaphoreCreateInfo semaphore = {VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        if (vkCreateSemaphore(gDevice, &semaphore, nullptr, &gSemaphore) != VK_SUCCESS) return false;
        gConstantCapacity = 64 * 1024 * 1024;
        if (!CreateHostBuffer(gConstantCapacity, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
                              &gConstantBuffer, &gConstantMemory, &gpConstantMapping))
            return false;
        if (!EnsureFallbackSampler()) return false;
        gInitialized = true;
        return true;
    }

    void SetRenderTarget(const TextureBinding* target)
    {
        if (gPassActive)
        {
            vkCmdEndRenderPass(gCommandBuffer);
            gPassActive = false;
        }
        gActiveTargetIdentity = nullptr;
        gActivePipelineRenderPass = gRenderPass;
        if (target && EnsureRenderTarget(*target))
        {
            gActiveTargetIdentity = target->identity;
            gActivePipelineRenderPass = gTextures.find(target->identity)->second.clearPass;
        }
    }

    bool Clear(uint32_t color, bool clearColor)
    {
        ++gDiag.clears;
        const float clear[4] = {
            static_cast<float>((color >> 16) & 0xff) / 255.0f,
            static_cast<float>((color >> 8) & 0xff) / 255.0f,
            static_cast<float>(color & 0xff) / 255.0f,
            static_cast<float>((color >> 24) & 0xff) / 255.0f};
        if (gFrameActive && gPassActive)
        {
            VkClearAttachment attachment = {VK_IMAGE_ASPECT_COLOR_BIT, 0, {}};
            std::copy(std::begin(clear), std::end(clear), attachment.clearValue.color.float32);
            VkClearRect rect = {};
            rect.rect.extent = gSwapchainExtent;
            if (gActiveTargetIdentity)
            {
                const auto target = gTextures.find(gActiveTargetIdentity);
                if (target == gTextures.end()) return false;
                rect.rect.extent = {target->second.width, target->second.height};
            }
            rect.layerCount = 1;
            vkCmdClearAttachments(gCommandBuffer, 1, &attachment, 1, &rect);
            return true;
        }
        return BeginFrame(clear);
    }

    bool Draw(const DrawCall& call)
    {
        if (!gInitialized || gDeviceLost) return false;
        ++gDiag.drawAttempts;
        if (!call.data || !call.primitiveCount || !call.stride) return false;
        if (!gFrameActive && !BeginFrame(nullptr)) return false;
        const uint32_t vertexCount = call.primitiveType == D3DPT_TRIANGLELIST
            ? call.primitiveCount * 3 : call.primitiveType == D3DPT_TRIANGLESTRIP
            ? call.primitiveCount + 2 : call.primitiveCount + 1;
        const VkDeviceSize bytes = static_cast<VkDeviceSize>(vertexCount) * call.stride;
        VkBuffer upBuffer = VK_NULL_HANDLE;
        VkDeviceSize upOffset = 0;
        void* upMapping = nullptr;
        if (!AllocateUp(bytes, &upBuffer, &upOffset, &upMapping)) return false;
        std::memcpy(upMapping, call.data, bytes);

        VkImageView textureViews[16];
        for (uint32_t stage = 0; stage < 16; ++stage)
        {
            if (!EnsureTexture(call.textures[stage], &textureViews[stage]))
            {
                ResumeRenderPass();
                return false;
            }
        }
        ResumeRenderPass();

        PipelineEntry* entry = GetOrCreatePipeline(call, ConvertTopology(call.primitiveType));
        if (!entry) return false;
        uint32_t dynamicOffsets[2];
        VkDescriptorSet descriptorSets[2];
        if (!UpdateDescriptors(*entry, call, textureViews, dynamicOffsets, descriptorSets)) return false;
        vkCmdBindPipeline(gCommandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, entry->pipeline);
        if (entry->fixedFunction)
        {
            const float width = static_cast<float>(std::max<uint32_t>(1, call.viewport.Width));
            const float height = static_cast<float>(std::max<uint32_t>(1, call.viewport.Height));
            const float ffParams[8] = {2.0f / width, -2.0f / height, -1.0f, 1.0f,
                UsesScreenSpace(call) ? 1.0f : 0.0f, HasVertexColor(call) ? 1.0f : 0.0f, 0.0f, 0.0f};
            vkCmdPushConstants(gCommandBuffer, entry->layout, VK_SHADER_STAGE_VERTEX_BIT,
                0, sizeof(ffParams), ffParams);
        }
        for (uint32_t set = 0; set < 2; ++set)
            if (descriptorSets[set])
                vkCmdBindDescriptorSets(gCommandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, entry->layout,
                    set, 1, &descriptorSets[set], entry->dynamicUniforms[set], &dynamicOffsets[set]);
        vkCmdBindVertexBuffers(gCommandBuffer, 0, 1, &upBuffer, &upOffset);
        VkViewport viewport = {
            static_cast<float>(call.viewport.X),
            static_cast<float>(call.viewport.Y + call.viewport.Height),
            static_cast<float>(call.viewport.Width),
            -static_cast<float>(call.viewport.Height),
            call.viewport.MinZ, call.viewport.MaxZ};
        vkCmdSetViewport(gCommandBuffer, 0, 1, &viewport);
        VkRect2D scissor = {
            {call.scissor.left, call.scissor.top},
            {static_cast<uint32_t>(call.scissor.right - call.scissor.left),
             static_cast<uint32_t>(call.scissor.bottom - call.scissor.top)}};
        vkCmdSetScissor(gCommandBuffer, 0, 1, &scissor);
        vkCmdDraw(gCommandBuffer, vertexCount, 1, 0, 0);
        ++gDiag.drawRecorded;
        return true;
    }

    bool Present(const void* pixels, unsigned width, unsigned height)
    {
        if (!gInitialized || gDeviceLost) return false;
        if (gFrameActive)
        {
            if (gActiveTargetIdentity)
            {
                SetRenderTarget(nullptr);
                if (!BeginFrame(nullptr)) return false;
            }
            if (++gDiag.presentFrames % 300 == 0)
                std::fprintf(stderr, "[vk-diag] frames=%u clears=%u drawAttempts=%u drawRecorded=%u pipelineFailures=%u upChunks=%zu constantKiB=%llu\n",
                    gDiag.presentFrames, gDiag.clears, gDiag.drawAttempts, gDiag.drawRecorded, gDiag.pipelineFailures,
                    gUpChunks.size(), static_cast<unsigned long long>(gConstantOffset / 1024));
            if (gPassActive) vkCmdEndRenderPass(gCommandBuffer);
            gPassActive = false;
            VkImageMemoryBarrier barrier = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
            barrier.oldLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
            barrier.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
            barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            barrier.image = gImages[gImageIndex];
            barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            vkCmdPipelineBarrier(gCommandBuffer, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0, 0, nullptr, 0, nullptr, 0, nullptr);
            const VkResult endResult = vkEndCommandBuffer(gCommandBuffer);
            if (endResult != VK_SUCCESS) return FailFrame(endResult, "vkEndCommandBuffer");
            const VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
            VkSubmitInfo submit = {VK_STRUCTURE_TYPE_SUBMIT_INFO};
            submit.waitSemaphoreCount = 1;
            submit.pWaitSemaphores = &gSemaphore;
            submit.pWaitDstStageMask = &waitStage;
            submit.commandBufferCount = 1;
            submit.pCommandBuffers = &gCommandBuffer;
            const VkResult submitResult = vkQueueSubmit(gQueue, 1, &submit, gFence);
            if (submitResult != VK_SUCCESS) return FailFrame(submitResult, "vkQueueSubmit");
            gHasSubmission = true;
            gFrameActive = false;
            VkPresentInfoKHR present = {VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
            present.swapchainCount = 1;
            present.pSwapchains = &gSwapchain;
            present.pImageIndices = &gImageIndex;
            const VkResult result = vkQueuePresentKHR(gQueue, &present);
            if (result != VK_SUCCESS && result != VK_SUBOPTIMAL_KHR)
                return FailFrame(result, "vkQueuePresentKHR");
            return true;
        }
        const bool hasPixels = pixels && width && height;
        const VkDeviceSize uploadSize = static_cast<VkDeviceSize>(width) * height * 4;
        if (hasPixels && !PrepareUpload(uploadSize)) return false;
        if (hasPixels) std::memcpy(gpUploadMapping, pixels, uploadSize);
        if (gHasSubmission)
        {
            vkWaitForFences(gDevice, 1, &gFence, VK_TRUE, UINT64_MAX);
            vkResetFences(gDevice, 1, &gFence);
        }
        if (vkAcquireNextImageKHR(gDevice, gSwapchain, UINT64_MAX, gSemaphore, VK_NULL_HANDLE, &gImageIndex) != VK_SUCCESS) return false;
        vkResetCommandBuffer(gCommandBuffer, 0);
        VkCommandBufferBeginInfo begin = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        if (vkBeginCommandBuffer(gCommandBuffer, &begin) != VK_SUCCESS) return false;
        VkImageMemoryBarrier barrier = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.image = gImages[gImageIndex];
        barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        vkCmdPipelineBarrier(gCommandBuffer, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
            VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &barrier);
        const VkImageSubresourceRange range = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        if (hasPixels)
        {
            VkBufferImageCopy copy = {};
            copy.imageExtent = {width, height, 1};
            copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            vkCmdCopyBufferToImage(gCommandBuffer, gUploadBuffer, gImages[gImageIndex],
                VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
        }
        else
        {
            const VkClearColorValue clear = {{0.025f, 0.04f, 0.08f, 1.0f}};
            vkCmdClearColorImage(gCommandBuffer, gImages[gImageIndex], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &clear, 1, &range);
        }
        barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        barrier.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
        barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        barrier.dstAccessMask = 0;
        vkCmdPipelineBarrier(gCommandBuffer, VK_PIPELINE_STAGE_TRANSFER_BIT,
            VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0, 0, nullptr, 0, nullptr, 1, &barrier);
        const VkResult endResult = vkEndCommandBuffer(gCommandBuffer);
            if (endResult != VK_SUCCESS) return FailFrame(endResult, "vkEndCommandBuffer");
        const VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        VkSubmitInfo submit = {VK_STRUCTURE_TYPE_SUBMIT_INFO};
        submit.waitSemaphoreCount = 1;
        submit.pWaitSemaphores = &gSemaphore;
        submit.pWaitDstStageMask = &waitStage;
        submit.commandBufferCount = 1;
        submit.pCommandBuffers = &gCommandBuffer;
        const VkResult submitResult = vkQueueSubmit(gQueue, 1, &submit, gFence);
            if (submitResult != VK_SUCCESS) return FailFrame(submitResult, "vkQueueSubmit");
        gHasSubmission = true;
        VkPresentInfoKHR present = {VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
        present.swapchainCount = 1;
        present.pSwapchains = &gSwapchain;
        present.pImageIndices = &gImageIndex;
        const VkResult presentResult = vkQueuePresentKHR(gQueue, &present);
        if (presentResult != VK_SUCCESS && presentResult != VK_SUBOPTIMAL_KHR)
            return FailFrame(presentResult, "vkQueuePresentKHR");
        return true;
    }

    void ReleaseTexture(const void* identity)
    {
        if (!identity) return;
        const auto found = gTextures.find(identity);
        if (found == gTextures.end()) return;
        gRetiredTextures.push_back(found->second);
        gTextures.erase(found);
    }

    void Shutdown()
    {
        if (gDevice) vkDeviceWaitIdle(gDevice);
        for (auto& pair : gPipelines)
        {
            if (pair.second.pipeline) vkDestroyPipeline(gDevice, pair.second.pipeline, nullptr);
            if (pair.second.vertexModule) vkDestroyShaderModule(gDevice, pair.second.vertexModule, nullptr);
            if (pair.second.pixelModule) vkDestroyShaderModule(gDevice, pair.second.pixelModule, nullptr);
            if (pair.second.layout) vkDestroyPipelineLayout(gDevice, pair.second.layout, nullptr);
            for (VkDescriptorSetLayout layout : pair.second.layouts)
                if (layout) vkDestroyDescriptorSetLayout(gDevice, layout, nullptr);
        }
        gPipelines.clear();
        if (gEmptyLayout) vkDestroyDescriptorSetLayout(gDevice, gEmptyLayout, nullptr);
        gEmptyLayout = VK_NULL_HANDLE;
        if (gDescriptorPool) vkDestroyDescriptorPool(gDevice, gDescriptorPool, nullptr);
        gDescriptorPool = VK_NULL_HANDLE;
        for (auto& pair : gTextures) DestroyGpuTexture(pair.second);
        gTextures.clear();
        for (GpuTexture& texture : gRetiredTextures) DestroyGpuTexture(texture);
        gRetiredTextures.clear();
        if (gFallbackSampler) vkDestroySampler(gDevice, gFallbackSampler, nullptr);
        gFallbackSampler = VK_NULL_HANDLE;
        if (gWhiteView) vkDestroyImageView(gDevice, gWhiteView, nullptr);
        gWhiteView = VK_NULL_HANDLE;
        if (gWhiteImage) vkDestroyImage(gDevice, gWhiteImage, nullptr);
        gWhiteImage = VK_NULL_HANDLE;
        if (gWhiteMemory) vkFreeMemory(gDevice, gWhiteMemory, nullptr);
        gWhiteMemory = VK_NULL_HANDLE;
        if (gWhiteVolumeView) vkDestroyImageView(gDevice, gWhiteVolumeView, nullptr);
        gWhiteVolumeView = VK_NULL_HANDLE;
        if (gWhiteVolumeImage) vkDestroyImage(gDevice, gWhiteVolumeImage, nullptr);
        gWhiteVolumeImage = VK_NULL_HANDLE;
        if (gWhiteVolumeMemory) vkFreeMemory(gDevice, gWhiteVolumeMemory, nullptr);
        gWhiteVolumeMemory = VK_NULL_HANDLE;
        if (gWhiteCubeView) vkDestroyImageView(gDevice, gWhiteCubeView, nullptr);
        gWhiteCubeView = VK_NULL_HANDLE;
        if (gWhiteCubeImage) vkDestroyImage(gDevice, gWhiteCubeImage, nullptr);
        gWhiteCubeImage = VK_NULL_HANDLE;
        if (gWhiteCubeMemory) vkFreeMemory(gDevice, gWhiteCubeMemory, nullptr);
        gWhiteCubeMemory = VK_NULL_HANDLE;
        for (VkFramebuffer framebuffer : gFramebuffers) vkDestroyFramebuffer(gDevice, framebuffer, nullptr);
        gFramebuffers.clear();
        if (gLoadRenderPass) vkDestroyRenderPass(gDevice, gLoadRenderPass, nullptr);
        gLoadRenderPass = VK_NULL_HANDLE;
        if (gRenderPass) vkDestroyRenderPass(gDevice, gRenderPass, nullptr);
        gRenderPass = VK_NULL_HANDLE;
        for (HostBufferChunk& chunk : gUpChunks)
        {
            if (chunk.mapping) vkUnmapMemory(gDevice, chunk.memory);
            if (chunk.buffer) vkDestroyBuffer(gDevice, chunk.buffer, nullptr);
            if (chunk.memory) vkFreeMemory(gDevice, chunk.memory, nullptr);
        }
        gUpChunks.clear();
        gUpChunkIndex = 0;
        for (HostBufferChunk& chunk : gTransferChunks)
        {
            if (chunk.mapping) vkUnmapMemory(gDevice, chunk.memory);
            if (chunk.buffer) vkDestroyBuffer(gDevice, chunk.buffer, nullptr);
            if (chunk.memory) vkFreeMemory(gDevice, chunk.memory, nullptr);
        }
        gTransferChunks.clear();
        gTransferChunkIndex = 0;
        if (gpConstantMapping) vkUnmapMemory(gDevice, gConstantMemory);
        if (gConstantBuffer) vkDestroyBuffer(gDevice, gConstantBuffer, nullptr);
        if (gConstantMemory) vkFreeMemory(gDevice, gConstantMemory, nullptr);
        gpConstantMapping = nullptr;
        gConstantBuffer = VK_NULL_HANDLE;
        gConstantMemory = VK_NULL_HANDLE;
        gConstantCapacity = 0;
        gConstantOffset = 0;
        if (gpUploadMapping) vkUnmapMemory(gDevice, gUploadMemory);
        if (gUploadBuffer) vkDestroyBuffer(gDevice, gUploadBuffer, nullptr);
        if (gUploadMemory) vkFreeMemory(gDevice, gUploadMemory, nullptr);
        gpUploadMapping = nullptr;
        gUploadBuffer = VK_NULL_HANDLE;
        gUploadMemory = VK_NULL_HANDLE;
        gUploadCapacity = 0;
        for (VkImageView view : gImageViews) vkDestroyImageView(gDevice, view, nullptr);
        gImageViews.clear();
        if (gSwapchain) vkDestroySwapchainKHR(gDevice, gSwapchain, nullptr);
        if (gSemaphore) vkDestroySemaphore(gDevice, gSemaphore, nullptr);
        if (gFence) vkDestroyFence(gDevice, gFence, nullptr);
        if (gCommandPool) vkDestroyCommandPool(gDevice, gCommandPool, nullptr);
        if (gDevice) vkDestroyDevice(gDevice, nullptr);
        if (gSurface) vkDestroySurfaceKHR(gInstance, gSurface, nullptr);
        if (gInstance) vkDestroyInstance(gInstance, nullptr);
        gSwapchain = VK_NULL_HANDLE;
        gSurface = VK_NULL_HANDLE;
        gDevice = VK_NULL_HANDLE;
        gInstance = VK_NULL_HANDLE;
        gInitialized = false;
        gDeviceLost = false;
        gHasSubmission = false;
        gFrameActive = false;
        gPassActive = false;
    }
}
