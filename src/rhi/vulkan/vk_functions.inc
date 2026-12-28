/* The Vulkan entry points the backend calls, by the level they are found at.
 * Each list is an X macro: TB_VK_PROC(returns, name, arguments). Global
 * functions come from vkGetInstanceProcAddr with no instance, instance
 * functions with the instance, device functions from vkGetDeviceProcAddr.
 * TB_VK_OPTIONAL marks those an extension or a layer supplies, which may be
 * missing. */
#ifndef TB_VK_OPTIONAL
#define TB_VK_OPTIONAL TB_VK_PROC
#endif

#ifdef TB_VK_GLOBAL_FUNCTIONS
TB_VK_PROC(VkResult, vkCreateInstance,
           (const VkInstanceCreateInfo *, const void *, VkInstance *))
TB_VK_PROC(VkResult, vkEnumerateInstanceExtensionProperties,
           (const char *, uint32_t *, VkExtensionProperties *))
TB_VK_PROC(VkResult, vkEnumerateInstanceLayerProperties, (uint32_t *, VkLayerProperties *))
TB_VK_OPTIONAL(VkResult, vkEnumerateInstanceVersion, (uint32_t *))
#endif

#ifdef TB_VK_INSTANCE_FUNCTIONS
TB_VK_PROC(void, vkDestroyInstance, (VkInstance, const void *))
TB_VK_PROC(VkResult, vkEnumeratePhysicalDevices, (VkInstance, uint32_t *, VkPhysicalDevice *))
TB_VK_PROC(void, vkGetPhysicalDeviceProperties2, (VkPhysicalDevice, VkPhysicalDeviceProperties2 *))
TB_VK_PROC(void, vkGetPhysicalDeviceFeatures2, (VkPhysicalDevice, VkPhysicalDeviceFeatures2 *))
TB_VK_PROC(void, vkGetPhysicalDeviceQueueFamilyProperties,
           (VkPhysicalDevice, uint32_t *, VkQueueFamilyProperties *))
TB_VK_PROC(void, vkGetPhysicalDeviceMemoryProperties,
           (VkPhysicalDevice, VkPhysicalDeviceMemoryProperties *))
TB_VK_PROC(void, vkGetPhysicalDeviceFormatProperties,
           (VkPhysicalDevice, VkFormat, VkFormatProperties *))
TB_VK_PROC(VkResult, vkEnumerateDeviceExtensionProperties,
           (VkPhysicalDevice, const char *, uint32_t *, VkExtensionProperties *))
TB_VK_PROC(VkResult, vkCreateDevice,
           (VkPhysicalDevice, const VkDeviceCreateInfo *, const void *, VkDevice *))
TB_VK_PROC(PFN_vkVoidFunction, vkGetDeviceProcAddr, (VkDevice, const char *))
TB_VK_OPTIONAL(void, vkDestroySurfaceKHR, (VkInstance, VkSurfaceKHR, const void *))
TB_VK_OPTIONAL(VkResult, vkGetPhysicalDeviceSurfaceSupportKHR,
               (VkPhysicalDevice, uint32_t, VkSurfaceKHR, VkBool32 *))
TB_VK_OPTIONAL(VkResult, vkGetPhysicalDeviceSurfaceCapabilitiesKHR,
               (VkPhysicalDevice, VkSurfaceKHR, VkSurfaceCapabilitiesKHR *))
TB_VK_OPTIONAL(VkResult, vkGetPhysicalDeviceSurfaceFormatsKHR,
               (VkPhysicalDevice, VkSurfaceKHR, uint32_t *, VkSurfaceFormatKHR *))
TB_VK_OPTIONAL(VkResult, vkGetPhysicalDeviceSurfacePresentModesKHR,
               (VkPhysicalDevice, VkSurfaceKHR, uint32_t *, uint32_t *))
TB_VK_OPTIONAL(VkResult, vkCreateWin32SurfaceKHR,
               (VkInstance, const VkWin32SurfaceCreateInfoKHR *, const void *, VkSurfaceKHR *))
TB_VK_OPTIONAL(VkResult, vkCreateXlibSurfaceKHR,
               (VkInstance, const VkXlibSurfaceCreateInfoKHR *, const void *, VkSurfaceKHR *))
TB_VK_OPTIONAL(VkResult, vkCreateWaylandSurfaceKHR,
               (VkInstance, const VkWaylandSurfaceCreateInfoKHR *, const void *, VkSurfaceKHR *))
