
//Copyright(C) 2026 Lost Empire Entertainment
//This program comes with ABSOLUTELY NO WARRANTY.
//This is free software, and you are welcome to redistribute it under certain conditions.
//Read LICENSE.md for more information.

#include "graphics/kw_vulkan.hpp"

#if defined(KLIN_ANY)

#include <X11/Xlib.h>
#include <unistd.h>
#include <limits.h>
#include <stdlib.h>

#define VK_USE_PLATFORM_XLIB_KHR
#include "vulkan/vulkan_core.h"
#include "vulkan/vulkan_xlib.h"

#include "core_utils.hpp"
#include "log_utils.hpp"

#include "graphics/kw_window.hpp"
#include "graphics/kw_window_global.hpp"
#include "core/kw_core.hpp"

using KalaHeaders::KalaLog::Log;
using KalaHeaders::KalaLog::LogType;

using KalaHeaders::KalaCore::ToVar;
using KalaHeaders::KalaCore::EnumHash;

using KalaWindow::Core::KalaWindowCore;
using KalaWindow::Graphics::ProcessWindow;
using KalaWindow::Graphics::WindowData;
using KalaWindow::Graphics::Window_Global;
using KalaWindow::Graphics::X11GlobalData;
using KalaWindow::Graphics::VulkanVersion;

using std::string;
using std::string_view;
using std::to_string;
using std::vector;
using std::unordered_map;

static bool isInitialized{};
static bool isVerboseLoggingEnabled{};

static string appName{};

static VulkanVersion vulkanVersion = VulkanVersion::V_1_4;
static vector<string> extensions{};

static VkInstance instance{};
static VkDebugUtilsMessengerEXT debugMessenger{};

enum class Severity
{
    INFO,
    WARNING,
    FATAL
};

struct VkResultData
{
    string message{};
    Severity severity{};
};

