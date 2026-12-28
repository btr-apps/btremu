// The platform-neutral half of BTREmu's Vulkan composition: instance, device and swapchain tracking,
// and at present the round trip of each presented image through the OpenGL compositor. The
// platform half supplies the entry points and the sharing of one image between the two APIs
// (BtrEmuVulkanInterop): the Linux layer (VK_LAYER_BTREMU_compositor, file-descriptor memory and EGL)
// and the macOS stand-in for MoltenVK (IOSurface and CGL).
//
// At present the core blits each presented image into the shared image (upside down, since OpenGL's
// rows start at the bottom), composes it through libbtremurenderer, and blits the result back. Where the
// platform shares semaphores (Linux: VK_KHR_external_semaphore_fd and GL_EXT_semaphore_fd) the GPU
// orders the three steps and the CPU never waits: the app's semaphores, then the blit in, a semaphore
// OpenGL waits on, the composition, a semaphore Vulkan waits on, the blit out, and a semaphore the
// present waits on. A ring of three frames, each with its own command buffers and fence, is waited on
// only when it comes round again. Without shared semaphores, fences on the CPU order the two APIs.
// The picture is never moved by the emulator: the renderer reads each screen where the emulator drew
// it, and a touch hook maps clicks back (btremu_compose.btrc).
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <vulkan/vulkan.h>

struct BtrEmuVulkanInstance {
	void* key;
	void* handle;
	void* (*nextInstanceProcAddress)(void*, const char*);
	void (*destroy)(void*, void*);
	int (*enumerateDeviceExtensions)(void*, const char*, uint32_t*, void*);
	void (*memoryProperties)(void*, void*);
	int (*surfaceCapabilities)(void*, void*, void*);
};

struct BtrEmuVulkanSwapchain {
	void* handle;
	int width;
	int height;
	int format;
	uint32_t imageCount;
	void* images[16];
	void* sharedImage;
	void* sharedMemory;
	void* surface;  // the IOSurface behind the shared image on macOS
	uint64_t sharedSize;
	unsigned int glMemory;
	unsigned int glTexture;
	unsigned int glFramebuffer;
	bool ready;
	bool failed;
};

int BTREMU_VULKAN_FRAMES = 3;  // frames in flight before a frame's fence is waited on

struct BtrEmuVulkanFrame {  // one present's commands and semaphores, reused every third present
	void* commands[2];  // the blit in, and the blit out
	void* fence;  // signalled when the blit out is done
	bool submitted;
	void* toGl;  // Vulkan signals it after the blit in; OpenGL waits on it
	void* fromGl;  // OpenGL signals it after composing; Vulkan waits on it
	void* ready;  // signalled after the blit out; the present waits on it
	unsigned int glToGl;  // the two shared semaphores as OpenGL imported them
	unsigned int glFromGl;
	bool ringReady;  // commands, fence and local ready semaphore allocated for async blit-out present
	bool shared;  // all of the above plus shared GL semaphores: this frame composes without a CPU wait
};

struct BtrEmuVulkanDevice {
	void* key;
	void* handle;
	void* physical;
	bool interop;
	void* (*nextDeviceProcAddress)(void*, const char*);
	int (*setLoaderData)(void*, void*);
	int (*surfaceCapabilities)(void*, void*, void*);
	struct VkPhysicalDeviceMemoryProperties memory;
	void* commandPool;
	uint32_t commandFamily;
	void* command;
	void* fence;
	int swapchainCount;
	struct BtrEmuVulkanSwapchain swapchains[8];
	bool semaphores;  // VK_KHR_external_semaphore_fd enabled at creation
	bool semaphoresFailed;  // making or importing them failed once: fences from then on
	struct BtrEmuVulkanFrame frames[3];
	int frameIndex;
	int queueCount;
	void* queues[16];
	uint32_t queueFamilies[16];
	void (*destroyDevice)(void*, void*);
	int (*createSwapchain)(void*, const void*, const void*, void*);
	void (*destroySwapchain)(void*, void*, const void*);
	int (*swapchainImages)(void*, void*, uint32_t*, void*);
	int (*present)(void*, const void*);
	void (*deviceQueue)(void*, uint32_t, uint32_t, void*);
	void (*deviceQueue2)(void*, const void*, void*);
	int (*createCommandPool)(void*, void*, void*, void*);
	void (*destroyCommandPool)(void*, void*, void*);
	int (*allocateCommandBuffers)(void*, void*, void*);
	int (*beginCommandBuffer)(void*, void*);
	int (*endCommandBuffer)(void*);
	int (*resetCommandBuffer)(void*, uint32_t);
	void (*pipelineBarrier)(void*, uint32_t, uint32_t, uint32_t, uint32_t, void*, uint32_t, void*, uint32_t, void*);
	void (*blitImage)(void*, void*, int, void*, int, uint32_t, void*, int);
	int (*queueSubmit)(void*, uint32_t, void*, void*);
	int (*createFence)(void*, void*, void*, void*);
	void (*destroyFence)(void*, void*, void*);
	int (*waitForFences)(void*, uint32_t, void*, uint32_t, uint64_t);
	int (*resetFences)(void*, uint32_t, void*);
	int (*createImage)(void*, void*, void*, void*);
	void (*destroyImage)(void*, void*, void*);
	void (*imageMemoryRequirements)(void*, void*, void*);
	int (*allocateMemory)(void*, void*, void*, void*);
	void (*freeMemory)(void*, void*, void*);
	int (*bindImageMemory)(void*, void*, void*, uint64_t);
	int (*memoryFd)(void*, void*, int*);
	int (*createSemaphore)(void*, void*, void*, void*);
	void (*destroySemaphore)(void*, void*, void*);
	int (*semaphoreFd)(void*, void*, int*);
};


struct BtrEmuVulkanInterop {  // what a platform supplies
	const char* deviceExtension;  // the device extension its sharing needs
	bool (*start)(void);  // the OpenGL context, once per process
	void (*current)(void);
	bool (*share)(struct BtrEmuVulkanDevice*, struct BtrEmuVulkanSwapchain*);  // shared image and its OpenGL framebuffer
	void (*unshare)(struct BtrEmuVulkanDevice*, struct BtrEmuVulkanSwapchain*);  // the OpenGL half of release
	void* (*glProc)(const char*);
	void (*finish)(void);
	const char* semaphoreExtension;  // null: the platform shares no semaphores and fences order the APIs
	bool (*importSemaphores)(int, int, unsigned int*, unsigned int*);  // two exported fds as OpenGL semaphores, the fds then OpenGL's
	void (*waitGl)(unsigned int, unsigned int);  // OpenGL waits on the semaphore for the texture, in GENERAL layout
	void (*signalGl)(unsigned int, unsigned int);  // OpenGL signals it after composing, flushes, and gives the context back
	void (*deleteGlSemaphore)(unsigned int);
};

struct BtrEmuVulkanState {
	int instanceCount;
	struct BtrEmuVulkanInstance instances[8];
	int deviceCount;
	struct BtrEmuVulkanDevice devices[8];
	struct BtrEmuVulkanInterop interop;
	bool debug;
};

struct BtrEmuVulkanState BtrEmuVulkan;


