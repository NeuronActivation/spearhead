#ifndef SPEARHEAD_MODEL_CONTEXT_HH
#define SPEARHEAD_MODEL_CONTEXT_HH

#include <vulkan/vulkan.h>

namespace spearhead
{

/// Vulkan handles every glTF model needs, bundled to keep constructors short.
struct ModelContext
{
    VkDevice device = VK_NULL_HANDLE;
    VkPhysicalDevice physicalDevice = VK_NULL_HANDLE;
    VkCommandPool commandPool = VK_NULL_HANDLE;
    VkQueue graphicsQueue = VK_NULL_HANDLE;
    VkDescriptorPool descriptorPool = VK_NULL_HANDLE;
    VkDescriptorSetLayout descriptorSetLayout = VK_NULL_HANDLE;
};

} // namespace spearhead

#endif