static unordered_map<VkResult, VkResultData, EnumHash<VkResult>> vkResultData
{
    { VK_SUCCESS,                     { "Operation successful",                  Severity::INFO } },
    //instead of closing - wait or retry operation
    { VK_NOT_READY,                   { "Resource not ready",                    Severity::WARNING } },
    //instead of closing - wait or retry operation
    { VK_TIMEOUT,                     { "Operation timed out",                   Severity::WARNING } },
    { VK_EVENT_SET,                   { "Event signaled",                        Severity::INFO } },
    { VK_EVENT_RESET,                 { "Event reset",                           Severity::INFO } },
    //instead of closing - ignore or retry operation
    { VK_INCOMPLETE,                  { "Operation incomplete",                  Severity::WARNING } },
    //close reason - no recovery possible
    { VK_ERROR_OUT_OF_HOST_MEMORY,    { "System memory exhausted",               Severity::FATAL } },
    //close reason - no recovery possible
    { VK_ERROR_OUT_OF_DEVICE_MEMORY,  { "Device memory (VRAM) exhausted",        Severity::FATAL } },
    //close reason - driver crash or corrupted system files
    { VK_ERROR_INITIALIZATION_FAILED, { "Initialization failed",                 Severity::FATAL } },
    //close reason - hardware connection is severed or unstable, cannot render anymore
    { VK_ERROR_DEVICE_LOST,           { "Device lost",                           Severity::FATAL } },
    //instead of closing - retry mapping or switch to a different memory type
    { VK_ERROR_MEMORY_MAP_FAILED,     { "Memory mapping failed",                 Severity::WARNING } },
    //close reason - critical logic error
    { VK_ERROR_LAYER_NOT_PRESENT,     { "Required layer missing",                Severity::FATAL } },
    //close reason - critical logic error
    { VK_ERROR_EXTENSION_NOT_PRESENT, { "Required extension missing",            Severity::FATAL } },
    //close reason - critical logic error
    { VK_ERROR_FEATURE_NOT_PRESENT,   { "Required feature unsupported",          Severity::FATAL } },
    //close reason - critical logic error
    { VK_ERROR_INCOMPATIBLE_DRIVER,   { "Missing or incompatible Vulkan driver", Severity::FATAL } },
    //instead of closing - prevent creating new objects
    { VK_ERROR_TOO_MANY_OBJECTS,      { "Too many resources created",            Severity::WARNING } },
    //instead of closing - try an alternative or fallback format
    { VK_ERROR_FORMAT_NOT_SUPPORTED,  { "Texture/format not supported",          Severity::WARNING } },
    //instead of closing - try to shrink the pool, migrate memory or reallocate
    { VK_ERROR_FRAGMENTED_POOL,       { "Fragmented memory pool",                Severity::WARNING } },
    //close reason - unknown and potentially fatal internal Vulkan error
    { VK_ERROR_UNKNOWN,               { "Unknown error",                         Severity::FATAL } },
    
    //close reason - the validation layers found a bug, can lead to corrupted graphics and crashes
    { VK_ERROR_VALIDATION_FAILED,                            { "Validation failed (layer error)",                        Severity::FATAL } },
    //close reason - applications managed memory is drained, cannot allocate any more objects
    { VK_ERROR_OUT_OF_POOL_MEMORY,                           { "Allocation pool exhausted",                              Severity::FATAL } },
    //close reason - OS/driver received garbage data, continuing will cause immediate instability
    { VK_ERROR_INVALID_EXTERNAL_HANDLE,                      { "Invalid external handle passed",                         Severity::FATAL } },
    //close reason - invalid capture data, you can't capture that frame
    { VK_ERROR_INVALID_OPAQUE_CAPTURE_ADDRESS,               { "Invalid opaque capture address",                         Severity::FATAL } },
    //instead of closing - try to migrate existing memory to a new pool or shrink/expand pools
    { VK_ERROR_FRAGMENTATION,                                { "Memory pool too fragmented to allocate",                 Severity::WARNING } },
    { VK_PIPELINE_COMPILE_REQUIRED,                          { "Shader requires recompilation",                          Severity::INFO } },
    //close reason - the driver forbade the operation
    { VK_ERROR_NOT_PERMITTED,                                { "Operation not permitted by driver",                      Severity::FATAL } },
    { VK_ERROR_SURFACE_LOST_KHR,                             { "Surface lost (window closed/minimized) (KHR)",           Severity::WARNING } },
    { VK_ERROR_NATIVE_WINDOW_IN_USE_KHR,                     { "Native window still in use (KHR)",                       Severity::INFO } },
    { VK_SUBOPTIMAL_KHR,                                     { "Image suboptimal (re-acquire swapchain required) (KHR)", Severity::WARNING } },
    { VK_ERROR_OUT_OF_DATE_KHR,                              { "Surface out of date (window resized) (KHR)",             Severity::WARNING } },
    //instead of closing - ignore or retry on different monitor, treat as fatal at initialization
    { VK_ERROR_INCOMPATIBLE_DISPLAY_KHR,                     { "Display incompatible with requested config (KHR)",       Severity::WARNING } },
    //close reason - the shader binary is bad, the driver won't let it run
    { VK_ERROR_INVALID_SHADER_NV,                            { "Invalid NVidia shader program",                          Severity::FATAL } },
    //close reason - texture format or usage is impossible, rendering will likely crash on the next draw call
    { VK_ERROR_IMAGE_USAGE_NOT_SUPPORTED_KHR,                { "Image usage not supported (KHR)",                        Severity::FATAL } },
    //instead of closing - switch plane layout
    { VK_ERROR_VIDEO_PICTURE_LAYOUT_NOT_SUPPORTED_KHR,       { "Video picture layout unsupported (KHR)",                 Severity::WARNING } },
    //instead of closing - switch to different operation
    { VK_ERROR_VIDEO_PROFILE_OPERATION_NOT_SUPPORTED_KHR,    { "Video profile operation not supported (KHR)",            Severity::WARNING } },
    //instead of closing - change the container/profile
    { VK_ERROR_VIDEO_PROFILE_FORMAT_NOT_SUPPORTED_KHR,       { "Video profile format unsupported (KHR)",                 Severity::WARNING } },
    //instead of closing - skip the file or use software decode
    { VK_ERROR_VIDEO_PROFILE_CODEC_NOT_SUPPORTED_KHR,        { "Video profile codec unsupported (KHR)",                  Severity::WARNING } },
    //instead of closing - fall back to a lower profile
    { VK_ERROR_VIDEO_STD_VERSION_NOT_SUPPORTED_KHR,          { "Video standard version unsupported (KHR)",               Severity::WARNING } },
    //instead of closing - reset to default DRM layout
    { VK_ERROR_INVALID_DRM_FORMAT_MODIFIER_PLANE_LAYOUT_EXT, { "Invalid DRM plane layout (EXT)",                         Severity::WARNING } },
    //instead of closing - try to wait or retry the operation
    { VK_ERROR_PRESENT_TIMING_QUEUE_FULL_EXT,                { "Presentation timing queue full (EXT)",                   Severity::WARNING } },
    //close reason - the app has lost control of the display surface
    { VK_ERROR_FULL_SCREEN_EXCLUSIVE_MODE_LOST_EXT,          { "Fullscreen exclusive mode lost (EXT)",                   Severity::FATAL } },
    { VK_THREAD_IDLE_KHR,                                    { "Thread idle (KHR)",                                      Severity::INFO } },
    { VK_THREAD_DONE_KHR,                                    { "Thread completed (KHR)",                                 Severity::INFO } },
    { VK_OPERATION_DEFERRED_KHR,                             { "Operation deferred (KHR)",                               Severity::INFO } },
    { VK_OPERATION_NOT_DEFERRED_KHR,                         { "Operation not deferred (KHR)",                           Severity::INFO } },
    //instead of closing - resize the stream
    { VK_ERROR_INVALID_VIDEO_STD_PARAMETERS_KHR,             { "Invalid video standard parameters (KHR)",                Severity::WARNING } },
    //close reason - compression buffer is exhausted because of severe memory pressure, can lead to texture corruption
    { VK_ERROR_COMPRESSION_EXHAUSTED_EXT,                    { "Compression memory exhausted (EXT)",                     Severity::FATAL } },
    //close reason - the shader binary is bad, the driver won't let it run
    { VK_INCOMPATIBLE_SHADER_BINARY_EXT,                     { "Incompatible shader binary (EXT)",                       Severity::FATAL } },
    { VK_PIPELINE_BINARY_MISSING_KHR,                        { "Missing pipeline binary (KHR)",                          Severity::INFO } },
    //close reason - no space left in virtual/disk memory for this operation
    { VK_ERROR_NOT_ENOUGH_SPACE_KHR,                         { "Insufficient space for operation (KHR)",                 Severity::FATAL } },

    //duplicates

    //close reason - the validation layers found a bug, can lead to corrupted graphics and crashes
    { VK_ERROR_VALIDATION_FAILED_EXT,              { "Validation failed (layer error) (EXT)",        Severity::FATAL } },
    //close reason - applications managed memory is drained, cannot allocate any more objects
    { VK_ERROR_OUT_OF_POOL_MEMORY_KHR,             { "Allocation pool exhausted (KHR)",              Severity::FATAL } },
    //close reason - OS/driver received garbage data, continuing will cause immediate instability
    { VK_ERROR_INVALID_EXTERNAL_HANDLE_KHR,        { "Invalid external handle passed (EXT)",         Severity::FATAL } },
    //instead of closing - try to migrate existing memory to a new pool or shrink/expand pools
    { VK_ERROR_FRAGMENTATION_EXT,                  { "Memory pool too fragmented to allocate (EXT)", Severity::WARNING } },
    //close reason - the driver forbade the operation
    { VK_ERROR_NOT_PERMITTED_EXT,                  { "Operation not permitted by driver (EXT)",      Severity::FATAL } },
    //close reason - the driver forbade the operation
    { VK_ERROR_NOT_PERMITTED_KHR,                  { "Operation not permitted by driver (KHR)",      Severity::FATAL } },
    //close reason - invalid capture data, you can't capture that frame
    { VK_ERROR_INVALID_DEVICE_ADDRESS_EXT,         { "Invalid opaque capture address (EXT)",         Severity::FATAL } },
    //close reason - invalid capture data, you can't capture that frame
    { VK_ERROR_INVALID_OPAQUE_CAPTURE_ADDRESS_KHR, { "Invalid opaque capture address (KHR)",         Severity::FATAL } },
    { VK_PIPELINE_COMPILE_REQUIRED_EXT,            { "Shader requires recompilation (EXT)",          Severity::INFO } },
    { VK_ERROR_PIPELINE_COMPILE_REQUIRED_EXT,      { "Shader requires recompilation (EXT)",          Severity::INFO } },
    //close reason - the shader binary is bad, the driver won't let it run
    { VK_ERROR_INCOMPATIBLE_SHADER_BINARY_EXT,     { "Incompatible shader binary (EXT)",             Severity::FATAL } }
};

