#include "VulkanBackend.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>
#include <vulkan/vulkan.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <vector>

namespace VulkanBackend
{
    namespace
    {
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
        uint32_t gQueueFamily = 0;
        uint32_t gImageIndex = 0;
        VkFormat gFormat = VK_FORMAT_B8G8R8A8_UNORM;
        bool gInitialized = false;
        bool gHasSubmission = false;
        VkBuffer gUploadBuffer = VK_NULL_HANDLE;
        VkDeviceMemory gUploadMemory = VK_NULL_HANDLE;
        void* gpUploadMapping = nullptr;
        VkDeviceSize gUploadCapacity = 0;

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

            VkBufferCreateInfo buffer = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
            buffer.size = size;
            buffer.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
            buffer.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
            if (vkCreateBuffer(gDevice, &buffer, nullptr, &gUploadBuffer) != VK_SUCCESS) return false;
            VkMemoryRequirements requirements;
            vkGetBufferMemoryRequirements(gDevice, gUploadBuffer, &requirements);
            VkPhysicalDeviceMemoryProperties properties;
            vkGetPhysicalDeviceMemoryProperties(gPhysicalDevice, &properties);
            uint32_t memoryType = UINT32_MAX;
            const VkMemoryPropertyFlags wanted = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
            for (uint32_t index = 0; index < properties.memoryTypeCount; ++index)
            {
                if ((requirements.memoryTypeBits & (1u << index)) &&
                    (properties.memoryTypes[index].propertyFlags & wanted) == wanted)
                {
                    memoryType = index;
                    break;
                }
            }
            if (memoryType == UINT32_MAX) return false;
            VkMemoryAllocateInfo allocate = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
            allocate.allocationSize = requirements.size;
            allocate.memoryTypeIndex = memoryType;
            if (vkAllocateMemory(gDevice, &allocate, nullptr, &gUploadMemory) != VK_SUCCESS) return false;
            if (vkBindBufferMemory(gDevice, gUploadBuffer, gUploadMemory, 0) != VK_SUCCESS) return false;
            if (vkMapMemory(gDevice, gUploadMemory, 0, size, 0, &gpUploadMapping) != VK_SUCCESS) return false;
            gUploadCapacity = size;
            return true;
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
        application.apiVersion = VK_API_VERSION_1_0;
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
        const float priority = 1.0f;
        VkDeviceQueueCreateInfo queueCreate = {VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
        queueCreate.queueFamilyIndex = gQueueFamily;
        queueCreate.queueCount = 1;
        queueCreate.pQueuePriorities = &priority;
        const char* deviceExtensions[] = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};
        VkDeviceCreateInfo deviceCreate = {VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
        deviceCreate.queueCreateInfoCount = 1;
        deviceCreate.pQueueCreateInfos = &queueCreate;
        deviceCreate.enabledExtensionCount = 1;
        deviceCreate.ppEnabledExtensionNames = deviceExtensions;
        if (vkCreateDevice(gPhysicalDevice, &deviceCreate, nullptr, &gDevice) != VK_SUCCESS) return false;
        vkGetDeviceQueue(gDevice, gQueueFamily, 0, &gQueue);
        if (!CreateSwapchain(sdlWindow)) return false;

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
        gInitialized = true;
        return true;
    }

    bool Present(const void* pixels, unsigned width, unsigned height)
    {
        if (!gInitialized) return false;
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
        if (vkEndCommandBuffer(gCommandBuffer) != VK_SUCCESS) return false;
        const VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        VkSubmitInfo submit = {VK_STRUCTURE_TYPE_SUBMIT_INFO};
        submit.waitSemaphoreCount = 1;
        submit.pWaitSemaphores = &gSemaphore;
        submit.pWaitDstStageMask = &waitStage;
        submit.commandBufferCount = 1;
        submit.pCommandBuffers = &gCommandBuffer;
        if (vkQueueSubmit(gQueue, 1, &submit, gFence) != VK_SUCCESS) return false;
        gHasSubmission = true;
        VkPresentInfoKHR present = {VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
        present.swapchainCount = 1;
        present.pSwapchains = &gSwapchain;
        present.pImageIndices = &gImageIndex;
        return vkQueuePresentKHR(gQueue, &present) == VK_SUCCESS;
    }

    void Shutdown()
    {
        if (gDevice) vkDeviceWaitIdle(gDevice);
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
        gHasSubmission = false;
    }
}