TB_VK_OPTIONAL(VkResult, vkCreateDebugUtilsMessengerEXT,
               (VkInstance, const VkDebugUtilsMessengerCreateInfoEXT *, const void *,
                VkDebugUtilsMessengerEXT *))
TB_VK_OPTIONAL(void, vkDestroyDebugUtilsMessengerEXT,
               (VkInstance, VkDebugUtilsMessengerEXT, const void *))
TB_VK_OPTIONAL(VkResult, vkSetDebugUtilsObjectNameEXT,
               (VkDevice, const VkDebugUtilsObjectNameInfoEXT *))
TB_VK_OPTIONAL(void, vkCmdBeginDebugUtilsLabelEXT, (VkCommandBuffer, const VkDebugUtilsLabelEXT *))
TB_VK_OPTIONAL(void, vkCmdEndDebugUtilsLabelEXT, (VkCommandBuffer))
#endif

#ifdef TB_VK_DEVICE_FUNCTIONS
TB_VK_PROC(void, vkDestroyDevice, (VkDevice, const void *))
TB_VK_PROC(void, vkGetDeviceQueue, (VkDevice, uint32_t, uint32_t, VkQueue *))
TB_VK_PROC(VkResult, vkQueueSubmit2, (VkQueue, uint32_t, const VkSubmitInfo2 *, VkFence))
TB_VK_PROC(VkResult, vkQueueWaitIdle, (VkQueue))
TB_VK_PROC(VkResult, vkDeviceWaitIdle, (VkDevice))
TB_VK_PROC(VkResult, vkAllocateMemory,
           (VkDevice, const VkMemoryAllocateInfo *, const void *, VkDeviceMemory *))
TB_VK_PROC(void, vkFreeMemory, (VkDevice, VkDeviceMemory, const void *))
TB_VK_PROC(VkResult, vkMapMemory,
           (VkDevice, VkDeviceMemory, VkDeviceSize, VkDeviceSize, VkFlags, void **))
TB_VK_PROC(void, vkUnmapMemory, (VkDevice, VkDeviceMemory))
TB_VK_PROC(VkResult, vkCreateBuffer, (VkDevice, const VkBufferCreateInfo *, const void *, VkBuffer *))
TB_VK_PROC(void, vkDestroyBuffer, (VkDevice, VkBuffer, const void *))
TB_VK_PROC(void, vkGetBufferMemoryRequirements, (VkDevice, VkBuffer, VkMemoryRequirements *))
TB_VK_PROC(VkResult, vkBindBufferMemory, (VkDevice, VkBuffer, VkDeviceMemory, VkDeviceSize))
TB_VK_PROC(VkResult, vkCreateImage, (VkDevice, const VkImageCreateInfo *, const void *, VkImage *))
TB_VK_PROC(void, vkDestroyImage, (VkDevice, VkImage, const void *))
TB_VK_PROC(void, vkGetImageMemoryRequirements, (VkDevice, VkImage, VkMemoryRequirements *))
TB_VK_PROC(VkResult, vkBindImageMemory, (VkDevice, VkImage, VkDeviceMemory, VkDeviceSize))
TB_VK_PROC(VkResult, vkCreateImageView,
           (VkDevice, const VkImageViewCreateInfo *, const void *, VkImageView *))
TB_VK_PROC(void, vkDestroyImageView, (VkDevice, VkImageView, const void *))
TB_VK_PROC(VkResult, vkCreateSampler,
           (VkDevice, const VkSamplerCreateInfo *, const void *, VkSampler *))
TB_VK_PROC(void, vkDestroySampler, (VkDevice, VkSampler, const void *))
TB_VK_PROC(VkResult, vkCreateShaderModule,
           (VkDevice, const VkShaderModuleCreateInfo *, const void *, VkShaderModule *))
TB_VK_PROC(void, vkDestroyShaderModule, (VkDevice, VkShaderModule, const void *))
TB_VK_PROC(VkResult, vkCreateDescriptorSetLayout,
           (VkDevice, const VkDescriptorSetLayoutCreateInfo *, const void *,
            VkDescriptorSetLayout *))
TB_VK_PROC(void, vkDestroyDescriptorSetLayout, (VkDevice, VkDescriptorSetLayout, const void *))
TB_VK_PROC(VkResult, vkCreatePipelineLayout,
           (VkDevice, const VkPipelineLayoutCreateInfo *, const void *, VkPipelineLayout *))