static string GetVkResultMessage(int result)
{
    if (!vkResultData.contains((VkResult)result))
    {
        Log::Print(
            "Vulkan result code '" + to_string(result) + "' is invalid!",
            "KW_VULKAN",
            LogType::LOG_WARNING);

        return {};
    }

    return vkResultData[(VkResult)result].message;
}

static bool ContainsCrashWorthyError(string_view message)
{
	//required parameter was VK_NULL_HANDLE
	if (message.find("parameter") != string::npos
		&& message.find("VK_NULL_HANDLE") != string::npos
		&& message.find("must be a valid") != string::npos)
	{
		return true;
	}

	//accessing destroyed/freed objects - guaranteed device loss soon
	if (message.find("that has been destroyed") != string::npos
		|| message.find("that has been freed") != string::npos)
	{
		return true;
	}

	//synchronization violations that corrupt GPU state
	if (message.find("was submitted before") != string::npos
		&& message.find("had been signaled") != string::npos)
	{
		return true;
	}

	//invalid image/buffer layout transitions - memory corruption
	if (message.find("cannot transition layouts") != string::npos)
	{
		return true;
	}

	return false;
}

static VKAPI_ATTR VkBool32 VKAPI_CALL DebugCallback(
	VkDebugUtilsMessageSeverityFlagBitsEXT severity,
	VkDebugUtilsMessageTypeFlagsEXT type,
	const VkDebugUtilsMessengerCallbackDataEXT* data,
	void*) //discard unused variable
{
	if ((severity == VkDebugUtilsMessageSeverityFlagBitsEXT::VK_DEBUG_UTILS_MESSAGE_SEVERITY_VERBOSE_BIT_EXT
		|| (type & VK_DEBUG_UTILS_MESSAGE_TYPE_DEVICE_ADDRESS_BINDING_BIT_EXT))
		&& !isVerboseLoggingEnabled)
	{
		return VK_FALSE;
	}

	LogType logType{};
	switch (severity)
	{
	case VkDebugUtilsMessageSeverityFlagBitsEXT::VK_DEBUG_UTILS_MESSAGE_SEVERITY_VERBOSE_BIT_EXT:
	{
		logType = LogType::LOG_VERBOSE;
		break;
	}
	case VkDebugUtilsMessageSeverityFlagBitsEXT::VK_DEBUG_UTILS_MESSAGE_SEVERITY_INFO_BIT_EXT:
	{
		logType = LogType::LOG_INFO;
		break;
	}
	case VkDebugUtilsMessageSeverityFlagBitsEXT::VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT:
	{
		logType = LogType::LOG_WARNING;
		break;
	}
	case VkDebugUtilsMessageSeverityFlagBitsEXT::VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT:
	{
		logType = LogType::LOG_ERROR;
		break;
	}
	default: break;
	}

	string logTarget = "KW_VULKAN_LOG_";
	if (type & VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT)                logTarget += "GENERAL";
	if (type & VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT)             logTarget += "VALIDATION";
	if (type & VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT)            logTarget += "PERFORMANCE";
	if (type & VK_DEBUG_UTILS_MESSAGE_TYPE_DEVICE_ADDRESS_BINDING_BIT_EXT) logTarget += "DEVICE_ADDRESS";

	if (severity == VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT
		&& ContainsCrashWorthyError(data->pMessage))
	{
		KalaWindowCore::ForceClose(
			"KalaWindow Vulkan error",
			data->pMessage);
	}

	Log::Print(
		data->pMessage,
		logTarget,
		logType);

	return VK_FALSE;
}