/* BTREMU_STRUCT_FWDS */
struct BtrEmuVulkanDevice;
struct BtrEmuVulkanFrame;
struct BtrEmuVulkanInstance;
struct BtrEmuVulkanSwapchain;
struct VkDeviceQueueInfo2;
struct VkPresentInfoKHR;
struct VkSwapchainCreateInfoKHR;
/* BTREMU_PROTOS */
void* BtrEmuVulkanCore_key(void* dispatchable);
void BtrEmuVulkanCore_bind(void* slot, void* symbol);
struct BtrEmuVulkanInstance* BtrEmuVulkanCore_instance(void* dispatchable);
struct BtrEmuVulkanDevice* BtrEmuVulkanCore_device(void* dispatchable);
void* BtrEmuVulkanCore_deviceFunction(struct BtrEmuVulkanDevice* device, const char* name);
void BtrEmuVulkanCore_bindDevice(struct BtrEmuVulkanDevice* device);
int BtrEmuVulkanCore_memoryType(struct BtrEmuVulkanDevice* device, uint32_t allowed);
void BtrEmuVulkanCore_releaseSwapchain(struct BtrEmuVulkanDevice* device, struct BtrEmuVulkanSwapchain* swapchain);
bool BtrEmuVulkanCore_commands(struct BtrEmuVulkanDevice* device, void* queue);
void BtrEmuVulkanCore_barrier(struct BtrEmuVulkanDevice* device, void* command, void* image, int oldLayout, int newLayout, uint32_t sourceAccess, uint32_t targetAccess);
void BtrEmuVulkanCore_blit(struct BtrEmuVulkanDevice* device, void* command, void* source, int sourceLayout, void* target, int targetLayout, int width, int height);
bool BtrEmuVulkanCore_submit(struct BtrEmuVulkanDevice* device, void* queue, bool withCommands, uint32_t waitCount, const void* waits);
bool BtrEmuVulkanCore_begin(struct BtrEmuVulkanDevice* device, void* command);
void BtrEmuVulkanCore_recordIn(struct BtrEmuVulkanDevice* device, void* command, struct BtrEmuVulkanSwapchain* swapchain, void* image);
void BtrEmuVulkanCore_recordOut(struct BtrEmuVulkanDevice* device, void* command, struct BtrEmuVulkanSwapchain* swapchain, void* image);
void BtrEmuVulkanCore_compose(struct BtrEmuVulkanDevice* device, void* queue, struct BtrEmuVulkanSwapchain* swapchain, uint32_t index, uint32_t waitCount, const void* waits);
struct BtrEmuVulkanSwapchain* BtrEmuVulkanCore_swapchain(struct BtrEmuVulkanDevice* device, void* handle);
bool BtrEmuVulkanCore_supports(struct BtrEmuVulkanInstance* instance, void* physical, const char* extension);
bool BtrEmuVulkanCore_createShared(struct BtrEmuVulkanDevice* device, struct BtrEmuVulkanSwapchain* swapchain, int format, const void* imageNext, const void* memoryNext);
bool BtrEmuVulkanCore_prepare(struct BtrEmuVulkanDevice* device, struct BtrEmuVulkanSwapchain* swapchain);
void BtrEmuVulkanCore_destroyInstance(void* instance, const void* allocator);
void BtrEmuVulkanCore_destroyDevice(void* device, const void* allocator);
void BtrEmuVulkanCore_recordQueue(struct BtrEmuVulkanDevice* record, void* queue, uint32_t family);
void BtrEmuVulkanCore_deviceQueue(void* device, uint32_t family, uint32_t index, void** queue);
void BtrEmuVulkanCore_deviceQueue2(void* device, const struct VkDeviceQueueInfo2* info, void** queue);
int BtrEmuVulkanCore_createSwapchain(void* device, const struct VkSwapchainCreateInfoKHR* create, const void* allocator, void** result);
void BtrEmuVulkanCore_destroySwapchain(void* device, void* swapchain, const void* allocator);
int BtrEmuVulkanCore_present(void* queue, const struct VkPresentInfoKHR* info);
int BtrEmuVulkanCore_unmapTouch(float x, float y, int clamp, float* emulatorX, float* emulatorY);
void BtrEmuVulkanCore_samplePointer(float pointerX, float pointerY, int pressed, int inside);
void BtrEmuVulkanFrames_waitSubmitted(struct BtrEmuVulkanDevice* device);
void BtrEmuVulkanFrames_discard(struct BtrEmuVulkanDevice* device);
void* BtrEmuVulkanFrames_semaphore(struct BtrEmuVulkanDevice* device, bool shared);
int BtrEmuVulkanFrames_descriptor(struct BtrEmuVulkanDevice* device, void* semaphore);
bool BtrEmuVulkanFrames_prepareRing(struct BtrEmuVulkanDevice* device, struct BtrEmuVulkanFrame* frame);
bool BtrEmuVulkanFrames_prepare(struct BtrEmuVulkanDevice* device, struct BtrEmuVulkanFrame* frame);
int BtrEmuVulkanFrames_presentFenced(struct BtrEmuVulkanDevice* device, void* queue, const struct VkPresentInfoKHR* info, struct BtrEmuVulkanSwapchain* swapchain);
bool BtrEmuVulkanFrames_available(struct BtrEmuVulkanDevice* device, const struct VkPresentInfoKHR* info);
int BtrEmuVulkanFrames_present(struct BtrEmuVulkanDevice* device, void* queue, const struct VkPresentInfoKHR* info, struct BtrEmuVulkanSwapchain* swapchain);

void (*BtrEmuVulkanCore_callable(void* address))(void);
struct BtrEmuVulkanInstance* BtrEmuVulkanCore_addInstance(void* handle, void* (*next)(void*, const char*));
int BtrEmuVulkanCore_createDevice(struct BtrEmuVulkanInstance* instance, void* physical, const struct VkDeviceCreateInfo* create, const void* allocator, void** result, int (*nextCreate)(void*, const void*, const void*, void**), void* (*nextDevice)(void*, const char*), void* setLoaderData);
void* BtrEmuVulkanCore_key(void* dispatchable) {  // the loader's dispatch table pointer: shared by a device and its queues
		return *((void**)dispatchable);
	}


void BtrEmuVulkanCore_bind(void* slot, void* symbol) {  // C11 forbids casting void* to a function pointer
		memcpy(slot, &symbol, sizeof(symbol));
	}


void (*BtrEmuVulkanCore_callable(void* address))(void) {  // a looked-up address as PFN_vkVoidFunction
		void (*result)(void);
		memcpy(&result, &address, sizeof(address));
		return result;
	}

	// The newest live instance with the object's dispatch key: a driver used directly (MoltenVK) marks
	// every object alike, and apps create a throwaway instance first to enumerate the GPUs.
struct BtrEmuVulkanInstance* BtrEmuVulkanCore_instance(void* dispatchable) {
		void* wanted = BtrEmuVulkanCore_key(dispatchable);
		for (int index = BtrEmuVulkan.instanceCount - 1; index >= 0; index--) {
			if (BtrEmuVulkan.instances[index].key == wanted) { return &BtrEmuVulkan.instances[index]; }
		}
		return NULL;
	}


	// A device from itself or one of its queues. Behind the loader both share its dispatch table
	// pointer; a driver used directly (MoltenVK) puts the same magic value in every object, so the
	// handles themselves are compared first.
struct BtrEmuVulkanDevice* BtrEmuVulkanCore_device(void* dispatchable) {
		for (int index = 0; index < BtrEmuVulkan.deviceCount; index++) {
			struct BtrEmuVulkanDevice* record = &BtrEmuVulkan.devices[index];
			if (record->key == NULL) { continue; }
			if (record->handle == dispatchable) { return record; }
			for (int queue = 0; queue < record->queueCount; queue++) {
				if (record->queues[queue] == dispatchable) { return record; }
			}
		}
		void* wanted = BtrEmuVulkanCore_key(dispatchable);
		for (int index = 0; index < BtrEmuVulkan.deviceCount; index++) {
			if (BtrEmuVulkan.devices[index].key == wanted) { return &BtrEmuVulkan.devices[index]; }
		}
		return NULL;
	}


void* BtrEmuVulkanCore_deviceFunction(struct BtrEmuVulkanDevice* device, const char* name) { return device->nextDeviceProcAddress(device->handle, name); }


