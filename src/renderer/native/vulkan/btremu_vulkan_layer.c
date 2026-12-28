// VK_LAYER_BTREMU_compositor: BTREmu's bezels and shaders for Vulkan emulators on Linux, drawn into the
// emulator's own swapchain image at present (btremu_vulkan_core.btrc). No window of BTREmu's is
// involved, so focus, keyboard, pads and mouse stay the emulator's. The shared image's memory is
// exported as a file descriptor and imported by a surfaceless EGL context
// (GL_EXT_memory_object_fd). A device without external memory, or a missing GL import, presents
// unchanged.
#include <vulkan/vk_layer.h>
#include <EGL/egl.h>

struct BtrEmuLayerCreateInfo {  // VkLayerInstanceCreateInfo and VkLayerDeviceCreateInfo: untagged in vk_layer.h, one pointer-sized union
	int sType;
	const void* pNext;
	int role;  // VkLayerFunction
	void* data;  // the link (VK_LAYER_LINK_INFO) or the loader-data callback (VK_LOADER_DATA_CALLBACK)
};

struct BtrEmuVulkanEglState {  // one surfaceless OpenGL context for every composition in the process
	bool attempted;
	bool ready;
	void* display;
	void* context;
	void* previousDisplay;
	void* previousDrawSurface;
	void* previousReadSurface;
	void* previousContext;
	void* (*getProc)(const char*);
	void (*createMemoryObjects)(int, unsigned int*);
	void (*deleteMemoryObjects)(int, unsigned int*);
	void (*memoryObjectParameter)(unsigned int, int, const int*);
	void (*importMemoryFd)(unsigned int, uint64_t, unsigned int, int);
	void (*textureStorageMemory)(unsigned int, int, unsigned int, int, int, unsigned int, uint64_t);
	void (*generateTextures)(int, unsigned int*);
	void (*deleteTextures)(int, const unsigned int*);
	void (*bindTexture)(unsigned int, unsigned int);
	void (*textureParameter)(unsigned int, unsigned int, int);
	void (*generateFramebuffers)(int, unsigned int*);
	void (*deleteFramebuffers)(int, const unsigned int*);
	void (*bindFramebuffer)(unsigned int, unsigned int);
	void (*framebufferTexture)(unsigned int, unsigned int, unsigned int, unsigned int, int);
	unsigned int (*framebufferStatus)(unsigned int);
	void (*finish)(void);
	void (*flush)(void);
	void (*disable)(unsigned int);
	void (*generateSemaphores)(int, unsigned int*);  // GL_EXT_semaphore_fd: OpenGL waits on and signals Vulkan's semaphores
	void (*deleteSemaphores)(int, const unsigned int*);
	void (*importSemaphoreFd)(unsigned int, unsigned int, int);
	void (*waitSemaphore)(unsigned int, unsigned int, const unsigned int*, unsigned int, const unsigned int*, const unsigned int*);
	void (*signalSemaphore)(unsigned int, unsigned int, const unsigned int*, unsigned int, const unsigned int*, const unsigned int*);
};

struct BtrEmuVulkanEglState BtrEmuVulkanEgl;