namespace KalaWindow::Graphics
{
    //
	// GLOBAL
	//

	static KalaWindowRegistry<VulkanContext> registry{};

	KalaWindowRegistry<VulkanContext>& VulkanContext::GetRegistry() { return registry; }

	bool VulkanContext::IsVerboseLoggingEnabled() { return isVerboseLoggingEnabled; }
	void VulkanContext::SetVerboseLoggingState(bool newState) { isVerboseLoggingEnabled = newState; }

	VulkanVersion VulkanContext::GetVulkanVersion() { return vulkanVersion; }
	void VulkanContext::SetVulkanVersion(VulkanVersion newVersion)
	{
		if (isInitialized)
		{
			Log::Print(
				"Failed to set Vulkan version because global Vulkan has already been initialized!",
				"KW_VULKAN",
				LogType::LOG_WARNING);

			return;
		}

		vulkanVersion = newVersion;

		string ver{};

		switch (vulkanVersion)
		{
		default:
		case VulkanVersion::V_1_0:
			ver = "1.0";
			break;
		case VulkanVersion::V_1_1:
			ver = "1.1";
			break;
		case VulkanVersion::V_1_2:
			ver = "1.2";
			break;
		case VulkanVersion::V_1_3:
			ver = "1.3";
			break;
		case VulkanVersion::V_1_4:
			ver = "1.4";
			break;
		}

		Log::Print(
			"Set Vulkan version to '" + ver + "'.",
			"KW_VULKAN",
			LogType::LOG_SUCCESS);
	}

