#include "vk_fsr.h"
#include "vk_core.h"
#include "vk_common.h"
#include "vk_logs.h"
#include "vulkan/VCombuf.h"
#include "vulkan/VDevice.h"
#include "vulkan/VImage.h"
#include "vulkan/VBarrier.h"

#define LOG_MODULE rt

#if XASH_WIN32 && XASH_64BIT

#include "../../3rdparty/fidelityfx/include/ffx_api/ffx_upscale.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <float.h>

// ffx_api_vk.h isn't valid C, this is the only thing needed from it
#define FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_VK 0x0000003u
struct ffxCreateBackendVKDesc {
	ffxCreateContextDescHeader header;
	VkDevice vkDevice;
	VkPhysicalDevice vkPhysicalDevice;
	PFN_vkGetDeviceProcAddr vkDeviceProcAddr;
};

static struct {
	HMODULE library;
	PfnFfxCreateContext createContext;
	PfnFfxDestroyContext destroyContext;
	PfnFfxQuery query;
	PfnFfxDispatch dispatch;

	ffxContext context;
	struct FfxApiDimensions2D max_size, max_out_size;
	qboolean failed;
	int gpu_scope;
} g_fsr;

static void onMessage( uint32_t type, const wchar_t *message ) {
	char text[512];
	if (0 == WideCharToMultiByte(CP_UTF8, 0, message, -1, text, sizeof(text), NULL, NULL))
		return;
	WARN("FSR: %s", text);
}

qboolean R_FsrInit( void ) {
	memset(&g_fsr, 0, sizeof(g_fsr));

	g_fsr.library = LoadLibraryA("amd_fidelityfx_vk.dll");
	if (!g_fsr.library) {
		WARN("amd_fidelityfx_vk.dll is not found, FSR is not available");
		return false;
	}

	g_fsr.createContext = (PfnFfxCreateContext)(void*)GetProcAddress(g_fsr.library, "ffxCreateContext");
	g_fsr.destroyContext = (PfnFfxDestroyContext)(void*)GetProcAddress(g_fsr.library, "ffxDestroyContext");
	g_fsr.query = (PfnFfxQuery)(void*)GetProcAddress(g_fsr.library, "ffxQuery");
	g_fsr.dispatch = (PfnFfxDispatch)(void*)GetProcAddress(g_fsr.library, "ffxDispatch");
	if (!g_fsr.createContext || !g_fsr.destroyContext || !g_fsr.query || !g_fsr.dispatch) {
		ERR("amd_fidelityfx_vk.dll is not usable, FSR is not available");
		R_FsrShutdown();
		return false;
	}

	g_fsr.gpu_scope = R_VkGpuScope_Register("fsr");
	return true;
}

static void destroyContext( void ) {
	if (!g_fsr.context)
		return;
	XVK_CHECK(vkDeviceWaitIdle(vk_core.device));
	g_fsr.destroyContext(&g_fsr.context, NULL);
	g_fsr.context = NULL;
}

void R_FsrShutdown( void ) {
	destroyContext();
	if (g_fsr.library)
		FreeLibrary(g_fsr.library);
	memset(&g_fsr, 0, sizeof(g_fsr));
}

qboolean R_FsrIsAvailable( void ) {
	return g_fsr.library && !g_fsr.failed;
}

void R_FsrGetJitter( unsigned frame, int width, int out_width, float out_jitter[2] ) {
	out_jitter[0] = out_jitter[1] = 0.f;

	int32_t phases = 0;
	struct ffxQueryDescUpscaleGetJitterPhaseCount count = {
		.header.type = FFX_API_QUERY_DESC_TYPE_UPSCALE_GETJITTERPHASECOUNT,
		.renderWidth = width,
		.displayWidth = out_width,
		.pOutPhaseCount = &phases,
	};
	if (g_fsr.query(NULL, &count.header) != FFX_API_RETURN_OK || phases <= 0)
		return;

	struct ffxQueryDescUpscaleGetJitterOffset offset = {
		.header.type = FFX_API_QUERY_DESC_TYPE_UPSCALE_GETJITTEROFFSET,
		.index = frame % phases,
		.phaseCount = phases,
		.pOutX = out_jitter + 0,
		.pOutY = out_jitter + 1,
	};
	g_fsr.query(NULL, &offset.header);
}