void BtrEmuVulkanCore_bindDevice(struct BtrEmuVulkanDevice* device) {
		BtrEmuVulkanCore_bind(&device->destroyDevice, BtrEmuVulkanCore_deviceFunction(device, "vkDestroyDevice"));
		BtrEmuVulkanCore_bind(&device->createSwapchain, BtrEmuVulkanCore_deviceFunction(device, "vkCreateSwapchainKHR"));
		BtrEmuVulkanCore_bind(&device->destroySwapchain, BtrEmuVulkanCore_deviceFunction(device, "vkDestroySwapchainKHR"));
		BtrEmuVulkanCore_bind(&device->swapchainImages, BtrEmuVulkanCore_deviceFunction(device, "vkGetSwapchainImagesKHR"));
		BtrEmuVulkanCore_bind(&device->present, BtrEmuVulkanCore_deviceFunction(device, "vkQueuePresentKHR"));
		BtrEmuVulkanCore_bind(&device->deviceQueue, BtrEmuVulkanCore_deviceFunction(device, "vkGetDeviceQueue"));
		BtrEmuVulkanCore_bind(&device->deviceQueue2, BtrEmuVulkanCore_deviceFunction(device, "vkGetDeviceQueue2"));
		BtrEmuVulkanCore_bind(&device->createCommandPool, BtrEmuVulkanCore_deviceFunction(device, "vkCreateCommandPool"));
		BtrEmuVulkanCore_bind(&device->destroyCommandPool, BtrEmuVulkanCore_deviceFunction(device, "vkDestroyCommandPool"));
		BtrEmuVulkanCore_bind(&device->allocateCommandBuffers, BtrEmuVulkanCore_deviceFunction(device, "vkAllocateCommandBuffers"));
		BtrEmuVulkanCore_bind(&device->beginCommandBuffer, BtrEmuVulkanCore_deviceFunction(device, "vkBeginCommandBuffer"));
		BtrEmuVulkanCore_bind(&device->endCommandBuffer, BtrEmuVulkanCore_deviceFunction(device, "vkEndCommandBuffer"));
		BtrEmuVulkanCore_bind(&device->resetCommandBuffer, BtrEmuVulkanCore_deviceFunction(device, "vkResetCommandBuffer"));
		BtrEmuVulkanCore_bind(&device->pipelineBarrier, BtrEmuVulkanCore_deviceFunction(device, "vkCmdPipelineBarrier"));
		BtrEmuVulkanCore_bind(&device->blitImage, BtrEmuVulkanCore_deviceFunction(device, "vkCmdBlitImage"));
		BtrEmuVulkanCore_bind(&device->queueSubmit, BtrEmuVulkanCore_deviceFunction(device, "vkQueueSubmit"));
		BtrEmuVulkanCore_bind(&device->createFence, BtrEmuVulkanCore_deviceFunction(device, "vkCreateFence"));
		BtrEmuVulkanCore_bind(&device->destroyFence, BtrEmuVulkanCore_deviceFunction(device, "vkDestroyFence"));
		BtrEmuVulkanCore_bind(&device->waitForFences, BtrEmuVulkanCore_deviceFunction(device, "vkWaitForFences"));
		BtrEmuVulkanCore_bind(&device->resetFences, BtrEmuVulkanCore_deviceFunction(device, "vkResetFences"));
		BtrEmuVulkanCore_bind(&device->createImage, BtrEmuVulkanCore_deviceFunction(device, "vkCreateImage"));
		BtrEmuVulkanCore_bind(&device->destroyImage, BtrEmuVulkanCore_deviceFunction(device, "vkDestroyImage"));
		BtrEmuVulkanCore_bind(&device->imageMemoryRequirements, BtrEmuVulkanCore_deviceFunction(device, "vkGetImageMemoryRequirements"));
		BtrEmuVulkanCore_bind(&device->allocateMemory, BtrEmuVulkanCore_deviceFunction(device, "vkAllocateMemory"));
		BtrEmuVulkanCore_bind(&device->freeMemory, BtrEmuVulkanCore_deviceFunction(device, "vkFreeMemory"));
		BtrEmuVulkanCore_bind(&device->bindImageMemory, BtrEmuVulkanCore_deviceFunction(device, "vkBindImageMemory"));
		BtrEmuVulkanCore_bind(&device->memoryFd, BtrEmuVulkanCore_deviceFunction(device, "vkGetMemoryFdKHR"));
		BtrEmuVulkanCore_bind(&device->createSemaphore, BtrEmuVulkanCore_deviceFunction(device, "vkCreateSemaphore"));
		BtrEmuVulkanCore_bind(&device->destroySemaphore, BtrEmuVulkanCore_deviceFunction(device, "vkDestroySemaphore"));
		BtrEmuVulkanCore_bind(&device->semaphoreFd, BtrEmuVulkanCore_deviceFunction(device, "vkGetSemaphoreFdKHR"));
	}


	// ---- OpenGL side ----


int BtrEmuVulkanCore_memoryType(struct BtrEmuVulkanDevice* device, uint32_t allowed) {
		for (uint32_t index = 0u; index < device->memory.memoryTypeCount; index++) {
			if ((allowed & (1u << index)) != 0u && (device->memory.memoryTypes[index].propertyFlags & 1u) != 0u) { return (int)index; }  // DEVICE_LOCAL
		}
		for (uint32_t index = 0u; index < device->memory.memoryTypeCount; index++) {
			if ((allowed & (1u << index)) != 0u) { return (int)index; }
		}
		return -1;
	}


void BtrEmuVulkanCore_releaseSwapchain(struct BtrEmuVulkanDevice* device, struct BtrEmuVulkanSwapchain* swapchain) {
		if (swapchain->glFramebuffer != 0u || swapchain->glTexture != 0u || swapchain->glMemory != 0u) { BtrEmuVulkan.interop.unshare(device, swapchain); }
		if (swapchain->sharedImage != NULL) { device->destroyImage(device->handle, swapchain->sharedImage, NULL); }
		if (swapchain->sharedMemory != NULL) { device->freeMemory(device->handle, swapchain->sharedMemory, NULL); }
		memset(swapchain, 0, sizeof(struct BtrEmuVulkanSwapchain));
	}


bool BtrEmuVulkanCore_commands(struct BtrEmuVulkanDevice* device, void* queue) {  // one command buffer and fence on the present queue's family
		uint32_t family = 0u;
		for (int index = 0; index < device->queueCount; index++) {
			if (device->queues[index] == queue) { family = device->queueFamilies[index]; }
		}
		if (device->command != NULL && device->commandFamily == family) { return true; }
		BtrEmuVulkanFrames_discard(device);  // their command buffers belong to the old pool
		if (device->commandPool != NULL) { device->destroyCommandPool(device->handle, device->commandPool, NULL); }
		device->command = NULL;
		struct VkCommandPoolCreateInfo pool;
		memset(&pool, 0, sizeof(struct VkCommandPoolCreateInfo));
		pool.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
		pool.flags = (uint32_t)VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
		pool.queueFamilyIndex = family;
		if (device->createCommandPool(device->handle, &pool, NULL, &device->commandPool) < 0) { return false; }
		struct VkCommandBufferAllocateInfo allocate;
		memset(&allocate, 0, sizeof(struct VkCommandBufferAllocateInfo));
		allocate.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
		allocate.commandPool = device->commandPool;
		allocate.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
		allocate.commandBufferCount = 1u;
		if (device->allocateCommandBuffers(device->handle, &allocate, &device->command) < 0) { return false; }
		if (device->setLoaderData != NULL) { device->setLoaderData(device->handle, device->command); }  // a layer-made dispatchable object needs the loader's table
		if (device->fence == NULL) {
			struct VkFenceCreateInfo fence;
			memset(&fence, 0, sizeof(struct VkFenceCreateInfo));
			fence.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
			if (device->createFence(device->handle, &fence, NULL, &device->fence) < 0) { return false; }
		}
		device->commandFamily = family;
		return true;
	}


void BtrEmuVulkanCore_barrier(struct BtrEmuVulkanDevice* device, void* command, void* image, int oldLayout, int newLayout, uint32_t sourceAccess, uint32_t targetAccess) {
		struct VkImageMemoryBarrier barrier;
		memset(&barrier, 0, sizeof(struct VkImageMemoryBarrier));
		barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
		barrier.srcAccessMask = sourceAccess;
		barrier.dstAccessMask = targetAccess;
		barrier.oldLayout = oldLayout;
		barrier.newLayout = newLayout;
		barrier.srcQueueFamilyIndex = 0xFFFFFFFFu;  // VK_QUEUE_FAMILY_IGNORED
		barrier.dstQueueFamilyIndex = 0xFFFFFFFFu;
		barrier.image = image;
		barrier.subresourceRange.aspectMask = (uint32_t)VK_IMAGE_ASPECT_COLOR_BIT;
		barrier.subresourceRange.levelCount = 1u;
		barrier.subresourceRange.layerCount = 1u;
		device->pipelineBarrier(command, 0x10000u, 0x10000u, 0u, 0u, NULL, 0u, NULL, 1u, &barrier);  // ALL_COMMANDS both ways
	}