	const vector<string>& VulkanContext::GetExtensions() { return extensions; }
	void VulkanContext::AddExtensions(vector<string>&& newExtensions)
	{
		if (isInitialized)
		{
			Log::Print(
				"Failed to set Vulkan extensions because global Vulkan has already been initialized!",
				"KW_VULKAN",
				LogType::LOG_WARNING);

			return;
		}

		if (newExtensions.empty())
		{
			Log::Print(
				"Failed to set Vulkan extensions because nothing was passed!",
				"KW_VULKAN",
				LogType::LOG_WARNING);

			return;
		}

		string ext{};
		for (const auto& e : newExtensions)
		{
			ext += e + ", ";
		}
		ext.pop_back();
		ext.pop_back();

		for (string& s : newExtensions)
		{
			extensions.push_back(std::move(s));
		}
		newExtensions.clear();

		Log::Print(
			"Added new Vulkan extensions '" + ext + "'.",
			"KW_VULKAN",
			LogType::LOG_SUCCESS);
	}

    VkInstance VulkanContext::GetInstance()
    {
        if (!isInitialized)
		{
			Log::Print(
				"Failed to get Vulkan instance because global Vulkan has not been initialized!",
				"KW_VULKAN",
				LogType::LOG_WARNING);

			return nullptr;
		}

		if (instance == VK_NULL_HANDLE)
		{
			Log::Print(
				"Failed to get Vulkan instance because it was invalid!",
				"KW_VULKAN",
				LogType::LOG_WARNING);

			return nullptr;
		}

        return instance;
    }