/* BTREMU_STRUCT_FWDS */
struct BtrEmuVulkanDevice;
struct BtrEmuVulkanSwapchain;
struct VkDeviceCreateInfo;
struct VkDeviceQueueInfo2;
struct VkInstanceCreateInfo;
struct VkPresentInfoKHR;
struct VkSwapchainCreateInfoKHR;
/* BTREMU_PROTOS */
void* BtrEmuVulkanLinux_glProc(const char* name);
bool BtrEmuVulkanLinux_start(void);
void BtrEmuVulkanLinux_restore(void);
void BtrEmuVulkanLinux_current(void);
void BtrEmuVulkanLinux_finish(void);
bool BtrEmuVulkanLinux_importSemaphores(int toGl, int fromGl, unsigned int* glToGl, unsigned int* glFromGl);
void BtrEmuVulkanLinux_waitGl(unsigned int semaphore, unsigned int texture);
void BtrEmuVulkanLinux_signalGl(unsigned int semaphore, unsigned int texture);
void BtrEmuVulkanLinux_deleteGlSemaphore(unsigned int semaphore);
int BtrEmuVulkanLinux_sharedFormat(int swapchainFormat);
bool BtrEmuVulkanLinux_share(struct BtrEmuVulkanDevice* device, struct BtrEmuVulkanSwapchain* swapchain);
void BtrEmuVulkanLinux_unshare(struct BtrEmuVulkanDevice* device, struct BtrEmuVulkanSwapchain* swapchain);
void BtrEmuVulkanLinux_install(void);
int btremu_vkCreateInstance(const struct VkInstanceCreateInfo* create, const void* allocator, void** result);
void btremu_vkDestroyInstance(void* instance, const void* allocator);
int btremu_vkCreateDevice(void* physical, const struct VkDeviceCreateInfo* create, const void* allocator, void** result);
void btremu_vkDestroyDevice(void* device, const void* allocator);
void btremu_vkGetDeviceQueue(void* device, uint32_t family, uint32_t index, void** queue);
void btremu_vkGetDeviceQueue2(void* device, const struct VkDeviceQueueInfo2* info, void** queue);
int btremu_vkCreateSwapchainKHR(void* device, const struct VkSwapchainCreateInfoKHR* create, const void* allocator, void** result);
void btremu_vkDestroySwapchainKHR(void* device, void* swapchain, const void* allocator);
int btremu_vkQueuePresentKHR(void* queue, const struct VkPresentInfoKHR* info);
int btremu_touch_unmap(float x, float y, int clamp, float* emulatorX, float* emulatorY);
void btremu_pointer_sample(float pointerX, float pointerY, int pressed, int inside);

void* BtrEmuVulkanLinux_glProc(const char* name) { return BtrEmuVulkanEgl.getProc(name); }