void BtrEmuVulkanCore_blit(struct BtrEmuVulkanDevice* device, void* command, void* source, int sourceLayout, void* target, int targetLayout, int width, int height) {  // flips rows
		struct VkImageBlit region;
		memset(&region, 0, sizeof(struct VkImageBlit));
		region.srcSubresource.aspectMask = (uint32_t)VK_IMAGE_ASPECT_COLOR_BIT;
		region.srcSubresource.layerCount = 1u;
		region.srcOffsets[1].x = width;
		region.srcOffsets[1].y = height;
		region.srcOffsets[1].z = 1;
		region.dstSubresource.aspectMask = (uint32_t)VK_IMAGE_ASPECT_COLOR_BIT;
		region.dstSubresource.layerCount = 1u;
		region.dstOffsets[0].y = height;
		region.dstOffsets[1].x = width;
		region.dstOffsets[1].z = 1;
		device->blitImage(command, source, sourceLayout, target, targetLayout, 1u, &region, 0);  // VK_FILTER_NEAREST
	}


bool BtrEmuVulkanCore_submit(struct BtrEmuVulkanDevice* device, void* queue, bool withCommands, uint32_t waitCount, const void* waits) {
		uint32_t stages[16];
		for (int index = 0; index < 16; index++) { stages[index] = 0x10000u; }  // ALL_COMMANDS
		struct VkSubmitInfo info;
		memset(&info, 0, sizeof(struct VkSubmitInfo));
		info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
		info.waitSemaphoreCount = waitCount > 16u ? 16u : waitCount;
		info.pWaitSemaphores = waits;
		info.pWaitDstStageMask = stages;
		if (withCommands) {
			info.commandBufferCount = 1u;
			info.pCommandBuffers = &device->command;
		}
		if (device->queueSubmit(queue, 1u, &info, device->fence) < 0) { return false; }
		void* fences[1];
		fences[0] = device->fence;
		device->waitForFences(device->handle, 1u, fences, 1u, 0xFFFFFFFFFFFFFFFFULL);
		device->resetFences(device->handle, 1u, fences);
		return true;
	}


bool BtrEmuVulkanCore_begin(struct BtrEmuVulkanDevice* device, void* command) {
		device->resetCommandBuffer(command, 0u);
		struct VkCommandBufferBeginInfo info;
		memset(&info, 0, sizeof(struct VkCommandBufferBeginInfo));
		info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
		info.flags = (uint32_t)VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
		return device->beginCommandBuffer(command, &info) >= 0;
	}


void BtrEmuVulkanCore_recordIn(struct BtrEmuVulkanDevice* device, void* command, struct BtrEmuVulkanSwapchain* swapchain, void* image) {  // the presented image into the shared one, left in GENERAL for OpenGL
		int present = 1000001002;  // VK_IMAGE_LAYOUT_PRESENT_SRC_KHR
		BtrEmuVulkanCore_barrier(device, command, image, present, 6, 0x10000u, 0x800u);  // TRANSFER_SRC_OPTIMAL
		BtrEmuVulkanCore_barrier(device, command, swapchain->sharedImage, 0, 7, 0u, 0x1000u);  // UNDEFINED -> TRANSFER_DST_OPTIMAL
		BtrEmuVulkanCore_blit(device, command, image, 6, swapchain->sharedImage, 7, swapchain->width, swapchain->height);
		BtrEmuVulkanCore_barrier(device, command, swapchain->sharedImage, 7, 1, 0x1000u, 0x18000u);  // GENERAL for OpenGL
	}


void BtrEmuVulkanCore_recordOut(struct BtrEmuVulkanDevice* device, void* command, struct BtrEmuVulkanSwapchain* swapchain, void* image) {  // the composition back into the presented image, ready to present
		int present = 1000001002;
		BtrEmuVulkanCore_barrier(device, command, swapchain->sharedImage, 1, 6, 0x18000u, 0x800u);
		BtrEmuVulkanCore_barrier(device, command, image, 6, 7, 0x800u, 0x1000u);
		BtrEmuVulkanCore_blit(device, command, swapchain->sharedImage, 6, image, 7, swapchain->width, swapchain->height);
		BtrEmuVulkanCore_barrier(device, command, image, 7, present, 0x1000u, 0x8000u);
	}


void BtrEmuVulkanCore_compose(struct BtrEmuVulkanDevice* device, void* queue, struct BtrEmuVulkanSwapchain* swapchain, uint32_t index, uint32_t waitCount, const void* waits) {  // multi-swapchain fallback: blit-in directly waits app semaphores on the GPU
		if (index >= swapchain->imageCount) { return; }
		void* image = swapchain->images[index];
		if (!BtrEmuVulkanCore_begin(device, device->command)) { return; }
		BtrEmuVulkanCore_recordIn(device, device->command, swapchain, image);
		device->endCommandBuffer(device->command);
		if (!BtrEmuVulkanCore_submit(device, queue, true, waitCount, waits)) { return; }
		BtrEmuVulkan.interop.current();
		BtrEmuCompose_compose(swapchain->width, swapchain->height, BtrEmuVulkan.interop.glProc, swapchain->glFramebuffer, 0x8CE0u);
		BtrEmuVulkan.interop.finish();
		if (!BtrEmuVulkanCore_begin(device, device->command)) { return; }
		BtrEmuVulkanCore_recordOut(device, device->command, swapchain, image);
		device->endCommandBuffer(device->command);
		BtrEmuVulkanCore_submit(device, queue, true, 0u, NULL);
	}


struct BtrEmuVulkanSwapchain* BtrEmuVulkanCore_swapchain(struct BtrEmuVulkanDevice* device, void* handle) {
		for (int index = 0; index < device->swapchainCount; index++) {
			if (device->swapchains[index].handle == handle) { return &device->swapchains[index]; }
		}
		return NULL;
	}


bool BtrEmuVulkanCore_supports(struct BtrEmuVulkanInstance* instance, void* physical, const char* extension) {
		uint32_t count = 0u;
		instance->enumerateDeviceExtensions(physical, NULL, &count, NULL);
		if (count == 0u) { return false; }
		struct VkExtensionProperties* properties = (struct VkExtensionProperties*)calloc((size_t)count, sizeof(struct VkExtensionProperties));
		instance->enumerateDeviceExtensions(physical, NULL, &count, properties);
		bool found = false;
		for (uint32_t index = 0u; index < count; index++) {
			if (strcmp(properties[index].extensionName, extension) == 0) { found = true; }
		}
		free(properties);
		return found;
	}


	// The shared image at the swapchain's size: imageNext and memoryNext carry the platform's export
	// structures. Its memory is a dedicated allocation, as every external-memory import expects.