	void VulkanContext::Initialize()
    {
        u32 currentVersion{};
		VkResult result = vkEnumerateInstanceVersion(&currentVersion);
		
		if (result != VK_SUCCESS)
		{
			KalaWindowCore::ForceClose(
				"KalaWindow Vulkan error",
				"Failed to check Vulkan version! Reason: " + GetVkResultMessage(result));
    	}

		u32 requiredVersion{};
		switch (vulkanVersion)
		{
		default:
			requiredVersion = VK_API_VERSION_1_0;
			break;
		case VulkanVersion::V_1_1:
			requiredVersion = VK_API_VERSION_1_1;
			break;
		case VulkanVersion::V_1_2:
			requiredVersion = VK_API_VERSION_1_2;
			break;
		case VulkanVersion::V_1_3:
			requiredVersion = VK_API_VERSION_1_3;
			break;
		case VulkanVersion::V_1_4:
			requiredVersion = VK_API_VERSION_1_4;
			break;
		}

		if (currentVersion < requiredVersion)
		{
			u32 major = VK_API_VERSION_MAJOR(requiredVersion);
			u32 minor = VK_API_VERSION_MINOR(requiredVersion);

			KalaWindowCore::ForceClose(
				"KalaWindow Vulkan error",
				"Vulkan " + to_string(major) + "." + to_string(minor) + " is not supported on this system!");
		}

        VkApplicationInfo appInfo{};
        appInfo.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;

        appInfo.pApplicationName = Window_Global::GetAppName().c_str();
        appInfo.applicationVersion = VK_MAKE_VERSION(1, 0, 0);

        appInfo.pEngineName = Window_Global::GetAppName().c_str();
        appInfo.engineVersion = VK_MAKE_VERSION(1, 0, 0);
        appInfo.apiVersion = requiredVersion;

        VkInstanceCreateInfo createInfo{};
        createInfo.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
        createInfo.pApplicationInfo = &appInfo;

        extensions.push_back("VK_KHR_surface");
        extensions.push_back("VK_KHR_xlib_surface");
        extensions.push_back("VK_EXT_debug_utils");

		vector<const char*> finalExtensions(extensions.size());
		for (size_t i = 0; i < extensions.size(); ++i)
        {
            finalExtensions[i] = extensions[i].c_str();
        }

        createInfo.enabledExtensionCount = scast<u32>(finalExtensions.size());
        createInfo.ppEnabledExtensionNames = finalExtensions.data();

		VkDebugUtilsMessengerCreateInfoEXT debugInfo{};
		debugInfo.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT;
		debugInfo.pfnUserCallback = DebugCallback;

		vector<const char*> finalLayers{};
		
#ifdef KDEBUG
		finalLayers.push_back("VK_LAYER_KHRONOS_validation");

		debugInfo.messageSeverity = 
			VK_DEBUG_UTILS_MESSAGE_SEVERITY_VERBOSE_BIT_EXT
			| VK_DEBUG_UTILS_MESSAGE_SEVERITY_INFO_BIT_EXT
			| VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT
			| VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
		debugInfo.messageType =
			VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT
			| VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT
			| VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;

#if defined(KW_USE_GPU_AV)
		static const vector<VkValidationFeatureEnableEXT> enabledFeatures =
		{
			VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT,
			VK_VALIDATION_FEATURE_ENABLE_BEST_PRACTICES_EXT,
			VK_VALIDATION_FEATURE_ENABLE_GPU_ASSISTED_EXT,
			VK_VALIDATION_FEATURE_ENABLE_DEBUG_PRINTF_EXT
		};
#else
		static const vector<VkValidationFeatureEnableEXT> enabledFeatures =
		{
			VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT,
			VK_VALIDATION_FEATURE_ENABLE_BEST_PRACTICES_EXT,
			VK_VALIDATION_FEATURE_ENABLE_DEBUG_PRINTF_EXT
		};
#endif

		VkValidationFeaturesEXT validationFeatures{};
		validationFeatures.sType = VK_STRUCTURE_TYPE_VALIDATION_FEATURES_EXT;
		validationFeatures.enabledValidationFeatureCount = scast<u32>(enabledFeatures.size());
		validationFeatures.pEnabledValidationFeatures = enabledFeatures.data();

		validationFeatures.pNext = &debugInfo;
		createInfo.pNext = &validationFeatures;

		createInfo.enabledLayerCount = scast<u32>(finalLayers.size());
		createInfo.ppEnabledLayerNames = finalLayers.data();
#else
		debugInfo.messageSeverity = 
			VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
		debugInfo.messageType =
			VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT
			| VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT
			| VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;

		createInfo.enabledLayerCount = 0;
		createInfo.ppEnabledLayerNames = nullptr;
		createInfo.pNext = &debugInfo;
#endif

        result = vkCreateInstance(
            &createInfo,
            nullptr,
            &instance);
            
        if (result != VK_SUCCESS)
        {
			KalaWindowCore::ForceClose(
				"KalaWindow Vulkan error",
				"Failed to create global Vulkan because vkCreateInstance failed! "
				"Reason: " + GetVkResultMessage(result));
        }
			
		auto func = (PFN_vkCreateDebugUtilsMessengerEXT)vkGetInstanceProcAddr(
			instance, "vkCreateDebugUtilsMessengerEXT");

		if (!func)
		{
			Log::Print(
				"Failed to locate vkCreateDebugUtilsMessengerEXT!",
				"KW_VULKAN",
				LogType::LOG_WARNING);
		}
		else
		{
			result = func(
				instance,
				&debugInfo,
				nullptr,
				&debugMessenger);
				
			if (result != VK_SUCCESS)
			{
				Log::Print(
					"Failed to create Vulkan debug messenger! Reason: " + GetVkResultMessage(result),
					"KW_VULKAN",
					LogType::LOG_WARNING);
			}
		}

        Log::Print(
			"Initialized global Vulkan context!",
			"KW_VULKAN",
			LogType::LOG_SUCCESS);

		isInitialized = true;
    }
    bool VulkanContext::IsInitialized() { return isInitialized; }