static VKAPI_ATTR void VKAPI_CALL dummyBeginLabel( VkCommandBuffer cmdbuf, const VkDebugUtilsLabelEXT *label ) {}
static VKAPI_ATTR void VKAPI_CALL dummyEndLabel( VkCommandBuffer cmdbuf ) {}

// The library uses some functions by their extension names, whenever the driver knows these extensions.
// They aren't enabled, as their functions have become a part of Vulkan itself.
static VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL getDeviceProcAddr( VkDevice device, const char *name ) {
	const PFN_vkVoidFunction func = vkGetDeviceProcAddr(device, name);
	if (func)
		return func;

	const size_t len = Q_strlen(name);
	char core_name[128];
	if (len > 3 && len < sizeof(core_name) && 0 == Q_strcmp(name + len - 3, "KHR")) {
		Q_strncpy(core_name, name, len - 3 + 1);
		return vkGetDeviceProcAddr(device, core_name);
	}

	if (0 == Q_strcmp(name, "vkCmdBeginDebugUtilsLabelEXT"))
		return (PFN_vkVoidFunction)dummyBeginLabel;
	if (0 == Q_strcmp(name, "vkCmdEndDebugUtilsLabelEXT"))
		return (PFN_vkVoidFunction)dummyEndLabel;
	return NULL;
}

static qboolean ensureContext( const r_fsr_dispatch_t *args ) {
	const struct FfxApiDimensions2D max_size = { args->color->width, args->color->height };
	const struct FfxApiDimensions2D max_out_size = { args->output->width, args->output->height };
	if (g_fsr.context
		&& 0 == memcmp(&max_size, &g_fsr.max_size, sizeof(max_size))
		&& 0 == memcmp(&max_out_size, &g_fsr.max_out_size, sizeof(max_out_size)))
		return true;

	destroyContext();

	struct ffxCreateBackendVKDesc backend = {
		.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_VK,
		.vkDevice = vk_core.device,
		.vkPhysicalDevice = v_device_info.physical_device,
		.vkDeviceProcAddr = getDeviceProcAddr,
	};
	struct ffxCreateContextDescUpscale desc = {
		.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE,
		.header.pNext = &backend.header,
		.flags = FFX_UPSCALE_ENABLE_HIGH_DYNAMIC_RANGE | FFX_UPSCALE_ENABLE_AUTO_EXPOSURE | FFX_UPSCALE_ENABLE_DYNAMIC_RESOLUTION
			| FFX_UPSCALE_ENABLE_DEPTH_INVERTED | FFX_UPSCALE_ENABLE_DEPTH_INFINITE
			| (vk_core.debug ? FFX_UPSCALE_ENABLE_DEBUG_CHECKING : 0),
		.maxRenderSize = max_size,
		.maxUpscaleSize = max_out_size,
		.fpMessage = onMessage,
	};

	const ffxReturnCode_t result = g_fsr.createContext(&g_fsr.context, &desc.header, NULL);
	if (result != FFX_API_RETURN_OK) {
		ERR("Couldn't start FSR (error %u), using the simple upscaler", result);
		g_fsr.context = NULL;
		g_fsr.failed = true;
		return false;
	}

	g_fsr.max_size = max_size;
	g_fsr.max_out_size = max_out_size;

	FfxApiEffectMemoryUsage memory = {0};
	struct ffxQueryDescUpscaleGetGPUMemoryUsage usage = {
		.header.type = FFX_API_QUERY_DESC_TYPE_UPSCALE_GPU_MEMORY_USAGE,
		.gpuMemoryUsageUpscaler = &memory,
	};
	g_fsr.query(&g_fsr.context, &usage.header);
	INFO("FSR: up to %ux%u -> %ux%u, video memory: %u MB", max_size.width, max_size.height,
		max_out_size.width, max_out_size.height, (unsigned)(memory.totalUsageInBytes >> 20));
	return true;
}

static struct FfxApiResource makeResource( Barrier *barrier, r_vk_image_t *image, qboolean write ) {
	barrierAddImage(barrier, (r_vkcombuf_barrier_image_t) {
		.image = image,
		.layout = VK_IMAGE_LAYOUT_GENERAL,
		.access = write ? VK_ACCESS_2_SHADER_WRITE_BIT : VK_ACCESS_2_SHADER_READ_BIT,
	});

