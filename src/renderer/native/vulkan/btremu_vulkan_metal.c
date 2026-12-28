// BTREmu's Vulkan composition on macOS: a stand-in for MoltenVK. macOS emulators load MoltenVK
// directly, never through a Vulkan loader, so no layer reaches them; this library is found under
// the name they ask for: libvulkan.dylib on DYLD_LIBRARY_PATH, or, for an app that bundles its
// own MoltenVK, the beside/ link placed as that libMoltenVK.dylib (a library-path MoltenVK would
// shadow the app's). It forwards every call to the real MoltenVK (BTREMU_VULKAN_DRIVER, else the one
// it re-exports) and hooks the calls the composition needs (btremu_vulkan_core.btrc). The shared
// image is backed by an IOSurface that MoltenVK exports (VK_EXT_metal_objects) and an offscreen
// CGL context binds as a texture.
struct BtrEmuVulkanCglState {
	bool attempted;
	bool ready;
	void* driver;
	void* (*driverProcAddress)(void*, const char*);  // MoltenVK's vkGetInstanceProcAddr
	void* context;
	void* previous;
	int (*choosePixelFormat)(const int*, void**, int*);
	int (*createContext)(void*, void*, void**);
	int (*destroyPixelFormat)(void*);
	int (*setCurrent)(void*);
	void* (*getCurrent)(void);
	int (*textureFromSurface)(void*, unsigned int, unsigned int, int, int, unsigned int, unsigned int, void*, unsigned int);
	void (*generateTextures)(int, unsigned int*);
	void (*deleteTextures)(int, const unsigned int*);
	void (*bindTexture)(unsigned int, unsigned int);
	void (*generateFramebuffers)(int, unsigned int*);
	void (*deleteFramebuffers)(int, const unsigned int*);
	void (*bindFramebuffer)(unsigned int, unsigned int);
	void (*framebufferTexture)(unsigned int, unsigned int, unsigned int, unsigned int, int);
	unsigned int (*framebufferStatus)(unsigned int);
	void (*flush)(void);
	void* (*fenceSync)(unsigned int, unsigned int);
	unsigned int (*clientWaitSync)(void*, unsigned int, uint64_t);
	void (*deleteSync)(void*);
	void (*releaseObject)(const void*);  // CFRelease
	const void* (*retainObject)(const void*);  // CFRetain
};

struct BtrEmuVulkanCglState BtrEmuVulkanCgl;


/* BTREMU_STRUCT_FWDS */
struct BtrEmuVulkanDevice;
struct BtrEmuVulkanSwapchain;
struct VkDeviceCreateInfo;
struct VkDeviceQueueInfo2;
struct VkInstanceCreateInfo;
struct VkPresentInfoKHR;
struct VkSwapchainCreateInfoKHR;
/* BTREMU_PROTOS */
void* BtrEmuVulkanMac_glProc(const char* name);
const char* BtrEmuVulkanMac_reexported(void);
bool BtrEmuVulkanMac_loadDriver(void);
bool BtrEmuVulkanMac_start(void);
void BtrEmuVulkanMac_current(void);
void BtrEmuVulkanMac_flush(void);
void BtrEmuVulkanMac_finish(void);
int BtrEmuVulkanMac_sharedFormat(int swapchainFormat);
bool BtrEmuVulkanMac_share(struct BtrEmuVulkanDevice* device, struct BtrEmuVulkanSwapchain* swapchain);
void BtrEmuVulkanMac_unshare(struct BtrEmuVulkanDevice* device, struct BtrEmuVulkanSwapchain* swapchain);
void BtrEmuVulkanMac_install(void);
int btremu_vkCreateInstance(const struct VkInstanceCreateInfo* create, const void* allocator, void** result);
int btremu_vkCreateDevice(void* physical, const struct VkDeviceCreateInfo* create, const void* allocator, void** result);
void btremu_vkDestroyInstance(void* instance, const void* allocator);
void btremu_vkDestroyDevice(void* device, const void* allocator);
void btremu_vkGetDeviceQueue(void* device, uint32_t family, uint32_t index, void** queue);
void btremu_vkGetDeviceQueue2(void* device, const struct VkDeviceQueueInfo2* info, void** queue);
int btremu_vkCreateSwapchainKHR(void* device, const struct VkSwapchainCreateInfoKHR* create, const void* allocator, void** result);
void btremu_vkDestroySwapchainKHR(void* device, void* swapchain, const void* allocator);
int btremu_vkQueuePresentKHR(void* queue, const struct VkPresentInfoKHR* info);
int btremu_touch_unmap(float x, float y, int clamp, float* emulatorX, float* emulatorY);
void btremu_pointer_sample(float pointerX, float pointerY, int pressed, int inside);