bool BtrEmuVulkanLinux_start(void) {
		if (BtrEmuVulkanEgl.attempted) { return BtrEmuVulkanEgl.ready; }
		BtrEmuVulkanEgl.attempted = true;
		BtrEmuVulkanCore_bind(&BtrEmuVulkanEgl.getProc, dlsym(RTLD_DEFAULT, "eglGetProcAddress"));
		if (BtrEmuVulkanEgl.getProc == NULL) { return false; }
		void* (*platformDisplay)(unsigned int, void*, const int*);
		BtrEmuVulkanCore_bind(&platformDisplay, BtrEmuVulkanEgl.getProc("eglGetPlatformDisplayEXT"));
		void* display = NULL;
		if (platformDisplay != NULL) { display = platformDisplay(0x31DDu, NULL, NULL); }  // EGL_PLATFORM_SURFACELESS_MESA
		if (display == NULL || eglInitialize(display, NULL, NULL) == 0u) {
			display = (void*)eglGetDisplay(NULL);  // EGL_DEFAULT_DISPLAY
			if (display == NULL || eglInitialize(display, NULL, NULL) == 0u) { return false; }
		}
		eglBindAPI(0x30A2u);  // EGL_OPENGL_API
		int attributes[8];
		attributes[0] = 0x3098; attributes[1] = 4;  // EGL_CONTEXT_MAJOR_VERSION
		attributes[2] = 0x30FB; attributes[3] = 1;  // EGL_CONTEXT_MINOR_VERSION
		attributes[4] = 0x30FD; attributes[5] = 1;  // EGL_CONTEXT_OPENGL_PROFILE_MASK: core
		attributes[6] = 0x3038; attributes[7] = 0;  // EGL_NONE
		void* context = (void*)eglCreateContext(display, NULL, NULL, attributes);
		if (context == NULL) { return false; }
		BtrEmuVulkanEgl.display = display;
		BtrEmuVulkanEgl.context = context;
		BtrEmuVulkanCore_bind(&BtrEmuVulkanEgl.createMemoryObjects, BtrEmuVulkanLinux_glProc("glCreateMemoryObjectsEXT"));
		BtrEmuVulkanCore_bind(&BtrEmuVulkanEgl.deleteMemoryObjects, BtrEmuVulkanLinux_glProc("glDeleteMemoryObjectsEXT"));
		BtrEmuVulkanCore_bind(&BtrEmuVulkanEgl.memoryObjectParameter, BtrEmuVulkanLinux_glProc("glMemoryObjectParameterivEXT"));
		BtrEmuVulkanCore_bind(&BtrEmuVulkanEgl.importMemoryFd, BtrEmuVulkanLinux_glProc("glImportMemoryFdEXT"));
		BtrEmuVulkanCore_bind(&BtrEmuVulkanEgl.textureStorageMemory, BtrEmuVulkanLinux_glProc("glTexStorageMem2DEXT"));
		BtrEmuVulkanCore_bind(&BtrEmuVulkanEgl.generateTextures, BtrEmuVulkanLinux_glProc("glGenTextures"));
		BtrEmuVulkanCore_bind(&BtrEmuVulkanEgl.deleteTextures, BtrEmuVulkanLinux_glProc("glDeleteTextures"));
		BtrEmuVulkanCore_bind(&BtrEmuVulkanEgl.bindTexture, BtrEmuVulkanLinux_glProc("glBindTexture"));
		BtrEmuVulkanCore_bind(&BtrEmuVulkanEgl.textureParameter, BtrEmuVulkanLinux_glProc("glTexParameteri"));
		BtrEmuVulkanCore_bind(&BtrEmuVulkanEgl.generateFramebuffers, BtrEmuVulkanLinux_glProc("glGenFramebuffers"));
		BtrEmuVulkanCore_bind(&BtrEmuVulkanEgl.deleteFramebuffers, BtrEmuVulkanLinux_glProc("glDeleteFramebuffers"));
		BtrEmuVulkanCore_bind(&BtrEmuVulkanEgl.bindFramebuffer, BtrEmuVulkanLinux_glProc("glBindFramebuffer"));
		BtrEmuVulkanCore_bind(&BtrEmuVulkanEgl.framebufferTexture, BtrEmuVulkanLinux_glProc("glFramebufferTexture2D"));
		BtrEmuVulkanCore_bind(&BtrEmuVulkanEgl.framebufferStatus, BtrEmuVulkanLinux_glProc("glCheckFramebufferStatus"));
		BtrEmuVulkanCore_bind(&BtrEmuVulkanEgl.finish, BtrEmuVulkanLinux_glProc("glFinish"));
		BtrEmuVulkanCore_bind(&BtrEmuVulkanEgl.disable, BtrEmuVulkanLinux_glProc("glDisable"));
		BtrEmuVulkanCore_bind(&BtrEmuVulkanEgl.flush, BtrEmuVulkanLinux_glProc("glFlush"));
		BtrEmuVulkanCore_bind(&BtrEmuVulkanEgl.generateSemaphores, BtrEmuVulkanLinux_glProc("glGenSemaphoresEXT"));
		BtrEmuVulkanCore_bind(&BtrEmuVulkanEgl.deleteSemaphores, BtrEmuVulkanLinux_glProc("glDeleteSemaphoresEXT"));
		BtrEmuVulkanCore_bind(&BtrEmuVulkanEgl.importSemaphoreFd, BtrEmuVulkanLinux_glProc("glImportSemaphoreFdEXT"));
		BtrEmuVulkanCore_bind(&BtrEmuVulkanEgl.waitSemaphore, BtrEmuVulkanLinux_glProc("glWaitSemaphoreEXT"));
		BtrEmuVulkanCore_bind(&BtrEmuVulkanEgl.signalSemaphore, BtrEmuVulkanLinux_glProc("glSignalSemaphoreEXT"));
		BtrEmuVulkanEgl.ready = BtrEmuVulkanEgl.createMemoryObjects != NULL && BtrEmuVulkanEgl.importMemoryFd != NULL && BtrEmuVulkanEgl.textureStorageMemory != NULL;
		if (BtrEmuVulkan.debug) { fprintf(stderr, "btremu-vulkan: OpenGL %s\n", BtrEmuVulkanEgl.ready ? "ready" : "lacks GL_EXT_memory_object_fd"); }
		return BtrEmuVulkanEgl.ready;
	}


