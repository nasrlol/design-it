//- library

#if PLATFORM_APPLE && defined(VK_STATIC_MOLTENVK) && VK_STATIC_MOLTENVK
// NOTE: MoltenVK linked in. its vkGetInstanceProcAddr has the same name as our pointer, so
// reach it by its mach-o symbol instead.
extern "C" PFN_vkVoidFunction moltenvk_get_instance_proc_addr(VkInstance instance, const char *name) __asm__("_vkGetInstanceProcAddr");
#endif

internal void *vk_open_library(void)
{
#if PLATFORM_WINDOWS
	return (void *)LoadLibraryA("vulkan-1.dll");
#elif PLATFORM_LINUX
	void *library = dlopen("libvulkan.so.1", RTLD_NOW | RTLD_LOCAL);
	if(!library) library = dlopen("libvulkan.so", RTLD_NOW | RTLD_LOCAL);
	return library;
#elif PLATFORM_APPLE
	// NOTE: the sdk loader first (validation layers work through it), then MoltenVK directly,
	// next to the executable, in an .app's Frameworks, or wherever dyld looks
	const char *names[] = {"libvulkan.1.dylib", "libvulkan.dylib", "libMoltenVK.dylib",
	                       "@executable_path/libMoltenVK.dylib", "@executable_path/../Frameworks/libMoltenVK.dylib",
	                       "/usr/local/lib/libvulkan.1.dylib", "/opt/homebrew/lib/libvulkan.1.dylib",
	                       "/usr/local/lib/libMoltenVK.dylib", "/opt/homebrew/lib/libMoltenVK.dylib"};
	for(u32 index = 0; index < ArrayCount(names); ++index) {
		void *library = dlopen(names[index], RTLD_NOW | RTLD_LOCAL);
		if(library) return library;
	}
	return NULL;
#endif
}

internal void *vk_library_symbol(void *library, const char *name)
{
#if PLATFORM_WINDOWS
	return (void *)GetProcAddress((HMODULE)library, name);
#else
	return dlsym(library, name);
#endif
}

internal b32 vk_load_library(void)
{
	if(vkGetInstanceProcAddr) return true;

#if PLATFORM_APPLE && defined(VK_STATIC_MOLTENVK) && VK_STATIC_MOLTENVK
	vkGetInstanceProcAddr = (PFN_vkGetInstanceProcAddr)moltenvk_get_instance_proc_addr;
#else
	void *library = vk_open_library();
	if(!library) {
#if PLATFORM_WINDOWS
		snprintf(vk_loader_error, sizeof(vk_loader_error),
		         "vulkan-1.dll was not found.\n\ndesign-it draws with Vulkan. Install or update the graphics driver "
		         "for your GPU (NVIDIA, AMD or Intel); every current driver includes Vulkan.");
#elif PLATFORM_LINUX
		snprintf(vk_loader_error, sizeof(vk_loader_error),
		         "libvulkan.so.1 was not found.\n\ndesign-it draws with Vulkan. Install the Vulkan loader and your "
		         "driver's ICD (e.g. vulkan-loader + mesa-vulkan-drivers, or the NVIDIA driver).");
#else
		snprintf(vk_loader_error, sizeof(vk_loader_error),
		         "MoltenVK was not found.\n\nThis build expects libMoltenVK.dylib or the Vulkan SDK loader. "
		         "Use the single-file release build (MoltenVK linked in) or install the Vulkan SDK.");
#endif
		return false;
	}
	vkGetInstanceProcAddr = (PFN_vkGetInstanceProcAddr)vk_library_symbol(library, "vkGetInstanceProcAddr");
#endif
	if(!vkGetInstanceProcAddr) {
		snprintf(vk_loader_error, sizeof(vk_loader_error), "The Vulkan library has no vkGetInstanceProcAddr.");
		return false;
	}

#define VK_LOAD_GLOBAL(name) name = (PFN_##name)vkGetInstanceProcAddr(NULL, #name);
	VK_GLOBAL_FUNCTIONS(VK_LOAD_GLOBAL)
#undef VK_LOAD_GLOBAL
	if(!vkCreateInstance || !vkEnumerateInstanceExtensionProperties) {
		snprintf(vk_loader_error, sizeof(vk_loader_error), "The Vulkan library is missing vkCreateInstance.");
		return false;
	}
	return true;
}

internal b32 vk_load_instance(VkInstance instance)
{
	b32 ok = true;
#define VK_LOAD_INSTANCE(name)                                                  \
	name = (PFN_##name)vkGetInstanceProcAddr(instance, #name);                  \
	if(!name) {                                                                 \
		snprintf(vk_loader_error, sizeof(vk_loader_error), "Vulkan: missing %s", #name); \
		ok = false;                                                             \
	}
	VK_INSTANCE_FUNCTIONS(VK_LOAD_INSTANCE)
#undef VK_LOAD_INSTANCE
#define VK_LOAD_OPTIONAL(name) name = (PFN_##name)vkGetInstanceProcAddr(instance, #name);
	VK_INSTANCE_OPTIONAL_FUNCTIONS(VK_LOAD_OPTIONAL)
#undef VK_LOAD_OPTIONAL
	return ok;
}

internal b32 vk_load_device(VkDevice device)
{
	b32 ok = true;
#define VK_LOAD_DEVICE(name)                                                    \
	name = (PFN_##name)vkGetDeviceProcAddr(device, #name);                      \
	if(!name) {                                                                 \
		snprintf(vk_loader_error, sizeof(vk_loader_error), "Vulkan: missing %s", #name); \
		ok = false;                                                             \
	}
	VK_DEVICE_FUNCTIONS(VK_LOAD_DEVICE)
#undef VK_LOAD_DEVICE
#define VK_LOAD_FALLBACK(name)                                                  \
	name = (PFN_##name)vkGetDeviceProcAddr(device, #name);                      \
	if(!name) name = (PFN_##name)vkGetDeviceProcAddr(device, #name "KHR");      \
	if(!name) {                                                                 \
		snprintf(vk_loader_error, sizeof(vk_loader_error), "Vulkan: missing %s(KHR)", #name); \
		ok = false;                                                             \
	}
	VK_DEVICE_KHR_FALLBACK_FUNCTIONS(VK_LOAD_FALLBACK)
#undef VK_LOAD_FALLBACK
	return ok;
}