void* BtrEmuVulkanMac_glProc(const char* name) {
		void* everywhere = RTLD_DEFAULT;
		return dlsym(everywhere, name);
	}


	// The MoltenVK this library re-exports: its own vkGetMoltenVKConfigurationMVK, which the stand-in
	// does not define, resolves there, and dladdr names the file. A copy re-pointed at an app's own
	// bundled MoltenVK (install_name_tool) follows it without configuration.
const char* BtrEmuVulkanMac_reexported(void) {
		struct dl_info library;
		if (dladdr(&BtrEmuVulkanCgl, &library) == 0 || library.dli_fname == NULL) { return NULL; }
		void* handle = dlopen(library.dli_fname, 0x10 | 2);  // RTLD_NOLOAD | RTLD_NOW: this very library
		void* marker = handle != NULL ? dlsym(handle, "vkGetMoltenVKConfigurationMVK") : NULL;
		struct dl_info driver;
		if (marker == NULL || dladdr(marker, &driver) == 0) { return NULL; }
		return driver.dli_fname;
	}


bool BtrEmuVulkanMac_loadDriver(void) {  // the real MoltenVK
		if (BtrEmuVulkanCgl.driverProcAddress != NULL) { return true; }
		const char* path = getenv("BTREMU_VULKAN_DRIVER");
		if (path == NULL) { path = BtrEmuVulkanMac_reexported(); }
		if (path == NULL) {
			fprintf(stderr, "btremu-vulkan: no MoltenVK re-exported and no BTREMU_VULKAN_DRIVER\n");
			return false;
		}
		BtrEmuVulkanCgl.driver = dlopen(path, 2);  // RTLD_NOW
		if (BtrEmuVulkanCgl.driver == NULL) {
			fprintf(stderr, "btremu-vulkan: no MoltenVK at %s\n", path);
			return false;
		}
		BtrEmuVulkanCore_bind(&BtrEmuVulkanCgl.driverProcAddress, dlsym(BtrEmuVulkanCgl.driver, "vkGetInstanceProcAddr"));
		if (getenv("BTREMU_RENDER_DEBUG") != NULL) {
			struct dl_info library;
			dladdr(&BtrEmuVulkanCgl, &library);
			fprintf(stderr, "btremu-vulkan: stand-in at %p, MoltenVK %s\n", library.dli_fbase, path);
		}
		return BtrEmuVulkanCgl.driverProcAddress != NULL;
	}