void BtrEmuVulkanLinux_restore(void) {  // restore the caller's EGL context so Vulkan emulators sharing EGL state never lose it
		if (BtrEmuVulkanEgl.previousDisplay != NULL) {
			eglMakeCurrent(BtrEmuVulkanEgl.previousDisplay, BtrEmuVulkanEgl.previousDrawSurface, BtrEmuVulkanEgl.previousReadSurface, BtrEmuVulkanEgl.previousContext);
		} else {
			eglMakeCurrent(BtrEmuVulkanEgl.display, NULL, NULL, NULL);
		}
		BtrEmuVulkanEgl.previousDisplay = NULL;
		BtrEmuVulkanEgl.previousDrawSurface = NULL;
		BtrEmuVulkanEgl.previousReadSurface = NULL;
		BtrEmuVulkanEgl.previousContext = NULL;
	}


void BtrEmuVulkanLinux_current(void) {
		BtrEmuVulkanEgl.previousDisplay = (void*)eglGetCurrentDisplay();
		BtrEmuVulkanEgl.previousDrawSurface = (void*)eglGetCurrentSurface(0x3059);  // EGL_DRAW
		BtrEmuVulkanEgl.previousReadSurface = (void*)eglGetCurrentSurface(0x305A);  // EGL_READ
		BtrEmuVulkanEgl.previousContext = (void*)eglGetCurrentContext();
		eglMakeCurrent(BtrEmuVulkanEgl.display, NULL, NULL, BtrEmuVulkanEgl.context);  // EGL_NO_SURFACE: surfaceless
		BtrEmuVulkanEgl.disable(0x8DB9u);  // GL_FRAMEBUFFER_SRGB: raw values, as on RetroArch's framebuffer
	}


void BtrEmuVulkanLinux_finish(void) {
		BtrEmuVulkanEgl.finish();
		BtrEmuVulkanLinux_restore();
	}


bool BtrEmuVulkanLinux_importSemaphores(int toGl, int fromGl, unsigned int* glToGl, unsigned int* glFromGl) {  // with the context current; OpenGL owns both fds after
		if (BtrEmuVulkanEgl.generateSemaphores == NULL || BtrEmuVulkanEgl.importSemaphoreFd == NULL || BtrEmuVulkanEgl.waitSemaphore == NULL || BtrEmuVulkanEgl.signalSemaphore == NULL || BtrEmuVulkanEgl.flush == NULL) { return false; }
		void (*integers)(unsigned int, int*);
		const unsigned char* (*extensionAt)(unsigned int, unsigned int);
		BtrEmuVulkanCore_bind(&integers, BtrEmuVulkanLinux_glProc("glGetIntegerv"));
		BtrEmuVulkanCore_bind(&extensionAt, BtrEmuVulkanLinux_glProc("glGetStringi"));
		if (integers == NULL || extensionAt == NULL) { return false; }
		int extensions = 0;
		integers(0x821Du, &extensions);  // GL_NUM_EXTENSIONS
		bool offered = false;
		for (int index = 0; index < extensions && !offered; index++) {  // a driver hands out entry points it cannot run
			const unsigned char* name = extensionAt(0x1F03u, (unsigned int)index);  // GL_EXTENSIONS
			offered = name != NULL && strcmp((const char*)name, "GL_EXT_semaphore_fd") == 0;
		}
		if (!offered) { return false; }
		BtrEmuVulkanEgl.generateSemaphores(1, glToGl);
		BtrEmuVulkanEgl.generateSemaphores(1, glFromGl);
		BtrEmuVulkanEgl.importSemaphoreFd(*glToGl, 0x9586u, toGl);  // GL_HANDLE_TYPE_OPAQUE_FD_EXT
		BtrEmuVulkanEgl.importSemaphoreFd(*glFromGl, 0x9586u, fromGl);
		return *glToGl != 0u && *glFromGl != 0u;
	}


void BtrEmuVulkanLinux_waitGl(unsigned int semaphore, unsigned int texture) {  // the blit in is done before OpenGL reads the image
		unsigned int layout = 0x958Du;  // GL_LAYOUT_GENERAL_EXT, as the blit in left it
		BtrEmuVulkanEgl.waitSemaphore(semaphore, 0u, NULL, 1u, &texture, &layout);
	}