	uint32_t format = FFX_API_SURFACE_FORMAT_UNKNOWN;
	switch (image->format) {
		case VK_FORMAT_R16G16B16A16_SFLOAT: format = FFX_API_SURFACE_FORMAT_R16G16B16A16_FLOAT; break;
		case VK_FORMAT_R8G8B8A8_UNORM: format = FFX_API_SURFACE_FORMAT_R8G8B8A8_UNORM; break;
		case VK_FORMAT_R32_SFLOAT: format = FFX_API_SURFACE_FORMAT_R32_FLOAT; break;
		default: ASSERT(!"Unexpected image format");
	}

	return (struct FfxApiResource) {
		.resource = (void*)image->image,
		.description = {
			.type = FFX_API_RESOURCE_TYPE_TEXTURE2D,
			.format = format,
			.width = image->width,
			.height = image->height,
			.depth = 1,
			.mipCount = 1,
			.usage = write ? FFX_API_RESOURCE_USAGE_UAV : FFX_API_RESOURCE_USAGE_READ_ONLY,
		},
		// That's how VK_IMAGE_LAYOUT_GENERAL is called there. Layouts are restored afterwards
		.state = FFX_API_RESOURCE_STATE_UNORDERED_ACCESS,
	};
}

static void fullBarrier( VkCommandBuffer cmdbuf ) {
	const VkMemoryBarrier2 barrier = {
		.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2,
		.srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
		.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT,
		.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
		.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT,
	};
	vkCmdPipelineBarrier2(cmdbuf, &(VkDependencyInfo) {
		.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO,
		.memoryBarrierCount = 1,
		.pMemoryBarriers = &barrier,
	});
}

qboolean R_FsrDispatch( const r_fsr_dispatch_t *args ) {
	if (!ensureContext(args))
		return false;

	Barrier barrier = barrierMake(VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT);
	struct ffxDispatchDescUpscale desc = {
		.header.type = FFX_API_DISPATCH_DESC_TYPE_UPSCALE,
		.commandList = args->combuf->cmdbuf,
		.color = makeResource(&barrier, args->color, false),
		.depth = makeResource(&barrier, args->depth, false),
		.motionVectors = makeResource(&barrier, args->motion, false),
		.reactive = makeResource(&barrier, args->reactive, false),
		.transparencyAndComposition = makeResource(&barrier, args->composition, false),
		.output = makeResource(&barrier, args->output, true),
		.jitterOffset = { args->jitter[0], args->jitter[1] },
		.motionVectorScale = { 1.f, 1.f },
		.renderSize = { args->width, args->height },
		.upscaleSize = { args->out_width, args->out_height },
		.enableSharpening = args->sharpness > 0.f,
		.sharpness = args->sharpness,
		.frameTimeDelta = Q_max(.1f, args->frame_time * 1000.f),
		.preExposure = 1.f,
		.reset = args->reset,
		// Inverted and infinite
		.cameraNear = FLT_MAX,
		.cameraFar = 1.f,
		.cameraFovAngleVertical = args->fov_y,
		.viewSpaceToMetersFactor = .0254f,
	};
	barrierCommit(&barrier, args->combuf);

	const int scope = R_VkCombufScopeBegin(args->combuf, g_fsr.gpu_scope, VCombufScopeFlag_None);
	const ffxReturnCode_t result = g_fsr.dispatch(&g_fsr.context, &desc.header);
	R_VkCombufScopeEnd(args->combuf, scope, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
	fullBarrier(args->combuf->cmdbuf);

	if (result != FFX_API_RETURN_OK) {
		ERR("FSR has failed (error %u), using the simple upscaler", result);
		g_fsr.failed = true;
	}
	return result == FFX_API_RETURN_OK;
}

#else // Only 64-bit Windows library exists

qboolean R_FsrInit( void ) { return false; }
void R_FsrShutdown( void ) {}
qboolean R_FsrIsAvailable( void ) { return false; }
void R_FsrGetJitter( unsigned frame, int width, int out_width, float out_jitter[2] ) { out_jitter[0] = out_jitter[1] = 0.f; }
qboolean R_FsrDispatch( const r_fsr_dispatch_t *args ) { return false; }

#endif