bool BtrEmuVulkanMac_start(void) {
		if (BtrEmuVulkanCgl.attempted) { return BtrEmuVulkanCgl.ready; }
		BtrEmuVulkanCgl.attempted = true;
		BtrEmuVulkanCore_bind(&BtrEmuVulkanCgl.choosePixelFormat, BtrEmuVulkanMac_glProc("CGLChoosePixelFormat"));
		BtrEmuVulkanCore_bind(&BtrEmuVulkanCgl.createContext, BtrEmuVulkanMac_glProc("CGLCreateContext"));
		BtrEmuVulkanCore_bind(&BtrEmuVulkanCgl.destroyPixelFormat, BtrEmuVulkanMac_glProc("CGLDestroyPixelFormat"));
		BtrEmuVulkanCore_bind(&BtrEmuVulkanCgl.setCurrent, BtrEmuVulkanMac_glProc("CGLSetCurrentContext"));
		BtrEmuVulkanCore_bind(&BtrEmuVulkanCgl.getCurrent, BtrEmuVulkanMac_glProc("CGLGetCurrentContext"));
		BtrEmuVulkanCore_bind(&BtrEmuVulkanCgl.textureFromSurface, BtrEmuVulkanMac_glProc("CGLTexImageIOSurface2D"));
		BtrEmuVulkanCore_bind(&BtrEmuVulkanCgl.generateTextures, BtrEmuVulkanMac_glProc("glGenTextures"));
		BtrEmuVulkanCore_bind(&BtrEmuVulkanCgl.deleteTextures, BtrEmuVulkanMac_glProc("glDeleteTextures"));
		BtrEmuVulkanCore_bind(&BtrEmuVulkanCgl.bindTexture, BtrEmuVulkanMac_glProc("glBindTexture"));
		BtrEmuVulkanCore_bind(&BtrEmuVulkanCgl.generateFramebuffers, BtrEmuVulkanMac_glProc("glGenFramebuffers"));
		BtrEmuVulkanCore_bind(&BtrEmuVulkanCgl.deleteFramebuffers, BtrEmuVulkanMac_glProc("glDeleteFramebuffers"));
		BtrEmuVulkanCore_bind(&BtrEmuVulkanCgl.bindFramebuffer, BtrEmuVulkanMac_glProc("glBindFramebuffer"));
		BtrEmuVulkanCore_bind(&BtrEmuVulkanCgl.framebufferTexture, BtrEmuVulkanMac_glProc("glFramebufferTexture2D"));
		BtrEmuVulkanCore_bind(&BtrEmuVulkanCgl.framebufferStatus, BtrEmuVulkanMac_glProc("glCheckFramebufferStatus"));
		BtrEmuVulkanCore_bind(&BtrEmuVulkanCgl.flush, BtrEmuVulkanMac_glProc("glFlush"));
		BtrEmuVulkanCore_bind(&BtrEmuVulkanCgl.fenceSync, BtrEmuVulkanMac_glProc("glFenceSync"));
		BtrEmuVulkanCore_bind(&BtrEmuVulkanCgl.clientWaitSync, BtrEmuVulkanMac_glProc("glClientWaitSync"));
		BtrEmuVulkanCore_bind(&BtrEmuVulkanCgl.deleteSync, BtrEmuVulkanMac_glProc("glDeleteSync"));
		BtrEmuVulkanCore_bind(&BtrEmuVulkanCgl.releaseObject, BtrEmuVulkanMac_glProc("CFRelease"));
		BtrEmuVulkanCore_bind(&BtrEmuVulkanCgl.retainObject, BtrEmuVulkanMac_glProc("CFRetain"));
		if (BtrEmuVulkanCgl.choosePixelFormat == NULL || BtrEmuVulkanCgl.textureFromSurface == NULL) { return false; }
		int attributes[8];
		attributes[0] = 99; attributes[1] = 0x4100;  // kCGLPFAOpenGLProfile: kCGLOGLPVersion_GL4_Core
		attributes[2] = 73;  // kCGLPFAAccelerated
		attributes[3] = 96;  // kCGLPFAAllowOfflineRenderers
		attributes[4] = 0;
		void* pixelFormat = NULL;
		int count = 0;
		if (BtrEmuVulkanCgl.choosePixelFormat(attributes, &pixelFormat, &count) != 0 || pixelFormat == NULL) { return false; }
		int status = BtrEmuVulkanCgl.createContext(pixelFormat, NULL, &BtrEmuVulkanCgl.context);
		BtrEmuVulkanCgl.destroyPixelFormat(pixelFormat);
		BtrEmuVulkanCgl.ready = status == 0 && BtrEmuVulkanCgl.context != NULL;
		if (BtrEmuVulkan.debug) { fprintf(stderr, "btremu-vulkan: OpenGL %s\n", BtrEmuVulkanCgl.ready ? "ready" : "unavailable"); }
		return BtrEmuVulkanCgl.ready;
	}


void BtrEmuVulkanMac_current(void) {  // the emulator's own context, if any, comes back in finish
		BtrEmuVulkanCgl.previous = BtrEmuVulkanCgl.getCurrent();
		BtrEmuVulkanCgl.setCurrent(BtrEmuVulkanCgl.context);
	}


void BtrEmuVulkanMac_flush(void) {  // setup/teardown: flush commands and restore context without stalling
		if (BtrEmuVulkanCgl.flush != NULL) { BtrEmuVulkanCgl.flush(); }
		BtrEmuVulkanCgl.setCurrent(BtrEmuVulkanCgl.previous);
	}