void BtrEmuVulkanLinux_signalGl(unsigned int semaphore, unsigned int texture) {  // after composing: signal, flush, and the caller's context back; no CPU wait
		unsigned int layout = 0x958Du;
		BtrEmuVulkanEgl.signalSemaphore(semaphore, 0u, NULL, 1u, &texture, &layout);
		BtrEmuVulkanEgl.flush();
		BtrEmuVulkanLinux_restore();
	}


void BtrEmuVulkanLinux_deleteGlSemaphore(unsigned int semaphore) {
		if (BtrEmuVulkanEgl.deleteSemaphores == NULL) { return; }
		BtrEmuVulkanLinux_current();
		BtrEmuVulkanEgl.deleteSemaphores(1, &semaphore);
		BtrEmuVulkanLinux_restore();
	}


int BtrEmuVulkanLinux_sharedFormat(int swapchainFormat) {  // same encoding as the swapchain, RGBA order for OpenGL
		if (swapchainFormat == 50 || swapchainFormat == 43) { return 43; }  // B8G8R8A8_SRGB, R8G8B8A8_SRGB
		return 37;  // R8G8B8A8_UNORM
	}


bool BtrEmuVulkanLinux_share(struct BtrEmuVulkanDevice* device, struct BtrEmuVulkanSwapchain* swapchain) {
		struct VkExternalMemoryImageCreateInfo external;
		memset(&external, 0, sizeof(struct VkExternalMemoryImageCreateInfo));
		external.sType = VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO;
		external.handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT;
		struct VkExportMemoryAllocateInfo export;
		memset(&export, 0, sizeof(struct VkExportMemoryAllocateInfo));
		export.sType = VK_STRUCTURE_TYPE_EXPORT_MEMORY_ALLOCATE_INFO;
		export.handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT;
		int format = BtrEmuVulkanLinux_sharedFormat(swapchain->format);
		if (!BtrEmuVulkanCore_createShared(device, swapchain, format, &external, &export)) { return false; }
		struct VkMemoryGetFdInfoKHR fdInfo;
		memset(&fdInfo, 0, sizeof(struct VkMemoryGetFdInfoKHR));
		fdInfo.sType = VK_STRUCTURE_TYPE_MEMORY_GET_FD_INFO_KHR;
		fdInfo.memory = swapchain->sharedMemory;
		fdInfo.handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT;
		int descriptor = -1;
		if (device->memoryFd == NULL || device->memoryFd(device->handle, &fdInfo, &descriptor) < 0 || descriptor < 0) { return false; }
		BtrEmuVulkanLinux_current();
		int dedicatedFlag = 1;
		BtrEmuVulkanEgl.createMemoryObjects(1, &swapchain->glMemory);
		if (BtrEmuVulkanEgl.memoryObjectParameter != NULL) { BtrEmuVulkanEgl.memoryObjectParameter(swapchain->glMemory, 0x9581, &dedicatedFlag); }  // GL_DEDICATED_MEMORY_OBJECT_EXT
		BtrEmuVulkanEgl.importMemoryFd(swapchain->glMemory, swapchain->sharedSize, 0x9586u, descriptor);  // GL_HANDLE_TYPE_OPAQUE_FD_EXT; GL owns the fd now
		BtrEmuVulkanEgl.generateTextures(1, &swapchain->glTexture);
		BtrEmuVulkanEgl.bindTexture(0x0DE1u, swapchain->glTexture);  // GL_TEXTURE_2D
		BtrEmuVulkanEgl.textureParameter(0x0DE1u, 0x9580u, 0x9584);  // GL_TEXTURE_TILING_EXT: GL_OPTIMAL_TILING_EXT
		bool srgb = format == 43;
		BtrEmuVulkanEgl.textureStorageMemory(0x0DE1u, 1, srgb ? 0x8C43u : 0x8058u, swapchain->width, swapchain->height, swapchain->glMemory, 0ULL);  // GL_SRGB8_ALPHA8 : GL_RGBA8
		if (srgb) { BtrEmuVulkanEgl.textureParameter(0x0DE1u, 0x8A48u, 0x8A4A); }  // GL_TEXTURE_SRGB_DECODE_EXT: GL_SKIP_DECODE_EXT
		BtrEmuVulkanEgl.generateFramebuffers(1, &swapchain->glFramebuffer);
		BtrEmuVulkanEgl.bindFramebuffer(0x8D40u, swapchain->glFramebuffer);  // GL_FRAMEBUFFER
		BtrEmuVulkanEgl.framebufferTexture(0x8D40u, 0x8CE0u, 0x0DE1u, swapchain->glTexture, 0);  // GL_COLOR_ATTACHMENT0
		bool complete = BtrEmuVulkanEgl.framebufferStatus(0x8D40u) == 0x8CD5u;  // GL_FRAMEBUFFER_COMPLETE
		BtrEmuVulkanEgl.bindFramebuffer(0x8D40u, 0u);
		BtrEmuVulkanLinux_restore();
		if (BtrEmuVulkan.debug) { fprintf(stderr, "btremu-vulkan: swapchain %dx%d format %d, %u images, shared framebuffer %s\n", swapchain->width, swapchain->height, swapchain->format, swapchain->imageCount, complete ? "complete" : "incomplete"); }
		return complete;
	}