bool BtrEmuVulkanCore_createShared(struct BtrEmuVulkanDevice* device, struct BtrEmuVulkanSwapchain* swapchain, int format, const void* imageNext, const void* memoryNext) {
		struct VkImageCreateInfo image;
		memset(&image, 0, sizeof(struct VkImageCreateInfo));
		image.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
		image.pNext = imageNext;
		image.imageType = VK_IMAGE_TYPE_2D;
		image.format = format;
		image.extent.width = (uint32_t)swapchain->width;
		image.extent.height = (uint32_t)swapchain->height;
		image.extent.depth = 1u;
		image.mipLevels = 1u;
		image.arrayLayers = 1u;
		image.samples = VK_SAMPLE_COUNT_1_BIT;
		image.tiling = VK_IMAGE_TILING_OPTIMAL;
		image.usage = 0x17u;  // TRANSFER_SRC | TRANSFER_DST | SAMPLED | COLOR_ATTACHMENT
		image.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
		image.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
		if (device->createImage(device->handle, &image, NULL, &swapchain->sharedImage) < 0) { return false; }
		struct VkMemoryRequirements requirements;
		device->imageMemoryRequirements(device->handle, swapchain->sharedImage, &requirements);
		int type = BtrEmuVulkanCore_memoryType(device, requirements.memoryTypeBits);
		if (type < 0) { return false; }
		struct VkMemoryDedicatedAllocateInfo dedicated;
		memset(&dedicated, 0, sizeof(struct VkMemoryDedicatedAllocateInfo));
		dedicated.sType = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO;
		dedicated.pNext = memoryNext;
		dedicated.image = swapchain->sharedImage;
		struct VkMemoryAllocateInfo allocation;
		memset(&allocation, 0, sizeof(struct VkMemoryAllocateInfo));
		allocation.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
		allocation.pNext = &dedicated;
		allocation.allocationSize = requirements.size;
		allocation.memoryTypeIndex = (uint32_t)type;
		if (device->allocateMemory(device->handle, &allocation, NULL, &swapchain->sharedMemory) < 0) { return false; }
		swapchain->sharedSize = (uint64_t)requirements.size;
		return device->bindImageMemory(device->handle, swapchain->sharedImage, swapchain->sharedMemory, 0ULL) >= 0;
	}


bool BtrEmuVulkanCore_prepare(struct BtrEmuVulkanDevice* device, struct BtrEmuVulkanSwapchain* swapchain) {
		if (swapchain->ready) { return true; }
		if (swapchain->failed || !BtrEmuVulkan.interop.start()) { return false; }
		swapchain->failed = true;  // until sharing succeeds
		swapchain->imageCount = 16u;
		if (device->swapchainImages(device->handle, swapchain->handle, &swapchain->imageCount, swapchain->images) < 0) { return false; }
		if (!BtrEmuVulkan.interop.share(device, swapchain)) { return false; }
		swapchain->failed = false;
		swapchain->ready = true;
		return true;
	}


	// ---- hook bodies shared by the entry points ----

struct BtrEmuVulkanInstance* BtrEmuVulkanCore_addInstance(void* handle, void* (*next)(void*, const char*)) {
		BtrEmuVulkan.debug = getenv("BTREMU_RENDER_DEBUG") != NULL;
		struct BtrEmuVulkanInstance* record = NULL;
		for (int index = 0; index < BtrEmuVulkan.instanceCount; index++) {  // a destroyed instance's slot
			if (BtrEmuVulkan.instances[index].key == NULL) { record = &BtrEmuVulkan.instances[index]; }
		}
		if (record == NULL) {
			if (BtrEmuVulkan.instanceCount >= 8) { return NULL; }
			record = &BtrEmuVulkan.instances[BtrEmuVulkan.instanceCount];
			BtrEmuVulkan.instanceCount = BtrEmuVulkan.instanceCount + 1;
		}
		memset(record, 0, sizeof(struct BtrEmuVulkanInstance));
		record->handle = handle;
		record->key = BtrEmuVulkanCore_key(handle);
		record->nextInstanceProcAddress = next;
		BtrEmuVulkanCore_bind(&record->destroy, next(handle, "vkDestroyInstance"));
		BtrEmuVulkanCore_bind(&record->enumerateDeviceExtensions, next(handle, "vkEnumerateDeviceExtensionProperties"));
		BtrEmuVulkanCore_bind(&record->memoryProperties, next(handle, "vkGetPhysicalDeviceMemoryProperties"));
		BtrEmuVulkanCore_bind(&record->surfaceCapabilities, next(handle, "vkGetPhysicalDeviceSurfaceCapabilitiesKHR"));
		return record;
	}

	// vkCreateDevice with the sharing extension added when the device offers it.
	int BtrEmuVulkanCore_createDevice(struct BtrEmuVulkanInstance* instance, void* physical, const struct VkDeviceCreateInfo* create, const void* allocator, void** result, int (*nextCreate)(void*, const void*, const void*, void**), void* (*nextDevice)(void*, const char*), void* setLoaderData) {
		struct BtrEmuVulkanDevice* slot = NULL;
		for (int index = 0; index < BtrEmuVulkan.deviceCount; index++) {  // reclaim a destroyed device's slot
			if (BtrEmuVulkan.devices[index].key == NULL) { slot = &BtrEmuVulkan.devices[index]; break; }
		}
		if (slot == NULL && BtrEmuVulkan.deviceCount >= 8) { return nextCreate(physical, create, allocator, result); }
		bool interop = BtrEmuCompose_enabled() && BtrEmuVulkanCore_supports(instance, physical, BtrEmuVulkan.interop.deviceExtension);
		struct VkDeviceCreateInfo copy;
		memcpy(&copy, create, sizeof(struct VkDeviceCreateInfo));
		uint32_t requested = create->enabledExtensionCount;
		char** extensions = (char**)calloc((size_t)(requested + 3u), sizeof(char*));
		if (extensions == NULL) { return nextCreate(physical, create, allocator, result); }
		uint32_t count = 0u;
		bool present = false;
		for (uint32_t index = 0u; index < requested; index++) {
			extensions[count] = (char*)create->ppEnabledExtensionNames[index];
			if (strcmp(extensions[count], BtrEmuVulkan.interop.deviceExtension) == 0) { present = true; }
			count = count + 1u;
		}
		if (interop && !present) {
			extensions[count] = (char*)BtrEmuVulkan.interop.deviceExtension;
			count = count + 1u;
		}
		bool semaphores = interop && BtrEmuVulkan.interop.semaphoreExtension != NULL && BtrEmuVulkanCore_supports(instance, physical, BtrEmuVulkan.interop.semaphoreExtension) && BtrEmuVulkanCore_supports(instance, physical, "VK_KHR_external_semaphore");
		char* semaphoreNames[2];
		semaphoreNames[0] = (char*)"VK_KHR_external_semaphore";  // core since 1.1; named for an app that asked for 1.0
		semaphoreNames[1] = (char*)BtrEmuVulkan.interop.semaphoreExtension;
		for (int name = 0; semaphores && name < 2; name++) {
			bool listed = false;
			for (uint32_t index = 0u; index < count; index++) {
				if (strcmp(extensions[index], semaphoreNames[name]) == 0) { listed = true; }
			}
			if (!listed) {
				extensions[count] = semaphoreNames[name];
				count = count + 1u;
			}
		}
		copy.enabledExtensionCount = count;
		copy.ppEnabledExtensionNames = extensions;
		int status = nextCreate(physical, &copy, allocator, result);
		free(extensions);
		if (status < 0) { return status; }
		struct BtrEmuVulkanDevice* record = slot;
		if (record == NULL) {
			record = &BtrEmuVulkan.devices[BtrEmuVulkan.deviceCount];
			BtrEmuVulkan.deviceCount = BtrEmuVulkan.deviceCount + 1;
		}
		memset(record, 0, sizeof(struct BtrEmuVulkanDevice));
		record->handle = *result;
		record->physical = physical;
		record->key = BtrEmuVulkanCore_key(*result);
		record->interop = interop;
		record->semaphores = semaphores;
		record->nextDeviceProcAddress = nextDevice;
		record->surfaceCapabilities = instance->surfaceCapabilities;
		if (setLoaderData != NULL) { BtrEmuVulkanCore_bind(&record->setLoaderData, setLoaderData); }
		instance->memoryProperties(physical, &record->memory);
		BtrEmuVulkanCore_bindDevice(record);
		if (BtrEmuVulkan.debug) { fprintf(stderr, "btremu-vulkan: device %s%s\n", interop ? "composes at present" : "presents unchanged (no sharing extension or no BTREMU_RENDER_SYSTEM_ID)", semaphores ? ", ordered by shared semaphores" : ""); }
		return status;
	}