void BtrEmuVulkanMac_finish(void) {  // fence-sync this frame's composition into the IOSurface before Metal reads it; avoids full-pipeline stalls
		if (BtrEmuVulkanCgl.fenceSync != NULL && BtrEmuVulkanCgl.clientWaitSync != NULL && BtrEmuVulkanCgl.deleteSync != NULL) {
			void* sync = BtrEmuVulkanCgl.fenceSync(0x9117u, 0u);  // GL_SYNC_GPU_COMMANDS_COMPLETE
			if (BtrEmuVulkanCgl.flush != NULL) { BtrEmuVulkanCgl.flush(); }
			if (sync != NULL) {
				BtrEmuVulkanCgl.clientWaitSync(sync, 0x00000001u, 1000000000ULL);  // GL_SYNC_FLUSH_COMMANDS_BIT, 1s cap
				BtrEmuVulkanCgl.deleteSync(sync);
			}
		} else if (BtrEmuVulkanCgl.flush != NULL) {
			BtrEmuVulkanCgl.flush();
		}
		BtrEmuVulkanCgl.setCurrent(BtrEmuVulkanCgl.previous);
	}


int BtrEmuVulkanMac_sharedFormat(int swapchainFormat) {  // same encoding as the swapchain, BGRA order for IOSurface
		if (swapchainFormat == 50 || swapchainFormat == 43) { return 50; }  // B8G8R8A8_SRGB, R8G8B8A8_SRGB
		return 44;  // B8G8R8A8_UNORM
	}


bool BtrEmuVulkanMac_share(struct BtrEmuVulkanDevice* device, struct BtrEmuVulkanSwapchain* swapchain) {
		int format = BtrEmuVulkanMac_sharedFormat(swapchain->format);
		struct VkExportMetalObjectCreateInfoEXT export;
		memset(&export, 0, sizeof(struct VkExportMetalObjectCreateInfoEXT));
		export.sType = VK_STRUCTURE_TYPE_EXPORT_METAL_OBJECT_CREATE_INFO_EXT;
		export.exportObjectType = VK_EXPORT_METAL_OBJECT_TYPE_METAL_IOSURFACE_BIT_EXT;
		if (!BtrEmuVulkanCore_createShared(device, swapchain, format, &export, NULL)) {  // same encoding: the blits match gamma
			if (BtrEmuVulkan.debug) { fprintf(stderr, "btremu-vulkan: swapchain %dx%d format %d shared image (%d) failed\n", swapchain->width, swapchain->height, swapchain->format, format); }
			return false;
		}
		struct VkExportMetalIOSurfaceInfoEXT surface;
		memset(&surface, 0, sizeof(struct VkExportMetalIOSurfaceInfoEXT));
		surface.sType = VK_STRUCTURE_TYPE_EXPORT_METAL_IO_SURFACE_INFO_EXT;
		surface.image = swapchain->sharedImage;
		struct VkExportMetalObjectsInfoEXT objects;
		memset(&objects, 0, sizeof(struct VkExportMetalObjectsInfoEXT));
		objects.sType = VK_STRUCTURE_TYPE_EXPORT_METAL_OBJECTS_INFO_EXT;
		objects.pNext = &surface;
		void (*exportObjects)(void*, void*);
		BtrEmuVulkanCore_bind(&exportObjects, BtrEmuVulkanCore_deviceFunction(device, "vkExportMetalObjectsEXT"));
		if (exportObjects == NULL) {
			if (BtrEmuVulkan.debug) { fprintf(stderr, "btremu-vulkan: vkExportMetalObjectsEXT unavailable\n"); }
			return false;
		}
		exportObjects(device->handle, &objects);
		if (surface.ioSurface == NULL) {
			if (BtrEmuVulkan.debug) { fprintf(stderr, "btremu-vulkan: swapchain %dx%d format %d IOSurface export null\n", swapchain->width, swapchain->height, swapchain->format); }
			return false;
		}
		swapchain->surface = (void*)surface.ioSurface;
		BtrEmuVulkanCgl.retainObject(swapchain->surface);
		BtrEmuVulkanMac_current();
		BtrEmuVulkanCgl.generateTextures(1, &swapchain->glTexture);
		BtrEmuVulkanCgl.bindTexture(0x84F5u, swapchain->glTexture);  // GL_TEXTURE_RECTANGLE
		int bound = BtrEmuVulkanCgl.textureFromSurface(BtrEmuVulkanCgl.context, 0x84F5u, 0x1908u, swapchain->width, swapchain->height, 0x80E1u, 0x8367u, swapchain->surface, 0u);  // GL_RGBA from GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV: raw bytes
		BtrEmuVulkanCgl.generateFramebuffers(1, &swapchain->glFramebuffer);
		BtrEmuVulkanCgl.bindFramebuffer(0x8D40u, swapchain->glFramebuffer);  // GL_FRAMEBUFFER
		BtrEmuVulkanCgl.framebufferTexture(0x8D40u, 0x8CE0u, 0x84F5u, swapchain->glTexture, 0);  // GL_COLOR_ATTACHMENT0
		bool complete = bound == 0 && BtrEmuVulkanCgl.framebufferStatus(0x8D40u) == 0x8CD5u;  // GL_FRAMEBUFFER_COMPLETE
		BtrEmuVulkanCgl.bindFramebuffer(0x8D40u, 0u);
		BtrEmuVulkanMac_flush();
		if (BtrEmuVulkan.debug) { fprintf(stderr, "btremu-vulkan: swapchain %dx%d format %d, %u images, IOSurface framebuffer %s\n", swapchain->width, swapchain->height, swapchain->format, swapchain->imageCount, complete ? "complete" : "incomplete"); }
		return complete;
	}