void BtrEmuVulkanLinux_unshare(struct BtrEmuVulkanDevice* device, struct BtrEmuVulkanSwapchain* swapchain) {
		BtrEmuVulkanLinux_current();
		if (swapchain->glFramebuffer != 0u) { BtrEmuVulkanEgl.deleteFramebuffers(1, &swapchain->glFramebuffer); }
		if (swapchain->glTexture != 0u) { BtrEmuVulkanEgl.deleteTextures(1, &swapchain->glTexture); }
		if (swapchain->glMemory != 0u && BtrEmuVulkanEgl.deleteMemoryObjects != NULL) { BtrEmuVulkanEgl.deleteMemoryObjects(1, &swapchain->glMemory); }
		BtrEmuVulkanLinux_restore();
	}


void BtrEmuVulkanLinux_install(void) {
		if (BtrEmuVulkan.interop.start != NULL) { return; }
		BtrEmuVulkan.interop.deviceExtension = "VK_KHR_external_memory_fd";
		BtrEmuVulkan.interop.start = BtrEmuVulkanLinux_start;
		BtrEmuVulkan.interop.current = BtrEmuVulkanLinux_current;
		BtrEmuVulkan.interop.share = BtrEmuVulkanLinux_share;
		BtrEmuVulkan.interop.unshare = BtrEmuVulkanLinux_unshare;
		BtrEmuVulkan.interop.glProc = BtrEmuVulkanLinux_glProc;
		BtrEmuVulkan.interop.finish = BtrEmuVulkanLinux_finish;
		BtrEmuVulkan.interop.semaphoreExtension = "VK_KHR_external_semaphore_fd";
		BtrEmuVulkan.interop.importSemaphores = BtrEmuVulkanLinux_importSemaphores;
		BtrEmuVulkan.interop.waitGl = BtrEmuVulkanLinux_waitGl;
		BtrEmuVulkan.interop.signalGl = BtrEmuVulkanLinux_signalGl;
		BtrEmuVulkan.interop.deleteGlSemaphore = BtrEmuVulkanLinux_deleteGlSemaphore;
	}



// ---- entry points (named in the layer manifest) ----

int btremu_vkCreateInstance(const struct VkInstanceCreateInfo* create, const void* allocator, void** result);
void btremu_vkDestroyInstance(void* instance, const void* allocator);
int btremu_vkCreateDevice(void* physical, const struct VkDeviceCreateInfo* create, const void* allocator, void** result);
void btremu_vkDestroyDevice(void* device, const void* allocator);
int btremu_vkCreateSwapchainKHR(void* device, const struct VkSwapchainCreateInfoKHR* create, const void* allocator, void** result);
void btremu_vkDestroySwapchainKHR(void* device, void* swapchain, const void* allocator);
int btremu_vkQueuePresentKHR(void* queue, const struct VkPresentInfoKHR* info);
void btremu_vkGetDeviceQueue(void* device, uint32_t family, uint32_t index, void** queue);
void btremu_vkGetDeviceQueue2(void* device, const struct VkDeviceQueueInfo2* info, void** queue);
void (*btremu_vkGetDeviceProcAddr(void* device, const char* name))(void);