TB_VK_PROC(void, vkDestroyPipelineLayout, (VkDevice, VkPipelineLayout, const void *))
TB_VK_PROC(VkResult, vkCreateDescriptorPool,
           (VkDevice, const VkDescriptorPoolCreateInfo *, const void *, VkDescriptorPool *))
TB_VK_PROC(void, vkDestroyDescriptorPool, (VkDevice, VkDescriptorPool, const void *))
TB_VK_PROC(VkResult, vkResetDescriptorPool, (VkDevice, VkDescriptorPool, VkFlags))
TB_VK_PROC(VkResult, vkAllocateDescriptorSets,
           (VkDevice, const VkDescriptorSetAllocateInfo *, VkDescriptorSet *))
TB_VK_PROC(void, vkUpdateDescriptorSets,
           (VkDevice, uint32_t, const VkWriteDescriptorSet *, uint32_t, const void *))
TB_VK_PROC(VkResult, vkCreateGraphicsPipelines,
           (VkDevice, VkPipelineCache, uint32_t, const VkGraphicsPipelineCreateInfo *,
            const void *, VkPipeline *))
TB_VK_PROC(VkResult, vkCreateComputePipelines,
           (VkDevice, VkPipelineCache, uint32_t, const VkComputePipelineCreateInfo *,
            const void *, VkPipeline *))
TB_VK_PROC(void, vkDestroyPipeline, (VkDevice, VkPipeline, const void *))
TB_VK_PROC(VkResult, vkCreateCommandPool,
           (VkDevice, const VkCommandPoolCreateInfo *, const void *, VkCommandPool *))
TB_VK_PROC(void, vkDestroyCommandPool, (VkDevice, VkCommandPool, const void *))
TB_VK_PROC(VkResult, vkResetCommandPool, (VkDevice, VkCommandPool, VkFlags))
TB_VK_PROC(VkResult, vkAllocateCommandBuffers,
           (VkDevice, const VkCommandBufferAllocateInfo *, VkCommandBuffer *))
TB_VK_PROC(VkResult, vkBeginCommandBuffer, (VkCommandBuffer, const VkCommandBufferBeginInfo *))
TB_VK_PROC(VkResult, vkEndCommandBuffer, (VkCommandBuffer))
TB_VK_PROC(VkResult, vkCreateSemaphore,
           (VkDevice, const VkSemaphoreCreateInfo *, const void *, VkSemaphore *))
TB_VK_PROC(void, vkDestroySemaphore, (VkDevice, VkSemaphore, const void *))
TB_VK_PROC(VkResult, vkGetSemaphoreCounterValue, (VkDevice, VkSemaphore, uint64_t *))
TB_VK_PROC(VkResult, vkWaitSemaphores, (VkDevice, const VkSemaphoreWaitInfo *, uint64_t))
TB_VK_PROC(VkResult, vkCreateFence, (VkDevice, const VkFenceCreateInfo *, const void *, VkFence *))
TB_VK_PROC(void, vkDestroyFence, (VkDevice, VkFence, const void *))
TB_VK_PROC(VkResult, vkWaitForFences, (VkDevice, uint32_t, const VkFence *, VkBool32, uint64_t))
TB_VK_PROC(VkResult, vkResetFences, (VkDevice, uint32_t, const VkFence *))
TB_VK_PROC(VkResult, vkCreateQueryPool,
           (VkDevice, const VkQueryPoolCreateInfo *, const void *, VkQueryPool *))
TB_VK_PROC(void, vkDestroyQueryPool, (VkDevice, VkQueryPool, const void *))
TB_VK_PROC(void, vkCmdResetQueryPool, (VkCommandBuffer, VkQueryPool, uint32_t, uint32_t))
TB_VK_PROC(void, vkCmdWriteTimestamp2, (VkCommandBuffer, VkFlags64, VkQueryPool, uint32_t))
TB_VK_PROC(void, vkCmdCopyQueryPoolResults,
           (VkCommandBuffer, VkQueryPool, uint32_t, uint32_t, VkBuffer, VkDeviceSize, VkDeviceSize,
            VkFlags))