void BtrEmuVulkanMac_unshare(struct BtrEmuVulkanDevice* device, struct BtrEmuVulkanSwapchain* swapchain) {
		BtrEmuVulkanMac_current();
		if (swapchain->glFramebuffer != 0u) { BtrEmuVulkanCgl.deleteFramebuffers(1, &swapchain->glFramebuffer); }
		if (swapchain->glTexture != 0u) { BtrEmuVulkanCgl.deleteTextures(1, &swapchain->glTexture); }
		BtrEmuVulkanMac_flush();
		if (swapchain->surface != NULL) { BtrEmuVulkanCgl.releaseObject(swapchain->surface); }
	}


void BtrEmuVulkanMac_install(void) {
		if (BtrEmuVulkan.interop.start != NULL) { return; }
		BtrEmuVulkan.interop.deviceExtension = "VK_EXT_metal_objects";
		BtrEmuVulkan.interop.start = BtrEmuVulkanMac_start;
		BtrEmuVulkan.interop.current = BtrEmuVulkanMac_current;
		BtrEmuVulkan.interop.share = BtrEmuVulkanMac_share;
		BtrEmuVulkan.interop.unshare = BtrEmuVulkanMac_unshare;
		BtrEmuVulkan.interop.glProc = BtrEmuVulkanMac_glProc;
		BtrEmuVulkan.interop.finish = BtrEmuVulkanMac_finish;
	}



// ---- entry points: exported under the Vulkan names by the linker (-alias) ----

int btremu_vkCreateInstance(const struct VkInstanceCreateInfo* create, const void* allocator, void** result);
int btremu_vkCreateDevice(void* physical, const struct VkDeviceCreateInfo* create, const void* allocator, void** result);
void btremu_vkDestroyInstance(void* instance, const void* allocator);
void btremu_vkDestroyDevice(void* device, const void* allocator);
int btremu_vkCreateSwapchainKHR(void* device, const struct VkSwapchainCreateInfoKHR* create, const void* allocator, void** result);
void btremu_vkDestroySwapchainKHR(void* device, void* swapchain, const void* allocator);
int btremu_vkQueuePresentKHR(void* queue, const struct VkPresentInfoKHR* info);
void btremu_vkGetDeviceQueue(void* device, uint32_t family, uint32_t index, void** queue);
void btremu_vkGetDeviceQueue2(void* device, const struct VkDeviceQueueInfo2* info, void** queue);
void (*btremu_vkGetDeviceProcAddr(void* device, const char* name))(void);