void (*btremu_vkGetInstanceProcAddr(void* instance, const char* name))(void) {
	if (strcmp(name, "vkGetInstanceProcAddr") == 0) { return (void (*)(void))btremu_vkGetInstanceProcAddr; }
	if (strcmp(name, "vkCreateInstance") == 0) { return (void (*)(void))btremu_vkCreateInstance; }
	if (strcmp(name, "vkDestroyInstance") == 0) { return (void (*)(void))btremu_vkDestroyInstance; }
	if (strcmp(name, "vkCreateDevice") == 0) { return (void (*)(void))btremu_vkCreateDevice; }
	if (strcmp(name, "vkGetDeviceProcAddr") == 0 || strncmp(name, "vkQueuePresent", 14) == 0 || strcmp(name, "vkCreateSwapchainKHR") == 0 || strcmp(name, "vkDestroySwapchainKHR") == 0 || strcmp(name, "vkDestroyDevice") == 0 || strncmp(name, "vkGetDeviceQueue", 16) == 0) {
		return btremu_vkGetDeviceProcAddr(NULL, name);
	}
	if (instance == NULL) { return BtrEmuVulkanCore_callable(NULL); }
	struct BtrEmuVulkanInstance* record = BtrEmuVulkanCore_instance(instance);
	return BtrEmuVulkanCore_callable(record != NULL ? record->nextInstanceProcAddress(instance, name) : NULL);
}

void (*btremu_vkGetDeviceProcAddr(void* device, const char* name))(void) {
	if (strcmp(name, "vkGetDeviceProcAddr") == 0) { return (void (*)(void))btremu_vkGetDeviceProcAddr; }
	if (strcmp(name, "vkDestroyDevice") == 0) { return (void (*)(void))btremu_vkDestroyDevice; }
	if (strcmp(name, "vkCreateSwapchainKHR") == 0) { return (void (*)(void))btremu_vkCreateSwapchainKHR; }
	if (strcmp(name, "vkDestroySwapchainKHR") == 0) { return (void (*)(void))btremu_vkDestroySwapchainKHR; }
	if (strcmp(name, "vkQueuePresentKHR") == 0) { return (void (*)(void))btremu_vkQueuePresentKHR; }
	if (strcmp(name, "vkGetDeviceQueue") == 0) { return (void (*)(void))btremu_vkGetDeviceQueue; }
	if (strcmp(name, "vkGetDeviceQueue2") == 0) { return (void (*)(void))btremu_vkGetDeviceQueue2; }
	if (device == NULL) { return BtrEmuVulkanCore_callable(NULL); }
	struct BtrEmuVulkanDevice* record = BtrEmuVulkanCore_device(device);
	return BtrEmuVulkanCore_callable(record != NULL ? BtrEmuVulkanCore_deviceFunction(record, name) : NULL);
}

int btremu_vkCreateInstance(const struct VkInstanceCreateInfo* create, const void* allocator, void** result) {
	BtrEmuVulkanLinux_install();
	struct BtrEmuLayerCreateInfo* link = (struct BtrEmuLayerCreateInfo*)create->pNext;
	while (link != NULL && (link->sType != 47 || link->role != 0)) {  // LOADER_INSTANCE_CREATE_INFO, VK_LAYER_LINK_INFO
		link = (struct BtrEmuLayerCreateInfo*)link->pNext;
	}
	if (link == NULL) { return -3; }  // VK_ERROR_INITIALIZATION_FAILED
	void* (*next)(void*, const char*);
	struct VkLayerInstanceLink_* instanceLink = (struct VkLayerInstanceLink_*)link->data;
	memcpy(&next, &instanceLink->pfnNextGetInstanceProcAddr, sizeof(next));
	link->data = (void*)instanceLink->pNext;  // the next layer sees its own link
	int (*nextCreate)(const void*, const void*, void**);
	BtrEmuVulkanCore_bind(&nextCreate, next(NULL, "vkCreateInstance"));
	int status = nextCreate(create, allocator, result);
	if (status >= 0) { BtrEmuVulkanCore_addInstance(*result, next); }
	return status;
}