void BtrEmuVulkanCore_destroyInstance(void* instance, const void* allocator) {
		struct BtrEmuVulkanInstance* record = NULL;
		for (int index = 0; index < BtrEmuVulkan.instanceCount; index++) {  // by handle: MoltenVK's dispatch keys are all alike
			if (BtrEmuVulkan.instances[index].handle == instance && BtrEmuVulkan.instances[index].key != NULL) { record = &BtrEmuVulkan.instances[index]; }
		}
		if (record == NULL) { return; }
		void (*destroy)(void*, const void*);
		memcpy(&destroy, &record->destroy, sizeof(destroy));
		record->key = NULL;
		record->handle = NULL;
		destroy(instance, allocator);
	}


void BtrEmuVulkanCore_destroyDevice(void* device, const void* allocator) {
		struct BtrEmuVulkanDevice* record = BtrEmuVulkanCore_device(device);
		if (record == NULL) { return; }
		for (int index = 0; index < record->swapchainCount; index++) { BtrEmuVulkanCore_releaseSwapchain(record, &record->swapchains[index]); }
		BtrEmuVulkanFrames_discard(record);
		if (record->fence != NULL) { record->destroyFence(record->handle, record->fence, NULL); }
		if (record->commandPool != NULL) { record->destroyCommandPool(record->handle, record->commandPool, NULL); }
		void (*destroy)(void*, const void*);
		memcpy(&destroy, &record->destroyDevice, sizeof(destroy));
		record->key = NULL;
		record->handle = NULL;
		destroy(device, allocator);
	}


void BtrEmuVulkanCore_recordQueue(struct BtrEmuVulkanDevice* record, void* queue, uint32_t family) {
		if (record->queueCount < 16) {
			record->queues[record->queueCount] = queue;
			record->queueFamilies[record->queueCount] = family;
			record->queueCount = record->queueCount + 1;
		}
	}


void BtrEmuVulkanCore_deviceQueue(void* device, uint32_t family, uint32_t index, void** queue) {
		struct BtrEmuVulkanDevice* record = BtrEmuVulkanCore_device(device);
		if (record == NULL) { return; }
		record->deviceQueue(device, family, index, queue);
		BtrEmuVulkanCore_recordQueue(record, *queue, family);
	}


void BtrEmuVulkanCore_deviceQueue2(void* device, const struct VkDeviceQueueInfo2* info, void** queue) {
		struct BtrEmuVulkanDevice* record = BtrEmuVulkanCore_device(device);
		if (record == NULL) { return; }
		record->deviceQueue2(device, info, queue);
		BtrEmuVulkanCore_recordQueue(record, *queue, info->queueFamilyIndex);
	}


int BtrEmuVulkanCore_createSwapchain(void* device, const struct VkSwapchainCreateInfoKHR* create, const void* allocator, void** result) {
		struct BtrEmuVulkanDevice* record = BtrEmuVulkanCore_device(device);
		if (record == NULL) { return -3; }
		struct VkSwapchainCreateInfoKHR copy;
		memcpy(&copy, create, sizeof(struct VkSwapchainCreateInfoKHR));
		bool swapchainInterop = record->interop;
		if (swapchainInterop && record->surfaceCapabilities != NULL && record->physical != NULL && create->surface != NULL) {
			struct VkSurfaceCapabilitiesKHR capabilities;
			memset(&capabilities, 0, sizeof(struct VkSurfaceCapabilitiesKHR));
			if (record->surfaceCapabilities(record->physical, (void*)create->surface, &capabilities) < 0 || ((uint32_t)capabilities.supportedUsageFlags & 0x3u) != 0x3u) {
				swapchainInterop = false;
				if (BtrEmuVulkan.debug) { fprintf(stderr, "btremu-vulkan: surface lacks TRANSFER_SRC|TRANSFER_DST usage (0x%x); presenting unchanged\n", (unsigned int)capabilities.supportedUsageFlags); }
			}
		}
		if (swapchainInterop) { copy.imageUsage = (uint32_t)copy.imageUsage | 0x3u; }  // TRANSFER_SRC | TRANSFER_DST
		int status = record->createSwapchain(device, &copy, allocator, result);
		if (status < 0 || !swapchainInterop) { return status; }
		struct BtrEmuVulkanSwapchain* swapchain = NULL;
		for (int index = 0; index < record->swapchainCount; index++) {
			if (record->swapchains[index].handle == NULL) { swapchain = &record->swapchains[index]; }
		}
		if (swapchain == NULL && record->swapchainCount < 8) {
			swapchain = &record->swapchains[record->swapchainCount];
			record->swapchainCount = record->swapchainCount + 1;
		}
		if (swapchain != NULL) {
			memset(swapchain, 0, sizeof(struct BtrEmuVulkanSwapchain));
			swapchain->handle = *result;
			swapchain->width = (int)create->imageExtent.width;
			swapchain->height = (int)create->imageExtent.height;
			swapchain->format = (int)create->imageFormat;
		}
		return status;
	}


void BtrEmuVulkanCore_destroySwapchain(void* device, void* swapchain, const void* allocator) {
		struct BtrEmuVulkanDevice* record = BtrEmuVulkanCore_device(device);
		if (record == NULL) { return; }
		BtrEmuVulkanFrames_waitSubmitted(record);  // drain any async blit-out still reading the outgoing swapchain's shared image
		struct BtrEmuVulkanSwapchain* tracked = BtrEmuVulkanCore_swapchain(record, swapchain);
		if (tracked != NULL) { BtrEmuVulkanCore_releaseSwapchain(record, tracked); }
		record->destroySwapchain(device, swapchain, allocator);
	}


int BtrEmuVulkanCore_present(void* queue, const struct VkPresentInfoKHR* info) {
		struct BtrEmuVulkanDevice* record = BtrEmuVulkanCore_device(queue);
		if (record == NULL) { return -3; }
		if (!record->interop) { return record->present(queue, info); }
		if (info->swapchainCount == 1u) {
			struct BtrEmuVulkanSwapchain* single = BtrEmuVulkanCore_swapchain(record, (void*)info->pSwapchains[0]);
			if (single != NULL && BtrEmuCompose_passthrough(single->width, single->height)) {
				return record->present(queue, info);
			}
		}
		if (!BtrEmuVulkanCore_commands(record, queue)) { return record->present(queue, info); }
		if (BtrEmuVulkanFrames_available(record, info)) {
			struct BtrEmuVulkanSwapchain* chained = BtrEmuVulkanCore_swapchain(record, (void*)info->pSwapchains[0]);
			if (chained != NULL && BtrEmuVulkanCore_prepare(record, chained)) {
				int result = BtrEmuVulkanFrames_present(record, queue, info, chained);
				if (result != 1) { return result; }
			}
		}
		if (info->swapchainCount == 1u && record->createSemaphore != NULL) {
			struct BtrEmuVulkanSwapchain* single = BtrEmuVulkanCore_swapchain(record, (void*)info->pSwapchains[0]);
			if (single != NULL && BtrEmuVulkanCore_prepare(record, single)) {
				int result = BtrEmuVulkanFrames_presentFenced(record, queue, info, single);
				if (result != 1) { return result; }
			}
		}
		bool composed = false;
		for (uint32_t index = 0u; index < info->swapchainCount; index++) {
			struct BtrEmuVulkanSwapchain* swapchain = BtrEmuVulkanCore_swapchain(record, (void*)info->pSwapchains[index]);
			if (swapchain == NULL || !BtrEmuVulkanCore_prepare(record, swapchain)) { continue; }
			uint32_t waitCount = composed ? 0u : info->waitSemaphoreCount;
			const void* waits = composed ? NULL : (const void*)info->pWaitSemaphores;
			composed = true;
			BtrEmuVulkanCore_compose(record, queue, swapchain, info->pImageIndices[index], waitCount, waits);
		}
		if (!composed) { return record->present(queue, info); }
		struct VkPresentInfoKHR copy;
		memcpy(&copy, info, sizeof(struct VkPresentInfoKHR));
		copy.waitSemaphoreCount = 0u;  // already waited, and the composed image is complete
		copy.pWaitSemaphores = NULL;
		return record->present(queue, &copy);
	}


	// A click on the composed picture back to where the emulator drew its touch screen (Azahar's
	// btremu-touch patch): 1 mapped, 0 off that screen, -1 nothing composed yet.