	VulkanContext* VulkanContext::InitializeInstance(u32 windowID)
	{
		ProcessWindow* w{};
		string err = ProcessWindow::GetRegistry().GetContent(windowID, w);
		if (!err.empty())
		{
			KalaWindowCore::ForceClose(
				"KalaWindow Vulkan error",
				"Failed to initialize Vulkan context because of invalid window! Reason: " + err);
		}

        const X11GlobalData& globalData = Window_Global::GetGlobalData();
		const WindowData& windowData = w->GetWindowData();

        if (!globalData.display
			|| !windowData.window)
        {
            KalaWindowCore::ForceClose(
				"KalaWindow Vulkan error",
				"Failed to initialize Vulkan context "
				"because the display or window handle for window '" + to_string(windowID) + "' was invalid!");
        }

		Display* display = ToVar<Display*>(globalData.display);
		Window window = ToVar<Window>(windowData.window);

		VkXlibSurfaceCreateInfoKHR info{};
		info.sType = VK_STRUCTURE_TYPE_XLIB_SURFACE_CREATE_INFO_KHR;
		info.dpy = display;
		info.window = window;

        VkSurfaceKHR surface{};

        if (vkCreateXlibSurfaceKHR(
            instance,
            &info,
            nullptr,
            &surface) != VK_SUCCESS)
        {
			KalaWindowCore::ForceClose(
				"KalaWindow Vulkan error",
				"Failed to create Vulkan surface for window '" + to_string(w->GetID()) + "'!");

			return nullptr;
        }

        u32 newID = KalaWindowCore::GetGlobalID() + 1;
		KalaWindowCore::SetGlobalID(newID);

		VulkanContext* contPtr{};
		err = registry.AddContent(newID, contPtr);
		if (!err.empty())
		{
			KalaWindowCore::ForceClose(
				"KalaWindow Vulkan error",
				"Failed to initialize Vulkan context! Reason: " + err);
		}

		contPtr->ID = newID;
		contPtr->windowID = windowID;

		w->graphicsContextID = newID;
        contPtr->surface = surface;

		Log::Print(
			"Created new Vulkan context '" + to_string(newID) + "' for window '" + to_string(w->GetID()) + "'!",
			"KW_VULKAN",
			LogType::LOG_SUCCESS);

		return contPtr;
    }

	u32 VulkanContext::GetID() const { return ID; }
	u32 VulkanContext::GetWindowID() const { return windowID; }

    VkSurfaceKHR VulkanContext::GetSurface() const { return surface; }

	void VulkanContext::Destroy()
	{ 
		string err = registry.DestroyContent(ID);
		if (!err.empty())
		{
			KalaWindowCore::ForceClose(
				"KalaWindow Vulkan error",
				"Failed to destroy Vulkan context! Reason: " + err);
		}
	}

    VulkanContext::~VulkanContext()
	{
		ProcessWindow* w{};
		string err = ProcessWindow::GetRegistry().GetContent(windowID, w);
		if (!err.empty())
		{
			KalaWindowCore::ForceClose(
				"KalaWindow Vulkan error",
				"Failed to destroy Vulkan context '" + to_string(ID) 
				+ "' because its process window was invalid! Reason: " + err);
		}

		Log::Print(
			"Destroying Vulkan context '" + to_string(ID) + "' for window '" + to_string(windowID) + "'.",
			"KW_VULKAN",
			LogType::LOG_INFO);

		auto func = (PFN_vkDestroyDebugUtilsMessengerEXT)vkGetInstanceProcAddr(
			instance, "vkDestroyDebugUtilsMessengerEXT");

		if (func != nullptr
			&& debugMessenger != VK_NULL_HANDLE)
		{
			func(instance, debugMessenger, nullptr);
			debugMessenger = VK_NULL_HANDLE;
		}

		if (surface != VK_NULL_HANDLE)
		{
			vkDestroySurfaceKHR(
				instance,
				surface,
				nullptr);

			surface = VK_NULL_HANDLE;
		}

		if (registry.GetAllContent().empty())
		{
			Log::Print(
				"Destroying global Vulkan because all contexts were destroyed.",
				"KW_VULKAN",
				LogType::LOG_INFO);

			vkDestroyInstance(instance, nullptr);

			isInitialized = false;
		}
	}
}

#endif //KLIN_ANY