void btremu_vkDestroyInstance(void* instance, const void* allocator) { BtrEmuVulkanCore_destroyInstance(instance, allocator); }

int btremu_vkCreateDevice(void* physical, const struct VkDeviceCreateInfo* create, const void* allocator, void** result) {
	struct BtrEmuLayerCreateInfo* link = (struct BtrEmuLayerCreateInfo*)create->pNext;
	while (link != NULL && (link->sType != 48 || link->role != 0)) {  // LOADER_DEVICE_CREATE_INFO, VK_LAYER_LINK_INFO
		link = (struct BtrEmuLayerCreateInfo*)link->pNext;
	}
	struct BtrEmuLayerCreateInfo* loaderData = (struct BtrEmuLayerCreateInfo*)create->pNext;
	while (loaderData != NULL && (loaderData->sType != 48 || loaderData->role != 1)) {  // VK_LOADER_DATA_CALLBACK
		loaderData = (struct BtrEmuLayerCreateInfo*)loaderData->pNext;
	}
	struct BtrEmuVulkanInstance* instance = BtrEmuVulkanCore_instance(physical);
	if (link == NULL || instance == NULL) { return -3; }
	void* (*nextInstance)(void*, const char*);
	void* (*nextDevice)(void*, const char*);
	struct VkLayerDeviceLink_* deviceLink = (struct VkLayerDeviceLink_*)link->data;
	memcpy(&nextInstance, &deviceLink->pfnNextGetInstanceProcAddr, sizeof(nextInstance));
	memcpy(&nextDevice, &deviceLink->pfnNextGetDeviceProcAddr, sizeof(nextDevice));
	link->data = (void*)deviceLink->pNext;
	int (*nextCreate)(void*, const void*, const void*, void**);
	BtrEmuVulkanCore_bind(&nextCreate, nextInstance(instance->handle, "vkCreateDevice"));
	return BtrEmuVulkanCore_createDevice(instance, physical, create, allocator, result, nextCreate, nextDevice, loaderData != NULL ? loaderData->data : NULL);
}

void btremu_vkDestroyDevice(void* device, const void* allocator) { BtrEmuVulkanCore_destroyDevice(device, allocator); }

void btremu_vkGetDeviceQueue(void* device, uint32_t family, uint32_t index, void** queue) { BtrEmuVulkanCore_deviceQueue(device, family, index, queue); }

void btremu_vkGetDeviceQueue2(void* device, const struct VkDeviceQueueInfo2* info, void** queue) { BtrEmuVulkanCore_deviceQueue2(device, info, queue); }

int btremu_vkCreateSwapchainKHR(void* device, const struct VkSwapchainCreateInfoKHR* create, const void* allocator, void** result) { return BtrEmuVulkanCore_createSwapchain(device, create, allocator, result); }

void btremu_vkDestroySwapchainKHR(void* device, void* swapchain, const void* allocator) { BtrEmuVulkanCore_destroySwapchain(device, swapchain, allocator); }

int btremu_vkQueuePresentKHR(void* queue, const struct VkPresentInfoKHR* info) { return BtrEmuVulkanCore_present(queue, info); }

// For an emulator's touch input: Azahar's btremu-touch patch finds it with dlopen RTLD_NOLOAD.
int btremu_touch_unmap(float x, float y, int clamp, float* emulatorX, float* emulatorY) { return BtrEmuVulkanCore_unmapTouch(x, y, clamp, emulatorX, emulatorY); }

// The emulator's window pointer for the cursor BTREmu draws (Azahar's btremu-touch patch finds it as it
// finds btremu_touch_unmap).
void btremu_pointer_sample(float pointerX, float pointerY, int pressed, int inside) { BtrEmuVulkanCore_samplePointer(pointerX, pointerY, pressed, inside); }