int BtrEmuVulkanCore_unmapTouch(float x, float y, int clamp, float* emulatorX, float* emulatorY) {
		int result = BtrEmuCompose_unmap(x, y, clamp != 0, emulatorX, emulatorY);
		if (BtrEmuVulkan.debug) { fprintf(stderr, "btremu-vulkan: touch %.0f,%.0f -> %d %.0f,%.0f\n", x, y, result, result > 0 ? *emulatorX : 0.0f, result > 0 ? *emulatorY : 0.0f); }
		return result;
	}


	// The emulator's window pointer on every mouse move, press, release and leave (Azahar's
	// btremu-touch patch), for the cursor BTREmu draws on the next composed frame.
void BtrEmuVulkanCore_samplePointer(float pointerX, float pointerY, int pressed, int inside) { BtrEmuCompose_sample(pointerX, pointerY, pressed != 0, inside != 0); }



  // the semaphore-chained composition: three frames in flight, a CPU wait only when one comes round again
void BtrEmuVulkanFrames_waitSubmitted(struct BtrEmuVulkanDevice* device) {
		for (int index = 0; index < BTREMU_VULKAN_FRAMES; index++) {
			struct BtrEmuVulkanFrame* frame = &device->frames[index];
			if (frame->submitted && frame->fence != NULL) {
				void* fences[1];
				fences[0] = frame->fence;
				device->waitForFences(device->handle, 1u, fences, 1u, 0xFFFFFFFFFFFFFFFFULL);
				device->resetFences(device->handle, 1u, fences);
				frame->submitted = false;
			}
		}
	}


void BtrEmuVulkanFrames_discard(struct BtrEmuVulkanDevice* device) {
		for (int index = 0; index < BTREMU_VULKAN_FRAMES; index++) {
			struct BtrEmuVulkanFrame* frame = &device->frames[index];
			if (frame->submitted && frame->fence != NULL) {
				void* fences[1];
				fences[0] = frame->fence;
				device->waitForFences(device->handle, 1u, fences, 1u, 0xFFFFFFFFFFFFFFFFULL);  // teardown only: nothing it holds is in use after this
			}
			if (frame->fence != NULL) { device->destroyFence(device->handle, frame->fence, NULL); }
			void* semaphores[3];
			semaphores[0] = frame->toGl;
			semaphores[1] = frame->fromGl;
			semaphores[2] = frame->ready;
			for (int which = 0; which < 3; which++) {
				if (semaphores[which] != NULL && device->destroySemaphore != NULL) { device->destroySemaphore(device->handle, semaphores[which], NULL); }
			}
			if (BtrEmuVulkan.interop.deleteGlSemaphore != NULL) {
				if (frame->glToGl != 0u) { BtrEmuVulkan.interop.deleteGlSemaphore(frame->glToGl); }
				if (frame->glFromGl != 0u) { BtrEmuVulkan.interop.deleteGlSemaphore(frame->glFromGl); }
			}
			memset(frame, 0, sizeof(struct BtrEmuVulkanFrame));  // the command buffers go with their pool
		}
		device->frameIndex = 0;
	}


void* BtrEmuVulkanFrames_semaphore(struct BtrEmuVulkanDevice* device, bool shared) {
		struct VkExportSemaphoreCreateInfo exported;
		memset(&exported, 0, sizeof(struct VkExportSemaphoreCreateInfo));
		exported.sType = 1000077000;  // VK_STRUCTURE_TYPE_EXPORT_SEMAPHORE_CREATE_INFO
		exported.handleTypes = 1u;  // VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_OPAQUE_FD_BIT
		struct VkSemaphoreCreateInfo info;
		memset(&info, 0, sizeof(struct VkSemaphoreCreateInfo));
		info.sType = 9;  // VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO
		if (shared) { info.pNext = &exported; }
		void* made = NULL;
		if (device->createSemaphore(device->handle, &info, NULL, &made) < 0) { return NULL; }
		return made;
	}


int BtrEmuVulkanFrames_descriptor(struct BtrEmuVulkanDevice* device, void* semaphore) {
		struct VkSemaphoreGetFdInfoKHR info;
		memset(&info, 0, sizeof(struct VkSemaphoreGetFdInfoKHR));
		info.sType = 1000079001;  // VK_STRUCTURE_TYPE_SEMAPHORE_GET_FD_INFO_KHR
		info.semaphore = semaphore;
		info.handleType = 1u;
		int result = -1;
		if (device->semaphoreFd(device->handle, &info, &result) < 0) { return -1; }
		return result;
	}


bool BtrEmuVulkanFrames_prepareRing(struct BtrEmuVulkanDevice* device, struct BtrEmuVulkanFrame* frame) {  // per-slot command buffers, fence and local ready semaphore for async blit-out present
		if (frame->ringReady) { return true; }
		struct VkCommandBufferAllocateInfo allocate;
		memset(&allocate, 0, sizeof(struct VkCommandBufferAllocateInfo));
		allocate.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
		allocate.commandPool = device->commandPool;
		allocate.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
		allocate.commandBufferCount = 2u;
		if (frame->commands[0] == NULL) {
			if (device->allocateCommandBuffers(device->handle, &allocate, frame->commands) < 0) { return false; }
			for (int which = 0; which < 2; which++) {
				if (device->setLoaderData != NULL) { device->setLoaderData(device->handle, frame->commands[which]); }
			}
		}
		if (frame->fence == NULL) {
			struct VkFenceCreateInfo fence;
			memset(&fence, 0, sizeof(struct VkFenceCreateInfo));
			fence.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
			if (device->createFence(device->handle, &fence, NULL, &frame->fence) < 0) { return false; }
		}
		if (frame->ready == NULL) {
			frame->ready = BtrEmuVulkanFrames_semaphore(device, false);
			if (frame->ready == NULL) { return false; }
		}
		frame->ringReady = true;
		return true;
	}


bool BtrEmuVulkanFrames_prepare(struct BtrEmuVulkanDevice* device, struct BtrEmuVulkanFrame* frame) {  // once per frame slot: its command buffers, fence and the three semaphores, two shared with OpenGL
		if (frame->shared) { return true; }
		if (!BtrEmuVulkanFrames_prepareRing(device, frame)) { return false; }
		if (frame->toGl == NULL) { frame->toGl = BtrEmuVulkanFrames_semaphore(device, true); }
		if (frame->fromGl == NULL) { frame->fromGl = BtrEmuVulkanFrames_semaphore(device, true); }
		if (frame->toGl == NULL || frame->fromGl == NULL || frame->ready == NULL) {
			if (BtrEmuVulkan.debug) { fprintf(stderr, "btremu-vulkan: the driver made no exportable semaphore\n"); }
			return false;
		}
		int toGl = BtrEmuVulkanFrames_descriptor(device, frame->toGl);
		int fromGl = BtrEmuVulkanFrames_descriptor(device, frame->fromGl);
		if (toGl < 0 || fromGl < 0) {
			if (BtrEmuVulkan.debug) { fprintf(stderr, "btremu-vulkan: the driver exported no semaphore fd\n"); }
			if (toGl >= 0) { close(toGl); }
			if (fromGl >= 0) { close(fromGl); }
			return false;
		}
		BtrEmuVulkan.interop.current();
		bool imported = BtrEmuVulkan.interop.importSemaphores(toGl, fromGl, &frame->glToGl, &frame->glFromGl);
		BtrEmuVulkan.interop.finish();
		if (!imported) {  // OpenGL took neither: the fds are still BTREmu's
			if (BtrEmuVulkan.debug) { fprintf(stderr, "btremu-vulkan: OpenGL lacks GL_EXT_semaphore_fd\n"); }
			close(toGl);
			close(fromGl);
		}
		frame->shared = imported;
		return imported;
	}


	// Single-swapchain present for platforms without shared GL/Vulkan semaphores (macOS MoltenVK + CGL IOSurface):
	// blit-in directly waits app semaphores on the GPU (no empty drain submit), GL syncs with a fence (no glFinish),
	// and blit-out submits asynchronously to the 3-frame ring signalling frame->ready for vkQueuePresentKHR.
