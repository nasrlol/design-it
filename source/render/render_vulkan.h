#ifndef RENDER_VULKAN_H
#define RENDER_VULKAN_H

// NOTE: vulkan 1.3, dynamic rendering + synchronization2, no render passes or framebuffers.
// one pipeline, one descriptor (the glyph atlas), one instanced draw per clip rect.
//
// per frame in flight: a command buffer, a fence, an acquire semaphore, a persistently mapped
// instance buffer and a staging buffer for atlas uploads. the cpu builds frame N+1 while the
// gpu still draws frame N. "render done" semaphores are per swapchain image, since the
// presentation engine holds on to them until that image comes back.

#define VK_FRAMES_IN_FLIGHT  2
#define VK_MAX_SWAPCHAIN_IMAGES 8

typedef struct VulkanFrame VulkanFrame;
struct VulkanFrame {
	VkCommandBuffer cmd;
	VkFence         fence;
	VkSemaphore     acquired;
	VkBuffer        instances;
	VkDeviceMemory  instances_memory;
	void           *instances_mapped;
	VkBuffer        staging;
	VkDeviceMemory  staging_memory;
	void           *staging_mapped;
};

typedef struct VulkanRenderer VulkanRenderer;
struct VulkanRenderer {
	VkInstance               instance;
	VkDebugUtilsMessengerEXT messenger;
	VkSurfaceKHR             surface;
	b32                      portability; // MoltenVK: VK_KHR_portability_subset device
	VkPhysicalDevice         gpu;
	VkDevice                 device;
	VkQueue                  queue;
	u32                      queue_family;
	VkPhysicalDeviceMemoryProperties memory;

	VkSwapchainKHR              swapchain;
	VkFormat                    format;
	VkColorSpaceKHR             color_space;
	VkCompositeAlphaFlagBitsKHR composite_alpha;
	VkPresentModeKHR            present_mode;
	VkExtent2D                  extent;
	u32                         image_count;
	VkImage                     images[VK_MAX_SWAPCHAIN_IMAGES];
	VkImageView                 views[VK_MAX_SWAPCHAIN_IMAGES];
	VkSemaphore                 rendered[VK_MAX_SWAPCHAIN_IMAGES];
	b32                         swapchain_dirty;
	b32                         transparent; // compositor blends our alpha (rounded corners)

	VkCommandPool pool;
	VulkanFrame   frames[VK_FRAMES_IN_FLIGHT];
	u32           frame_index;

	VkDescriptorSetLayout set_layout;
	VkDescriptorPool      descriptor_pool;
	VkDescriptorSet       descriptor_set;
	VkPipelineLayout      pipeline_layout;
	VkPipeline            pipeline;

	//- debug capture (--screenshot): read the next frame back and write it as a ppm
	const char    *capture_path;
	b32            captured;
	b32            can_capture;
	b32            headless;          // VK_SURFACE_SOURCE_NONE: images[0] is an offscreen image, nothing is presented
	VkDeviceMemory offscreen_memory;
	VkBuffer       readback;
	VkDeviceMemory readback_memory;
	void          *readback_mapped;
	u64            readback_size;
	//- in memory capture (png export): set capture_request, after vk_render capture_ready says
	// readback_mapped holds capture_width x capture_height pixels, bgra when capture_bgra
	b32            capture_request;
	b32            capture_ready;
	b32            capture_bgra;
	u32            capture_width;
	u32            capture_height;

	//- profiling
	f32 wait_ms;     // fence: waiting for the gpu to finish the frame before last
	f32 acquire_ms;
	f32 record_ms;
	f32 submit_ms;   // submit + present
	u64 gpu_bytes;   // every buffer / image we allocated
	u32 batches;     // draw calls last frame

	VkImage        atlas;
	VkDeviceMemory atlas_memory;
	VkImageView    atlas_view;
	VkSampler      sampler;
	b32            atlas_ready;
};

internal b32  vk_init(VulkanRenderer *renderer, VulkanSurfaceSource source, u32 width, u32 height);
internal void vk_resize(VulkanRenderer *renderer, u32 width, u32 height);
internal DrawInstance *vk_frame_begin(VulkanRenderer *renderer); // waits for the frame slot, returns its mapped instance buffer
internal b32  vk_render(VulkanRenderer *renderer, DrawList *list, FontSystem *fonts, u32 clear_rgba);
internal void vk_shutdown(VulkanRenderer *renderer);

#endif // RENDER_VULKAN_H