TB_VK_PROC(void, vkCmdPipelineBarrier2, (VkCommandBuffer, const VkDependencyInfo *))
TB_VK_PROC(void, vkCmdBeginRendering, (VkCommandBuffer, const VkRenderingInfo *))
TB_VK_PROC(void, vkCmdEndRendering, (VkCommandBuffer))
TB_VK_PROC(void, vkCmdSetViewport, (VkCommandBuffer, uint32_t, uint32_t, const VkViewport *))
TB_VK_PROC(void, vkCmdSetScissor, (VkCommandBuffer, uint32_t, uint32_t, const VkRect2D *))
TB_VK_PROC(void, vkCmdBindPipeline, (VkCommandBuffer, uint32_t, VkPipeline))
TB_VK_PROC(void, vkCmdBindDescriptorSets,
           (VkCommandBuffer, uint32_t, VkPipelineLayout, uint32_t, uint32_t,
            const VkDescriptorSet *, uint32_t, const uint32_t *))
TB_VK_PROC(void, vkCmdPushConstants,
           (VkCommandBuffer, VkPipelineLayout, VkFlags, uint32_t, uint32_t, const void *))
TB_VK_PROC(void, vkCmdBindVertexBuffers,
           (VkCommandBuffer, uint32_t, uint32_t, const VkBuffer *, const VkDeviceSize *))
TB_VK_PROC(void, vkCmdBindIndexBuffer, (VkCommandBuffer, VkBuffer, VkDeviceSize, uint32_t))
TB_VK_PROC(void, vkCmdDraw, (VkCommandBuffer, uint32_t, uint32_t, uint32_t, uint32_t))
TB_VK_PROC(void, vkCmdDrawIndexed,
           (VkCommandBuffer, uint32_t, uint32_t, uint32_t, int32_t, uint32_t))
TB_VK_PROC(void, vkCmdDispatch, (VkCommandBuffer, uint32_t, uint32_t, uint32_t))
TB_VK_PROC(void, vkCmdCopyBuffer,
           (VkCommandBuffer, VkBuffer, VkBuffer, uint32_t, const VkBufferCopy *))
TB_VK_PROC(void, vkCmdCopyBufferToImage,
           (VkCommandBuffer, VkBuffer, VkImage, VkImageLayout, uint32_t,
            const VkBufferImageCopy *))
TB_VK_PROC(void, vkCmdCopyImageToBuffer,
           (VkCommandBuffer, VkImage, VkImageLayout, VkBuffer, uint32_t,
            const VkBufferImageCopy *))
TB_VK_PROC(void, vkCmdBlitImage,
           (VkCommandBuffer, VkImage, VkImageLayout, VkImage, VkImageLayout, uint32_t,
            const VkImageBlit *, uint32_t))
TB_VK_PROC(VkDeviceAddress, vkGetBufferDeviceAddress,
           (VkDevice, const VkBufferDeviceAddressInfo *))
TB_VK_OPTIONAL(void, vkGetAccelerationStructureBuildSizesKHR,
               (VkDevice, uint32_t, const VkAccelerationStructureBuildGeometryInfoKHR *,
                const uint32_t *, VkAccelerationStructureBuildSizesInfoKHR *))
TB_VK_OPTIONAL(VkResult, vkCreateAccelerationStructureKHR,
               (VkDevice, const VkAccelerationStructureCreateInfoKHR *, const void *,
                VkAccelerationStructureKHR *))
TB_VK_OPTIONAL(void, vkDestroyAccelerationStructureKHR,
               (VkDevice, VkAccelerationStructureKHR, const void *))
TB_VK_OPTIONAL(VkDeviceAddress, vkGetAccelerationStructureDeviceAddressKHR,
               (VkDevice, const VkAccelerationStructureDeviceAddressInfoKHR *))
TB_VK_OPTIONAL(void, vkCmdBuildAccelerationStructuresKHR,
               (VkCommandBuffer, uint32_t, const VkAccelerationStructureBuildGeometryInfoKHR *,
                const VkAccelerationStructureBuildRangeInfoKHR *const *))
TB_VK_OPTIONAL(VkResult, vkCreateSwapchainKHR,
               (VkDevice, const VkSwapchainCreateInfoKHR *, const void *, VkSwapchainKHR *))
TB_VK_OPTIONAL(void, vkDestroySwapchainKHR, (VkDevice, VkSwapchainKHR, const void *))
TB_VK_OPTIONAL(VkResult, vkGetSwapchainImagesKHR, (VkDevice, VkSwapchainKHR, uint32_t *, VkImage *))
TB_VK_OPTIONAL(VkResult, vkAcquireNextImageKHR,
               (VkDevice, VkSwapchainKHR, uint64_t, VkSemaphore, VkFence, uint32_t *))
TB_VK_OPTIONAL(VkResult, vkQueuePresentKHR, (VkQueue, const VkPresentInfoKHR *))
#endif

#undef TB_VK_OPTIONAL