int BtrEmuVulkanFrames_presentFenced(struct BtrEmuVulkanDevice* device, void* queue, const struct VkPresentInfoKHR* info, struct BtrEmuVulkanSwapchain* swapchain) {
		uint32_t index = info->pImageIndices[0];
		if (index >= swapchain->imageCount) { return 1; }
		struct BtrEmuVulkanFrame* frame = &device->frames[device->frameIndex];
		if (!BtrEmuVulkanFrames_prepareRing(device, frame)) { return 1; }
		void* fences[1];
		fences[0] = frame->fence;
		if (frame->submitted) {  // three presents ago: long done unless the GPU is three frames behind
			device->waitForFences(device->handle, 1u, fences, 1u, 0xFFFFFFFFFFFFFFFFULL);
			device->resetFences(device->handle, 1u, fences);
			frame->submitted = false;
		}
		void* image = swapchain->images[index];
		uint32_t stages[16];
		for (int stage = 0; stage < 16; stage++) { stages[stage] = 0x10000u; }  // ALL_COMMANDS
		if (!BtrEmuVulkanCore_begin(device, frame->commands[0])) { return 1; }
		BtrEmuVulkanCore_recordIn(device, frame->commands[0], swapchain, image);
		device->endCommandBuffer(frame->commands[0]);
		struct VkSubmitInfo blitIn;
		memset(&blitIn, 0, sizeof(struct VkSubmitInfo));
		blitIn.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
		blitIn.waitSemaphoreCount = info->waitSemaphoreCount > 16u ? 16u : info->waitSemaphoreCount;
		blitIn.pWaitSemaphores = info->pWaitSemaphores;
		blitIn.pWaitDstStageMask = stages;
		blitIn.commandBufferCount = 1u;
		blitIn.pCommandBuffers = &frame->commands[0];
		if (device->queueSubmit(queue, 1u, &blitIn, device->fence) < 0) { return 1; }
		void* inFence[1];
		inFence[0] = device->fence;
		device->waitForFences(device->handle, 1u, inFence, 1u, 0xFFFFFFFFFFFFFFFFULL);
		device->resetFences(device->handle, 1u, inFence);
		BtrEmuVulkan.interop.current();
		BtrEmuCompose_compose(swapchain->width, swapchain->height, BtrEmuVulkan.interop.glProc, swapchain->glFramebuffer, 0x8CE0u);
		BtrEmuVulkan.interop.finish();  // GL fence sync + flush on macOS, never glFinish
		if (!BtrEmuVulkanCore_begin(device, frame->commands[1])) { return -4; }
		BtrEmuVulkanCore_recordOut(device, frame->commands[1], swapchain, image);
		device->endCommandBuffer(frame->commands[1]);
		struct VkSubmitInfo blitOut;
		memset(&blitOut, 0, sizeof(struct VkSubmitInfo));
		blitOut.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
		blitOut.commandBufferCount = 1u;
		blitOut.pCommandBuffers = &frame->commands[1];
		blitOut.signalSemaphoreCount = 1u;
		blitOut.pSignalSemaphores = &frame->ready;
		if (device->queueSubmit(queue, 1u, &blitOut, frame->fence) < 0) { return -4; }
		frame->submitted = true;
		device->frameIndex = (device->frameIndex + 1) % BTREMU_VULKAN_FRAMES;
		struct VkPresentInfoKHR copy;
		memcpy(&copy, info, sizeof(struct VkPresentInfoKHR));
		copy.waitSemaphoreCount = 1u;
		copy.pWaitSemaphores = &frame->ready;
		return device->present(queue, &copy);
	}


bool BtrEmuVulkanFrames_available(struct BtrEmuVulkanDevice* device, const struct VkPresentInfoKHR* info) { return device->semaphores && !device->semaphoresFailed && BtrEmuVulkan.interop.importSemaphores != NULL && info->swapchainCount == 1u && device->createSemaphore != NULL && device->semaphoreFd != NULL; }


	// One swapchain's present with the GPU ordering every step: returns the present's result, or 1 when this
	// frame could not be set up (the caller composes with fences instead).
int BtrEmuVulkanFrames_present(struct BtrEmuVulkanDevice* device, void* queue, const struct VkPresentInfoKHR* info, struct BtrEmuVulkanSwapchain* swapchain) {
		uint32_t index = info->pImageIndices[0];
		if (index >= swapchain->imageCount) { return 1; }
		struct BtrEmuVulkanFrame* frame = &device->frames[device->frameIndex];
		if (!BtrEmuVulkanFrames_prepare(device, frame)) {
			device->semaphoresFailed = true;
			if (BtrEmuVulkan.debug) { fprintf(stderr, "btremu-vulkan: shared semaphores unavailable; composing with fences\n"); }
			return 1;
		}
		void* fences[1];
		fences[0] = frame->fence;
		if (frame->submitted) {  // three presents ago: long done unless the GPU is three frames behind
			device->waitForFences(device->handle, 1u, fences, 1u, 0xFFFFFFFFFFFFFFFFULL);
			device->resetFences(device->handle, 1u, fences);
			frame->submitted = false;
		}
		void* image = swapchain->images[index];
		uint32_t stages[16];
		for (int stage = 0; stage < 16; stage++) { stages[stage] = 0x10000u; }  // ALL_COMMANDS
		if (!BtrEmuVulkanCore_begin(device, frame->commands[0])) { return 1; }
		BtrEmuVulkanCore_recordIn(device, frame->commands[0], swapchain, image);
		device->endCommandBuffer(frame->commands[0]);
		struct VkSubmitInfo blitIn;
		memset(&blitIn, 0, sizeof(struct VkSubmitInfo));
		blitIn.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
		blitIn.waitSemaphoreCount = info->waitSemaphoreCount > 16u ? 16u : info->waitSemaphoreCount;  // the app's rendering
		blitIn.pWaitSemaphores = info->pWaitSemaphores;
		blitIn.pWaitDstStageMask = stages;
		blitIn.commandBufferCount = 1u;
		blitIn.pCommandBuffers = &frame->commands[0];
		blitIn.signalSemaphoreCount = 1u;
		blitIn.pSignalSemaphores = &frame->toGl;
		if (device->queueSubmit(queue, 1u, &blitIn, NULL) < 0) { return 1; }
		BtrEmuVulkan.interop.current();
		BtrEmuVulkan.interop.waitGl(frame->glToGl, swapchain->glTexture);
		BtrEmuCompose_compose(swapchain->width, swapchain->height, BtrEmuVulkan.interop.glProc, swapchain->glFramebuffer, 0x8CE0u);
		BtrEmuVulkan.interop.signalGl(frame->glFromGl, swapchain->glTexture);  // flushed, never finished: the GPU orders the rest
		if (!BtrEmuVulkanCore_begin(device, frame->commands[1])) { return 1; }
		BtrEmuVulkanCore_recordOut(device, frame->commands[1], swapchain, image);
		device->endCommandBuffer(frame->commands[1]);
		struct VkSubmitInfo blitOut;
		memset(&blitOut, 0, sizeof(struct VkSubmitInfo));
		blitOut.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
		blitOut.waitSemaphoreCount = 1u;
		blitOut.pWaitSemaphores = &frame->fromGl;
		blitOut.pWaitDstStageMask = stages;
		blitOut.commandBufferCount = 1u;
		blitOut.pCommandBuffers = &frame->commands[1];
		blitOut.signalSemaphoreCount = 1u;
		blitOut.pSignalSemaphores = &frame->ready;
		if (device->queueSubmit(queue, 1u, &blitOut, frame->fence) < 0) { return -4; }  // VK_ERROR_DEVICE_LOST territory: the blit in already waited the app's semaphores
		frame->submitted = true;
		device->frameIndex = (device->frameIndex + 1) % BTREMU_VULKAN_FRAMES;
		struct VkPresentInfoKHR copy;
		memcpy(&copy, info, sizeof(struct VkPresentInfoKHR));
		copy.waitSemaphoreCount = 1u;
		copy.pWaitSemaphores = &frame->ready;
		return device->present(queue, &copy);
	}