void (*btremu_vkGetInstanceProcAddr(void* instance, const char* name))(void) {
	if (!BtrEmuVulkanMac_loadDriver()) { return BtrEmuVulkanCore_callable(NULL); }
	if (strcmp(name, "vkGetInstanceProcAddr") == 0) { return (void (*)(void))btremu_vkGetInstanceProcAddr; }
	if (strcmp(name, "vkCreateInstance") == 0) { return (void (*)(void))btremu_vkCreateInstance; }
	if (strcmp(name, "vkCreateDevice") == 0) { return (void (*)(void))btremu_vkCreateDevice; }
	if (strcmp(name, "vkDestroyInstance") == 0) { return (void (*)(void))btremu_vkDestroyInstance; }
	if (strcmp(name, "vkGetDeviceProcAddr") == 0 || strncmp(name, "vkQueuePresent", 14) == 0 || strcmp(name, "vkCreateSwapchainKHR") == 0 || strcmp(name, "vkDestroySwapchainKHR") == 0 || strcmp(name, "vkDestroyDevice") == 0 || strncmp(name, "vkGetDeviceQueue", 16) == 0) {
		return btremu_vkGetDeviceProcAddr(NULL, name);
	}
	return BtrEmuVulkanCore_callable(BtrEmuVulkanCgl.driverProcAddress(instance, name));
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
	BtrEmuVulkanMac_install();
	if (!BtrEmuVulkanMac_loadDriver()) { return -3; }  // VK_ERROR_INITIALIZATION_FAILED
	int (*nextCreate)(const void*, const void*, void**);
	BtrEmuVulkanCore_bind(&nextCreate, BtrEmuVulkanCgl.driverProcAddress(NULL, "vkCreateInstance"));
	int status = nextCreate(create, allocator, result);
	if (status >= 0) { BtrEmuVulkanCore_addInstance(*result, BtrEmuVulkanCgl.driverProcAddress); }
	return status;
}

int btremu_vkCreateDevice(void* physical, const struct VkDeviceCreateInfo* create, const void* allocator, void** result) {
	struct BtrEmuVulkanInstance* instance = BtrEmuVulkanCore_instance(physical);  // MoltenVK marks every object alike: the one instance
	if (instance == NULL) { return -3; }
	int (*nextCreate)(void*, const void*, const void*, void**);
	void* (*nextDevice)(void*, const char*);
	BtrEmuVulkanCore_bind(&nextCreate, BtrEmuVulkanCgl.driverProcAddress(instance->handle, "vkCreateDevice"));
	BtrEmuVulkanCore_bind(&nextDevice, BtrEmuVulkanCgl.driverProcAddress(instance->handle, "vkGetDeviceProcAddr"));
	return BtrEmuVulkanCore_createDevice(instance, physical, create, allocator, result, nextCreate, nextDevice, NULL);
}

void btremu_vkDestroyInstance(void* instance, const void* allocator) { BtrEmuVulkanCore_destroyInstance(instance, allocator); }

void btremu_vkDestroyDevice(void* device, const void* allocator) { BtrEmuVulkanCore_destroyDevice(device, allocator); }

void btremu_vkGetDeviceQueue(void* device, uint32_t family, uint32_t index, void** queue) { BtrEmuVulkanCore_deviceQueue(device, family, index, queue); }

void btremu_vkGetDeviceQueue2(void* device, const struct VkDeviceQueueInfo2* info, void** queue) { BtrEmuVulkanCore_deviceQueue2(device, info, queue); }

int btremu_vkCreateSwapchainKHR(void* device, const struct VkSwapchainCreateInfoKHR* create, const void* allocator, void** result) { return BtrEmuVulkanCore_createSwapchain(device, create, allocator, result); }

void btremu_vkDestroySwapchainKHR(void* device, void* swapchain, const void* allocator) { BtrEmuVulkanCore_destroySwapchain(device, swapchain, allocator); }

int btremu_vkQueuePresentKHR(void* queue, const struct VkPresentInfoKHR* info) { return BtrEmuVulkanCore_present(queue, info); }

// For an emulator's touch input: Azahar's btremu-touch patch finds it through BTREMU_TOUCH_LIBRARY.
int btremu_touch_unmap(float x, float y, int clamp, float* emulatorX, float* emulatorY) { return BtrEmuVulkanCore_unmapTouch(x, y, clamp, emulatorX, emulatorY); }

// The emulator's window pointer for the cursor BTREmu draws (Azahar's btremu-touch patch finds it as it
// finds btremu_touch_unmap).
void btremu_pointer_sample(float pointerX, float pointerY, int pressed, int inside) { BtrEmuVulkanCore_samplePointer(pointerX, pointerY, pressed, inside); }
