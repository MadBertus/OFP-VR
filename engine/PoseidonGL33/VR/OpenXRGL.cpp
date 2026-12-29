#include <PoseidonGL33/VR/OpenXRGL.hpp>
#include <Poseidon/Foundation/Framework/Log.hpp>
#include <Poseidon/Core/Config/UserConfig.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

#include <SDL3/SDL.h>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace Poseidon::GL33
{

namespace
{
constexpr uint32_t kEyeCount = 2;

bool HasExtension(const std::vector<XrExtensionProperties>& extensions, const char* name)
{
    return std::any_of(extensions.begin(), extensions.end(), [name](const XrExtensionProperties& extension)
    {
        return std::strcmp(extension.extensionName, name) == 0;
    });
}

uint32_t ExtensionVersion(const std::vector<XrExtensionProperties>& extensions, const char* name)
{
    const auto found = std::find_if(extensions.begin(), extensions.end(), [name](const XrExtensionProperties& extension)
    {
        return std::strcmp(extension.extensionName, name) == 0;
    });
    return found == extensions.end() ? 0u : found->extensionVersion;
}

bool HasGlExtension(const char* name)
{
    GLint count = 0;
    glGetIntegerv(GL_NUM_EXTENSIONS, &count);
    for (GLint i = 0; i < count; ++i)
    {
        const auto* extension = reinterpret_cast<const char*>(glGetStringi(GL_EXTENSIONS, static_cast<GLuint>(i)));
        if (extension && std::strcmp(extension, name) == 0)
            return true;
    }
    return false;
}

const char* XrResultName(XrResult result)
{
    switch (result)
    {
        case XR_ERROR_VALIDATION_FAILURE: return "XR_ERROR_VALIDATION_FAILURE";
        case XR_ERROR_EXTENSION_NOT_PRESENT: return "XR_ERROR_EXTENSION_NOT_PRESENT";
        case XR_ERROR_API_VERSION_UNSUPPORTED: return "XR_ERROR_API_VERSION_UNSUPPORTED";
        case XR_ERROR_RUNTIME_FAILURE: return "XR_ERROR_RUNTIME_FAILURE";
        default: return "unknown OpenXR result";
    }
}
} // namespace

OpenXRGL::~OpenXRGL()
{
    Destroy();
}

bool OpenXRGL::FailXR(XrResult result, const char* operation)
{
    char resultName[XR_MAX_RESULT_STRING_SIZE]{};
    if (_instance != XR_NULL_HANDLE)
        xrResultToString(_instance, result, resultName);
    else
        std::snprintf(resultName, sizeof(resultName), "%s (%d)", XrResultName(result), static_cast<int>(result));
    LOG_ERROR(Graphics, "OpenXR GL: {} failed: {}", operation, resultName);
    SDL_LogError(SDL_LOG_CATEGORY_VIDEO, "OpenXR GL: %s failed: %s", operation, resultName);
    Destroy();
    return false;
}

bool OpenXRGL::Toggle(SDL_Window* window, SDL_GLContext context)
{
    if (_instanceLossPending)
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_VIDEO, "OpenXR GL: runtime instance was lost; rebuilding for retry");
        Destroy();
    }
    if (!_initialized)
    {
        if (!Initialize(window, context))
        {
            LOG_ERROR(Graphics, "OpenXR GL: initialization failed; flat rendering remains active");
            return false;
        }
        _requested = true;
        LOG_INFO(Graphics, "OpenXR GL: initialization succeeded; VR session requested");
        return true;
    }

    // Keep the OpenXR session alive when switching to flat mode. Requesting an
    // exit destroys the runtime session after xrEndSession, so the existing
    // instance could never be re-entered on the next Scroll Lock press. While
    // flat, BeginFrame submits empty frames; turning VR back on resumes rendering.
    _requested = !_requested;
    LOG_INFO(Graphics, "OpenXR GL: VR requested state is {}", _requested ? "active" : "flat");
    return true;
}

bool OpenXRGL::Initialize(SDL_Window* window, SDL_GLContext context)
{
    _loggedViewOrder = false;
#if !defined(_WIN32)
    (void)window;
    (void)context;
    LOG_ERROR(Graphics, "OpenXR GL: this graphics binding currently supports Windows/WGL only");
    SDL_LogWarn(SDL_LOG_CATEGORY_VIDEO, "OpenXR GL: this graphics binding currently supports Windows/WGL only");
    return false;
#else
    if (!window || !context || SDL_GL_GetCurrentContext() != context)
    {
        LOG_ERROR(Graphics, "OpenXR GL: SDL OpenGL context is not current on the render thread");
        SDL_LogError(SDL_LOG_CATEGORY_VIDEO, "OpenXR GL: SDL OpenGL context must be current on the render thread");
        return false;
    }

    uint32_t extensionCount = 0;
    XrResult result = xrEnumerateInstanceExtensionProperties(nullptr, 0, &extensionCount, nullptr);
    if (XR_FAILED(result))
        return FailXR(result, "xrEnumerateInstanceExtensionProperties(count)");

    std::vector<XrExtensionProperties> extensions(extensionCount,
        XrExtensionProperties{XR_TYPE_EXTENSION_PROPERTIES});
    result = xrEnumerateInstanceExtensionProperties(nullptr, extensionCount, &extensionCount, extensions.data());
    if (XR_FAILED(result))
        return FailXR(result, "xrEnumerateInstanceExtensionProperties(list)");
    if (!HasExtension(extensions, XR_KHR_OPENGL_ENABLE_EXTENSION_NAME))
    {
        LOG_ERROR(Graphics, "OpenXR GL: runtime does not expose {}", XR_KHR_OPENGL_ENABLE_EXTENSION_NAME);
        SDL_LogWarn(SDL_LOG_CATEGORY_VIDEO, "OpenXR GL: runtime does not expose %s",
                    XR_KHR_OPENGL_ENABLE_EXTENSION_NAME);
        return false;
    }

    constexpr const char* kFrameControllerExtension = "XR_VALVE_frame_controller_interaction";
    const bool renderModelExtensions = HasExtension(extensions, XR_EXT_RENDER_MODEL_EXTENSION_NAME) &&
                                       HasExtension(extensions, XR_EXT_INTERACTION_RENDER_MODEL_EXTENSION_NAME);
    const bool uuidExtension = renderModelExtensions && HasExtension(extensions, XR_EXT_UUID_EXTENSION_NAME);
    constexpr const char* kFoveationExtension = XR_FB_FOVEATION_EXTENSION_NAME;
    constexpr const char* kFoveationConfigExtension = XR_FB_FOVEATION_CONFIGURATION_EXTENSION_NAME;
    constexpr const char* kSwapchainUpdateExtension = XR_FB_SWAPCHAIN_UPDATE_STATE_EXTENSION_NAME;
    constexpr const char* kEyeTrackedFoveationExtension = XR_META_FOVEATION_EYE_TRACKED_EXTENSION_NAME;
    _frameControllerExtensionEnabled = HasExtension(extensions, kFrameControllerExtension);
    _foveationExtensionEnabled = HasExtension(extensions, kFoveationExtension) &&
                                 HasExtension(extensions, kFoveationConfigExtension) &&
                                 HasExtension(extensions, kSwapchainUpdateExtension) &&
                                 HasGlExtension("GL_QCOM_texture_foveated");
    const bool eyeTrackedFoveationExtension = _foveationExtensionEnabled &&
                                               HasExtension(extensions, kEyeTrackedFoveationExtension);
    std::vector<const char*> enabledExtensions{XR_KHR_OPENGL_ENABLE_EXTENSION_NAME};
    if (renderModelExtensions)
    {
        enabledExtensions.push_back(XR_EXT_RENDER_MODEL_EXTENSION_NAME);
        enabledExtensions.push_back(XR_EXT_INTERACTION_RENDER_MODEL_EXTENSION_NAME);
        // OpenXR 1.0 render-model cache IDs use XR_EXT_uuid. SteamVR currently
        // rejects the 1.1 API level, so the extension must be enabled explicitly
        // for its 1.0-compatible render-model path.
        if (uuidExtension)
            enabledExtensions.push_back(XR_EXT_UUID_EXTENSION_NAME);
        _renderModelExtensionEnabled = true;
        LOG_INFO(Graphics, "OpenXR GL: runtime controller render-model extensions are available (render model v{}, interaction model v{}, uuid v{}{})",
                 ExtensionVersion(extensions, XR_EXT_RENDER_MODEL_EXTENSION_NAME),
                 ExtensionVersion(extensions, XR_EXT_INTERACTION_RENDER_MODEL_EXTENSION_NAME),
                 ExtensionVersion(extensions, XR_EXT_UUID_EXTENSION_NAME), uuidExtension ? " enabled" : " unavailable");
    }
    if (_frameControllerExtensionEnabled)
    {
        enabledExtensions.push_back(kFrameControllerExtension);
        LOG_INFO(Graphics, "OpenXR GL: Steam Frame controller interaction profile is available");
    }
    else
    {
        LOG_WARN(Graphics, "OpenXR GL: Steam Frame controller interaction extension is unavailable; using compatibility profiles");
    }
    if (_foveationExtensionEnabled)
    {
        enabledExtensions.push_back(kFoveationExtension);
        enabledExtensions.push_back(kFoveationConfigExtension);
        enabledExtensions.push_back(kSwapchainUpdateExtension);
        if (eyeTrackedFoveationExtension)
            enabledExtensions.push_back(kEyeTrackedFoveationExtension);
    }
    else
    {
        LOG_INFO(Graphics, "OpenXR GL: runtime foveation unavailable (requires FB foveation extensions and GL_QCOM_texture_foveated)");
    }
    XrInstanceCreateInfo instanceInfo{XR_TYPE_INSTANCE_CREATE_INFO};
    std::strncpy(instanceInfo.applicationInfo.applicationName, "CWR-CE", XR_MAX_APPLICATION_NAME_SIZE - 1);
    std::strncpy(instanceInfo.applicationInfo.engineName, "PoseidonGL33", XR_MAX_ENGINE_NAME_SIZE - 1);
    instanceInfo.applicationInfo.applicationVersion = 1;
    instanceInfo.applicationInfo.engineVersion = 1;
    constexpr XrVersion kOpenXR10 = XR_MAKE_VERSION(1, 0, 0);
    constexpr XrVersion kOpenXR11 = XR_MAKE_VERSION(1, 1, 0);
    // SteamVR's current controller-model implementation is advertised through
    // the ratified render-model extensions. Try the 1.1 API level with those
    // extensions first, then retain the older 1.0 compatibility path if that
    // runtime rejects 1.1.
    instanceInfo.applicationInfo.apiVersion = _renderModelExtensionEnabled ? kOpenXR11 : kOpenXR10;
    instanceInfo.enabledExtensionCount = static_cast<uint32_t>(enabledExtensions.size());
    instanceInfo.enabledExtensionNames = enabledExtensions.data();
    auto createInstance = [&]()
    {
        instanceInfo.enabledExtensionCount = static_cast<uint32_t>(enabledExtensions.size());
        instanceInfo.enabledExtensionNames = enabledExtensions.data();
        return xrCreateInstance(&instanceInfo, &_instance);
    };
    result = createInstance();
    if (XR_FAILED(result) && _renderModelExtensionEnabled)
    {
        LOG_WARN(Graphics, "OpenXR GL: xrCreateInstance with controller models at OpenXR 1.1 failed ({}); retrying at 1.0",
                 XrResultName(result));
        instanceInfo.applicationInfo.apiVersion = kOpenXR10;
        _instance = XR_NULL_HANDLE;
        result = createInstance();
    }
    if (XR_FAILED(result) && _renderModelExtensionEnabled)
    {
        LOG_WARN(Graphics,
                 "OpenXR GL: controller-model extensions were rejected at OpenXR 1.0 too ({}); retrying without runtime controller models",
                 XrResultName(result));
        enabledExtensions.erase(std::remove_if(enabledExtensions.begin(), enabledExtensions.end(), [](const char* name)
        {
            return std::strcmp(name, XR_EXT_RENDER_MODEL_EXTENSION_NAME) == 0 ||
                   std::strcmp(name, XR_EXT_INTERACTION_RENDER_MODEL_EXTENSION_NAME) == 0 ||
                   std::strcmp(name, XR_EXT_UUID_EXTENSION_NAME) == 0;
        }), enabledExtensions.end());
        _renderModelExtensionEnabled = false;
        _instance = XR_NULL_HANDLE;
        instanceInfo.applicationInfo.apiVersion = kOpenXR10;
        result = createInstance();
    }
    if (XR_FAILED(result) && _foveationExtensionEnabled)
    {
        LOG_WARN(Graphics, "OpenXR GL: xrCreateInstance rejected foveation extensions ({}); retrying without foveation",
                 XrResultName(result));
        enabledExtensions.erase(std::remove_if(enabledExtensions.begin(), enabledExtensions.end(), [](const char* name)
        {
            return std::strcmp(name, XR_FB_FOVEATION_EXTENSION_NAME) == 0 ||
                   std::strcmp(name, XR_FB_FOVEATION_CONFIGURATION_EXTENSION_NAME) == 0 ||
                   std::strcmp(name, XR_FB_SWAPCHAIN_UPDATE_STATE_EXTENSION_NAME) == 0 ||
                   std::strcmp(name, XR_META_FOVEATION_EYE_TRACKED_EXTENSION_NAME) == 0;
        }), enabledExtensions.end());
        _foveationExtensionEnabled = false;
        _eyeTrackedFoveationEnabled = false;
        _instance = XR_NULL_HANDLE;
        result = createInstance();
    }
    if (XR_FAILED(result) && _frameControllerExtensionEnabled)
    {
        LOG_WARN(Graphics,
                 "OpenXR GL: xrCreateInstance rejected the Steam Frame interaction extension ({}); retrying without it",
                 XrResultName(result));
        enabledExtensions.erase(std::remove(enabledExtensions.begin(), enabledExtensions.end(), kFrameControllerExtension),
                                enabledExtensions.end());
        _frameControllerExtensionEnabled = false;
        _instance = XR_NULL_HANDLE;
        result = createInstance();
    }
    if (XR_FAILED(result))
        return FailXR(result, "xrCreateInstance");

    if (_renderModelExtensionEnabled)
    {
        auto loadFunction = [&](const char* name, PFN_xrVoidFunction& output)
        {
            output = nullptr;
            return XR_SUCCEEDED(xrGetInstanceProcAddr(_instance, name, &output)) && output;
        };
        PFN_xrVoidFunction enumerateIds = nullptr;
        PFN_xrVoidFunction getTopLevelPath = nullptr;
        PFN_xrVoidFunction createModel = nullptr;
        PFN_xrVoidFunction createModelSpace = nullptr;
        PFN_xrVoidFunction destroyModel = nullptr;
        PFN_xrVoidFunction getProperties = nullptr;
        PFN_xrVoidFunction createAsset = nullptr;
        PFN_xrVoidFunction destroyAsset = nullptr;
        PFN_xrVoidFunction getAssetData = nullptr;
        const bool functionsLoaded =
            loadFunction("xrEnumerateInteractionRenderModelIdsEXT", enumerateIds) &&
            loadFunction("xrGetRenderModelPoseTopLevelUserPathEXT", getTopLevelPath) &&
            loadFunction("xrCreateRenderModelEXT", createModel) &&
            loadFunction("xrDestroyRenderModelEXT", destroyModel) &&
            loadFunction("xrGetRenderModelPropertiesEXT", getProperties) &&
            loadFunction("xrCreateRenderModelAssetEXT", createAsset) &&
            loadFunction("xrDestroyRenderModelAssetEXT", destroyAsset) &&
            loadFunction("xrGetRenderModelAssetDataEXT", getAssetData);
        if (functionsLoaded)
        {
            _enumerateInteractionRenderModelIds = reinterpret_cast<PFN_xrEnumerateInteractionRenderModelIdsEXT>(enumerateIds);
            _getRenderModelPoseTopLevelUserPath = reinterpret_cast<PFN_xrGetRenderModelPoseTopLevelUserPathEXT>(getTopLevelPath);
            _createRenderModel = reinterpret_cast<PFN_xrCreateRenderModelEXT>(createModel);
            if (loadFunction("xrCreateRenderModelSpaceEXT", createModelSpace))
                _createRenderModelSpace = reinterpret_cast<PFN_xrCreateRenderModelSpaceEXT>(createModelSpace);
            else
                LOG_WARN(Graphics, "OpenXR GL: runtime model-space pose entry point is unavailable; controller assets will use grip poses");
            _destroyRenderModel = reinterpret_cast<PFN_xrDestroyRenderModelEXT>(destroyModel);
            _getRenderModelProperties = reinterpret_cast<PFN_xrGetRenderModelPropertiesEXT>(getProperties);
            _createRenderModelAsset = reinterpret_cast<PFN_xrCreateRenderModelAssetEXT>(createAsset);
            _destroyRenderModelAsset = reinterpret_cast<PFN_xrDestroyRenderModelAssetEXT>(destroyAsset);
            _getRenderModelAssetData = reinterpret_cast<PFN_xrGetRenderModelAssetDataEXT>(getAssetData);
        }
        else
        {
            _renderModelExtensionEnabled = false;
            LOG_WARN(Graphics, "OpenXR GL: render-model entry points are incomplete; using pose-based controller visuals");
        }
    }

    XrSystemGetInfo systemInfo{XR_TYPE_SYSTEM_GET_INFO};
    systemInfo.formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
    result = xrGetSystem(_instance, &systemInfo, &_system);
    if (XR_FAILED(result))
        return FailXR(result, "xrGetSystem(HMD)");

    if (eyeTrackedFoveationExtension)
    {
        XrSystemFoveationEyeTrackedPropertiesMETA eyeTrackedProperties{
            XR_TYPE_SYSTEM_FOVEATION_EYE_TRACKED_PROPERTIES_META};
        XrSystemProperties systemProperties{XR_TYPE_SYSTEM_PROPERTIES};
        systemProperties.next = &eyeTrackedProperties;
        if (XR_SUCCEEDED(xrGetSystemProperties(_instance, _system, &systemProperties)) &&
            eyeTrackedProperties.supportsFoveationEyeTracked)
        {
            _eyeTrackedFoveationEnabled = true;
            LOG_INFO(Graphics, "OpenXR GL: eye-tracked foveation supported by runtime");
        }
    }
    _fixedFoveationRequested = USER_CONFIG.vrFixedFoveation;
    if (_fixedFoveationRequested && !_foveationExtensionEnabled)
        LOG_WARN(Graphics, "OpenXR GL: vrFixedFoveation is enabled but this OpenGL runtime cannot apply foveation");
    if (_foveationExtensionEnabled && !_eyeTrackedFoveationEnabled && !_fixedFoveationRequested)
        LOG_INFO(Graphics, "OpenXR GL: centered foveation is available by setting vrFixedFoveation=true in vr.cfg");

    if (_foveationExtensionEnabled)
    {
        result = xrGetInstanceProcAddr(_instance, "xrCreateFoveationProfileFB",
                                       reinterpret_cast<PFN_xrVoidFunction*>(&_createFoveationProfile));
        if (XR_FAILED(result) || !_createFoveationProfile)
            _foveationExtensionEnabled = false;
        result = xrGetInstanceProcAddr(_instance, "xrDestroyFoveationProfileFB",
                                       reinterpret_cast<PFN_xrVoidFunction*>(&_destroyFoveationProfile));
        if (XR_FAILED(result) || !_destroyFoveationProfile)
            _foveationExtensionEnabled = false;
        result = xrGetInstanceProcAddr(_instance, "xrUpdateSwapchainFB",
                                       reinterpret_cast<PFN_xrVoidFunction*>(&_updateSwapchain));
        if (XR_FAILED(result) || !_updateSwapchain)
            _foveationExtensionEnabled = false;
    }

    PFN_xrGetOpenGLGraphicsRequirementsKHR getGraphicsRequirements = nullptr;
    result = xrGetInstanceProcAddr(_instance, "xrGetOpenGLGraphicsRequirementsKHR",
                                   reinterpret_cast<PFN_xrVoidFunction*>(&getGraphicsRequirements));
    if (XR_FAILED(result) || !getGraphicsRequirements)
        return FailXR(result, "xrGetInstanceProcAddr(OpenGL graphics requirements)");
    XrGraphicsRequirementsOpenGLKHR graphicsRequirements{XR_TYPE_GRAPHICS_REQUIREMENTS_OPENGL_KHR};
    result = getGraphicsRequirements(_instance, _system, &graphicsRequirements);
    if (XR_FAILED(result))
        return FailXR(result, "xrGetOpenGLGraphicsRequirementsKHR");

    GLint glMajor = 0;
    GLint glMinor = 0;
    glGetIntegerv(GL_MAJOR_VERSION, &glMajor);
    glGetIntegerv(GL_MINOR_VERSION, &glMinor);
    const XrVersion currentGlVersion = XR_MAKE_VERSION(static_cast<uint64_t>(glMajor),
                                                       static_cast<uint64_t>(glMinor), 0);
    if (currentGlVersion < graphicsRequirements.minApiVersionSupported ||
        currentGlVersion > graphicsRequirements.maxApiVersionSupported)
    {
        const uint32_t minMajor = XR_VERSION_MAJOR(graphicsRequirements.minApiVersionSupported);
        const uint32_t minMinor = XR_VERSION_MINOR(graphicsRequirements.minApiVersionSupported);
        const uint32_t maxMajor = XR_VERSION_MAJOR(graphicsRequirements.maxApiVersionSupported);
        const uint32_t maxMinor = XR_VERSION_MINOR(graphicsRequirements.maxApiVersionSupported);
        LOG_ERROR(Graphics, "OpenXR GL: current OpenGL {}.{} is outside runtime-supported version range {}.{}-{}.{}",
                  glMajor, glMinor, minMajor, minMinor, maxMajor, maxMinor);
        SDL_LogError(SDL_LOG_CATEGORY_VIDEO,
                     "OpenXR GL: current OpenGL %d.%d is outside runtime-supported version range %u.%u-%u.%u",
                     glMajor, glMinor, minMajor, minMinor, maxMajor, maxMinor);
        Destroy();
        return false;
    }

    HGLRC glContext = reinterpret_cast<HGLRC>(context);
    HDC glDc = wglGetCurrentDC();
    if (!glDc || wglGetCurrentContext() != glContext)
    {
        LOG_ERROR(Graphics, "OpenXR GL: current SDL context has no matching WGL DC/context");
        SDL_LogError(SDL_LOG_CATEGORY_VIDEO, "OpenXR GL: SDL's current context has no matching WGL DC/context");
        Destroy();
        return false;
    }
    XrGraphicsBindingOpenGLWin32KHR graphicsBinding{XR_TYPE_GRAPHICS_BINDING_OPENGL_WIN32_KHR};
    graphicsBinding.hDC = glDc;
    graphicsBinding.hGLRC = glContext;
    XrSessionCreateInfo sessionInfo{XR_TYPE_SESSION_CREATE_INFO};
    sessionInfo.next = &graphicsBinding;
    sessionInfo.systemId = _system;
    result = xrCreateSession(_instance, &sessionInfo, &_session);
    if (XR_FAILED(result))
        return FailXR(result, "xrCreateSession(WGL binding)");

    uint32_t referenceSpaceCount = 0;
    bool localSpaceSupported = false;
    bool localFloorSpaceSupported = false;
    bool stageSpaceSupported = false;
    result = xrEnumerateReferenceSpaces(_session, 0, &referenceSpaceCount, nullptr);
    if (XR_SUCCEEDED(result) && referenceSpaceCount > 0)
    {
        std::vector<XrReferenceSpaceType> referenceSpaces(referenceSpaceCount);
        result = xrEnumerateReferenceSpaces(_session, referenceSpaceCount, &referenceSpaceCount,
                                            referenceSpaces.data());
        if (XR_SUCCEEDED(result))
        {
            for (XrReferenceSpaceType type : referenceSpaces)
            {
                localSpaceSupported |= type == XR_REFERENCE_SPACE_TYPE_LOCAL;
                localFloorSpaceSupported |= type == XR_REFERENCE_SPACE_TYPE_LOCAL_FLOOR;
                stageSpaceSupported |= type == XR_REFERENCE_SPACE_TYPE_STAGE;
            }
        }
    }
    LOG_INFO(Graphics,
             "OpenXR GL: runtime reference spaces local={} localFloor={} stage={} (using LOCAL; game camera is anchored at virtual eye height)",
             localSpaceSupported, localFloorSpaceSupported, stageSpaceSupported);

    if (!CreateActions())
    {
        Destroy();
        return false;
    }

    XrReferenceSpaceCreateInfo spaceInfo{XR_TYPE_REFERENCE_SPACE_CREATE_INFO};
    spaceInfo.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL;
    spaceInfo.poseInReferenceSpace.orientation.w = 1.0f;
    result = xrCreateReferenceSpace(_session, &spaceInfo, &_space);
    if (XR_FAILED(result))
        return FailXR(result, "xrCreateReferenceSpace(LOCAL)");

    if (!CreateSwapchains())
    {
        Destroy();
        return false;
    }
    _initialized = true;
    SDL_LogInfo(SDL_LOG_CATEGORY_VIDEO, "OpenXR GL: lazy WGL session and stereo swapchains initialized");
    return true;
#endif
}

bool OpenXRGL::SuggestBindings(const char* profilePath, const std::vector<std::pair<XrPath, XrAction>>& bindings)
{
    XrPath profile = XR_NULL_PATH;
    XrResult result = xrStringToPath(_instance, profilePath, &profile);
    if (XR_FAILED(result))
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_INPUT, "OpenXR GL: binding profile path unavailable: %s (%d)", profilePath, result);
        return false;
    }
    std::vector<XrActionSuggestedBinding> suggested;
    suggested.reserve(bindings.size());
    for (const auto& [path, action] : bindings)
    {
        if (path != XR_NULL_PATH && action != XR_NULL_HANDLE)
            suggested.push_back({action, path});
    }
    if (suggested.empty())
        return false;
    XrInteractionProfileSuggestedBinding info{XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING};
    info.interactionProfile = profile;
    info.countSuggestedBindings = static_cast<uint32_t>(suggested.size());
    info.suggestedBindings = suggested.data();
    result = xrSuggestInteractionProfileBindings(_instance, &info);
    if (XR_FAILED(result))
    {
        LOG_WARN(Graphics, "OpenXR GL: bindings rejected for {} (result {})", profilePath, static_cast<int>(result));
        SDL_LogWarn(SDL_LOG_CATEGORY_INPUT, "OpenXR GL: binding suggestion rejected for %s (%d)", profilePath, result);
    }
    else
    {
        LOG_INFO(Graphics, "OpenXR GL: suggested {} bindings for {}", suggested.size(), profilePath);
        SDL_LogInfo(SDL_LOG_CATEGORY_INPUT, "OpenXR GL: suggested %zu bindings for %s", suggested.size(), profilePath);
    }
    return XR_SUCCEEDED(result);
}

bool OpenXRGL::CreateActions()
{
    XrActionSetCreateInfo actionSetInfo{XR_TYPE_ACTION_SET_CREATE_INFO};
    std::strncpy(actionSetInfo.actionSetName, "gameplay", XR_MAX_ACTION_SET_NAME_SIZE - 1);
    std::strncpy(actionSetInfo.localizedActionSetName, "Gameplay", XR_MAX_LOCALIZED_ACTION_SET_NAME_SIZE - 1);
    actionSetInfo.priority = 0;
    XrResult result = xrCreateActionSet(_instance, &actionSetInfo, &_actionSet);
    if (XR_FAILED(result))
        return FailXR(result, "xrCreateActionSet");

    result = xrStringToPath(_instance, "/user/hand/left", &_handPaths[0]);
    if (XR_FAILED(result))
        return FailXR(result, "xrStringToPath(left hand)");
    result = xrStringToPath(_instance, "/user/hand/right", &_handPaths[1]);
    if (XR_FAILED(result))
        return FailXR(result, "xrStringToPath(right hand)");

    const XrPath subactionPaths[] = {_handPaths[0], _handPaths[1]};
    auto createAction = [&](const char* name, const char* localized, XrActionType type, XrAction* output)
    {
        XrActionCreateInfo info{XR_TYPE_ACTION_CREATE_INFO};
        std::strncpy(info.actionName, name, XR_MAX_ACTION_NAME_SIZE - 1);
        std::strncpy(info.localizedActionName, localized, XR_MAX_LOCALIZED_ACTION_NAME_SIZE - 1);
        info.actionType = type;
        info.countSubactionPaths = 2;
        info.subactionPaths = subactionPaths;
        const XrResult createResult = xrCreateAction(_actionSet, &info, output);
        return XR_SUCCEEDED(createResult) ? XR_SUCCESS : createResult;
    };
    auto make = [&](const char* name, const char* localized, XrActionType type, XrAction& output)
    {
        const XrResult actionResult = createAction(name, localized, type, &output);
        return XR_SUCCEEDED(actionResult) || FailXR(actionResult, name);
    };
    if (!make("select", "Select", XR_ACTION_TYPE_BOOLEAN_INPUT, _selectAction) ||
        !make("menu", "Menu", XR_ACTION_TYPE_BOOLEAN_INPUT, _menuAction) ||
        !make("primary", "Primary Button", XR_ACTION_TYPE_BOOLEAN_INPUT, _primaryAction) ||
        !make("secondary", "Secondary Button", XR_ACTION_TYPE_BOOLEAN_INPUT, _secondaryAction) ||
        !make("trigger", "Trigger", XR_ACTION_TYPE_FLOAT_INPUT, _triggerAction) ||
        !make("squeeze", "Squeeze", XR_ACTION_TYPE_FLOAT_INPUT, _squeezeAction) ||
        !make("grip_click", "Grip Press", XR_ACTION_TYPE_BOOLEAN_INPUT, _gripClickAction) ||
        !make("thumbstick", "Thumbstick", XR_ACTION_TYPE_VECTOR2F_INPUT, _thumbstickAction) ||
        !make("thumbstick_click", "Thumbstick Click", XR_ACTION_TYPE_BOOLEAN_INPUT, _thumbstickClickAction) ||
        !make("grip_pose", "Grip Pose", XR_ACTION_TYPE_POSE_INPUT, _gripPoseAction) ||
        !make("aim_pose", "Aim Pose", XR_ACTION_TYPE_POSE_INPUT, _aimPoseAction) ||
        !make("haptic", "Haptic Output", XR_ACTION_TYPE_VIBRATION_OUTPUT, _hapticAction))
        return false;

    auto path = [&](const char* value) -> XrPath
    {
        XrPath resultPath = XR_NULL_PATH;
        if (XR_FAILED(xrStringToPath(_instance, value, &resultPath)))
            return XR_NULL_PATH;
        return resultPath;
    };
    std::vector<std::pair<XrPath, XrAction>> simple;
    std::vector<std::pair<XrPath, XrAction>> touch;
    std::vector<std::pair<XrPath, XrAction>> microsoft;
    std::vector<std::pair<XrPath, XrAction>> valve;
    std::vector<std::pair<XrPath, XrAction>> frame;
    for (int hand = 0; hand < 2; ++hand)
    {
        const char* side = hand == 0 ? "left" : "right";
        auto add = [&](std::vector<std::pair<XrPath, XrAction>>& list, const char* suffix, XrAction action)
        {
            const std::string full = std::string("/user/hand/") + side + suffix;
            list.emplace_back(path(full.c_str()), action);
        };

        add(simple, "/input/select/click", _selectAction);
        add(simple, "/input/menu/click", _menuAction);
        add(simple, "/input/grip/click", _gripClickAction);
        add(simple, "/input/grip/pose", _gripPoseAction);
        add(simple, "/input/aim/pose", _aimPoseAction);
        add(simple, "/output/haptic", _hapticAction);

        add(touch, "/input/trigger/click", _selectAction);
        add(touch, "/input/trigger/value", _triggerAction);
        add(touch, "/input/squeeze/value", _squeezeAction);
        add(touch, "/input/thumbstick", _thumbstickAction);
        add(touch, "/input/thumbstick/click", _thumbstickClickAction);
        add(touch, hand == 0 ? "/input/x/click" : "/input/a/click", _primaryAction);
        add(touch, hand == 0 ? "/input/y/click" : "/input/b/click", _secondaryAction);
        add(touch, "/input/grip/pose", _gripPoseAction);
        add(touch, "/input/aim/pose", _aimPoseAction);
        add(touch, "/output/haptic", _hapticAction);
        if (hand == 0)
            add(touch, "/input/menu/click", _menuAction);

        add(microsoft, "/input/select/click", _selectAction);
        add(microsoft, "/input/menu/click", _menuAction);
        add(microsoft, "/input/trigger/value", _triggerAction);
        add(microsoft, "/input/trigger/click", _selectAction);
        add(microsoft, "/input/squeeze/click", _gripClickAction);
        add(microsoft, "/input/thumbstick", _thumbstickAction);
        add(microsoft, "/input/thumbstick/click", _thumbstickClickAction);
        add(microsoft, "/input/grip/pose", _gripPoseAction);
        add(microsoft, "/input/aim/pose", _aimPoseAction);
        add(microsoft, "/output/haptic", _hapticAction);

        add(valve, "/input/trigger/value", _triggerAction);
        add(valve, "/input/trigger/click", _selectAction);
        add(valve, "/input/squeeze/value", _squeezeAction);
        add(valve, "/input/thumbstick", _thumbstickAction);
        add(valve, "/input/thumbstick/click", _thumbstickClickAction);
        add(valve, hand == 0 ? "/input/x/click" : "/input/a/click", _primaryAction);
        add(valve, hand == 0 ? "/input/y/click" : "/input/b/click", _secondaryAction);
        add(valve, "/input/grip/pose", _gripPoseAction);
        add(valve, "/input/aim/pose", _aimPoseAction);
        add(valve, "/output/haptic", _hapticAction);
        if (hand == 0)
            add(valve, "/input/system/click", _menuAction);

        if (hand == 0)
        {
            add(frame, "/input/view/click", _menuAction);
            add(frame, "/input/system/click", _menuAction);
            add(frame, "/input/dpad_up/click", _primaryAction);
            add(frame, "/input/dpad_down/click", _secondaryAction);
            add(frame, "/input/dpad_left/click", _primaryAction);
            add(frame, "/input/dpad_right/click", _secondaryAction);
        }
        else
        {
            add(frame, "/input/a/click", _primaryAction);
            add(frame, "/input/b/click", _secondaryAction);
            add(frame, "/input/x/click", _primaryAction);
            add(frame, "/input/y/click", _secondaryAction);
            add(frame, "/input/menu/click", _menuAction);
            add(frame, "/input/system/click", _menuAction);
        }
        add(frame, "/input/bumper/click", _selectAction);
        add(frame, "/input/trigger/value", _triggerAction);
        add(frame, "/input/trigger/click", _selectAction);
        add(frame, "/input/squeeze/value", _squeezeAction);
        // Squeeze is the VR grip action (pick up / interact). Do not also
        // bind its click to Select: the combat profile maps Select to fire,
        // and the UI cursor uses it as a click.
        add(frame, "/input/squeeze/click", _gripClickAction);
        add(frame, "/input/thumbstick", _thumbstickAction);
        add(frame, "/input/thumbstick/click", _thumbstickClickAction);
        add(frame, "/input/grip/pose", _gripPoseAction);
        add(frame, "/input/aim/pose", _aimPoseAction);
        add(frame, "/output/haptic", _hapticAction);
    }
    // The simple-controller profile is the broad compatibility baseline. Richer
    // Touch bindings add triggers, face buttons and thumbsticks when supported.
    SuggestBindings("/interaction_profiles/khr/simple_controller", simple);
    SuggestBindings("/interaction_profiles/oculus/touch_controller", touch);
    SuggestBindings("/interaction_profiles/microsoft/motion_controller", microsoft);
    SuggestBindings("/interaction_profiles/valve/index_controller", valve);
    if (_frameControllerExtensionEnabled)
        SuggestBindings("/interaction_profiles/valve/frame_controller_valve", frame);

    XrSessionActionSetsAttachInfo attachInfo{XR_TYPE_SESSION_ACTION_SETS_ATTACH_INFO};
    attachInfo.countActionSets = 1;
    attachInfo.actionSets = &_actionSet;
    result = xrAttachSessionActionSets(_session, &attachInfo);
    if (XR_FAILED(result))
        return FailXR(result, "xrAttachSessionActionSets");
    _actionsAttached = true;

    for (int hand = 0; hand < 2; ++hand)
    {
        XrActionSpaceCreateInfo gripInfo{XR_TYPE_ACTION_SPACE_CREATE_INFO};
        gripInfo.action = _gripPoseAction;
        gripInfo.subactionPath = _handPaths[hand];
        gripInfo.poseInActionSpace.orientation.w = 1.0f;
        result = xrCreateActionSpace(_session, &gripInfo, &_gripSpaces[hand]);
        if (XR_FAILED(result))
            return FailXR(result, "xrCreateActionSpace(grip)");
        XrActionSpaceCreateInfo aimInfo{XR_TYPE_ACTION_SPACE_CREATE_INFO};
        aimInfo.action = _aimPoseAction;
        aimInfo.subactionPath = _handPaths[hand];
        aimInfo.poseInActionSpace.orientation.w = 1.0f;
        result = xrCreateActionSpace(_session, &aimInfo, &_aimSpaces[hand]);
        if (XR_FAILED(result))
            return FailXR(result, "xrCreateActionSpace(aim)");
    }
    return true;
}

bool OpenXRGL::SyncActions()
{
    _inputState = {};
    if (!_initialized || !_requested || !_actionsAttached || _instanceLossPending)
        return false;
    if (!PollEvents() || !_sessionRunning)
        return false;

    XrActiveActionSet activeSet{};
    activeSet.actionSet = _actionSet;
    activeSet.subactionPath = XR_NULL_PATH;
    XrActionsSyncInfo syncInfo{XR_TYPE_ACTIONS_SYNC_INFO};
    syncInfo.countActiveActionSets = 1;
    syncInfo.activeActionSets = &activeSet;
    const XrResult result = xrSyncActions(_session, &syncInfo);
    if (result != XR_SESSION_NOT_FOCUSED && XR_FAILED(result))
        return FailXR(result, "xrSyncActions");
    if (result == XR_SESSION_NOT_FOCUSED)
        return false;

    const XrTime sampleTime = _frameState.predictedDisplayTime;
    ReadActions(sampleTime);
    if (_inputState.active && _renderModelExtensionEnabled && !_controllerRenderModelsQueried)
        LoadControllerRenderModels();
    return _inputState.active;
}

bool OpenXRGL::LoadControllerRenderModels()
{
    if (!_session || !_enumerateInteractionRenderModelIds || !_getRenderModelPoseTopLevelUserPath ||
        !_createRenderModel || !_destroyRenderModel || !_getRenderModelProperties || !_createRenderModelAsset ||
        !_destroyRenderModelAsset || !_getRenderModelAssetData)
        return false;

    XrInteractionRenderModelIdsEnumerateInfoEXT enumerateInfo{
        XR_TYPE_INTERACTION_RENDER_MODEL_IDS_ENUMERATE_INFO_EXT};
    uint32_t modelCount = 0;
    XrResult result = _enumerateInteractionRenderModelIds(_session, &enumerateInfo, 0, &modelCount, nullptr);
    if (XR_FAILED(result) || modelCount == 0)
        return false; // Profiles can be reported a frame later; retry while input is active.

    std::vector<XrRenderModelIdEXT> modelIds(modelCount);
    result = _enumerateInteractionRenderModelIds(_session, &enumerateInfo, modelCount, &modelCount, modelIds.data());
    if (XR_FAILED(result))
        return false;
    _controllerRenderModelsQueried = true;

    for (XrRenderModelIdEXT modelId : modelIds)
    {
        XrRenderModelCreateInfoEXT createInfo{XR_TYPE_RENDER_MODEL_CREATE_INFO_EXT};
        createInfo.renderModelId = modelId;
        XrRenderModelEXT model = XR_NULL_HANDLE;
        if (XR_FAILED(_createRenderModel(_session, &createInfo, &model)))
            continue;
        bool keepModelHandle = false;

        size_t handIndex = 2;
        XrInteractionRenderModelTopLevelUserPathGetInfoEXT pathInfo{
            XR_TYPE_INTERACTION_RENDER_MODEL_TOP_LEVEL_USER_PATH_GET_INFO_EXT};
        pathInfo.topLevelUserPathCount = 2;
        pathInfo.topLevelUserPaths = _handPaths;
        XrPath userPath = XR_NULL_PATH;
        if (XR_SUCCEEDED(_getRenderModelPoseTopLevelUserPath(model, &pathInfo, &userPath)))
        {
            if (userPath == _handPaths[0]) handIndex = 0;
            else if (userPath == _handPaths[1]) handIndex = 1;
        }
        if (handIndex < 2 && _controllerModelGlb[handIndex].empty())
        {
            if (_createRenderModelSpace && _controllerRenderModelSpaces[handIndex] == XR_NULL_HANDLE)
            {
                XrRenderModelSpaceCreateInfoEXT spaceInfo{XR_TYPE_RENDER_MODEL_SPACE_CREATE_INFO_EXT};
                spaceInfo.renderModel = model;
                XrSpace modelSpace = XR_NULL_HANDLE;
                const XrResult spaceResult = _createRenderModelSpace(_session, &spaceInfo, &modelSpace);
                if (XR_SUCCEEDED(spaceResult))
                {
                    _controllerRenderModels[handIndex] = model;
                    _controllerRenderModelSpaces[handIndex] = modelSpace;
                    keepModelHandle = true;
                    LOG_INFO(Graphics, "OpenXR GL: created {} runtime controller render-model space",
                             handIndex == 0 ? "left" : "right");
                }
                else
                {
                    LOG_WARN(Graphics, "OpenXR GL: could not create {} controller render-model space ({}); using grip pose",
                             handIndex == 0 ? "left" : "right", XrResultName(spaceResult));
                }
            }

            XrRenderModelPropertiesGetInfoEXT propertiesInfo{XR_TYPE_RENDER_MODEL_PROPERTIES_GET_INFO_EXT};
            XrRenderModelPropertiesEXT properties{XR_TYPE_RENDER_MODEL_PROPERTIES_EXT};
            if (XR_SUCCEEDED(_getRenderModelProperties(model, &propertiesInfo, &properties)))
            {
                XrRenderModelAssetCreateInfoEXT assetInfo{XR_TYPE_RENDER_MODEL_ASSET_CREATE_INFO_EXT};
                assetInfo.cacheId = properties.cacheId;
                XrRenderModelAssetEXT asset = XR_NULL_HANDLE;
                if (XR_SUCCEEDED(_createRenderModelAsset(_session, &assetInfo, &asset)))
                {
                    XrRenderModelAssetDataGetInfoEXT dataInfo{XR_TYPE_RENDER_MODEL_ASSET_DATA_GET_INFO_EXT};
                    XrRenderModelAssetDataEXT data{XR_TYPE_RENDER_MODEL_ASSET_DATA_EXT};
                    result = _getRenderModelAssetData(asset, &dataInfo, &data);
                    if ((XR_SUCCEEDED(result) || result == XR_ERROR_SIZE_INSUFFICIENT) && data.bufferCountOutput > 0)
                    {
                        std::vector<uint8_t> bytes(data.bufferCountOutput);
                        data.bufferCapacityInput = static_cast<uint32_t>(bytes.size());
                        data.bufferCountOutput = 0;
                        data.buffer = bytes.data();
                        result = _getRenderModelAssetData(asset, &dataInfo, &data);
                        if (XR_SUCCEEDED(result) && data.bufferCountOutput <= bytes.size())
                        {
                            bytes.resize(data.bufferCountOutput);
                            if (bytes.size() >= 12 && bytes[0] == 'g' && bytes[1] == 'l' &&
                                bytes[2] == 'T' && bytes[3] == 'F')
                            {
                                _controllerModelGlb[handIndex] = std::move(bytes);
                                LOG_INFO(Graphics, "OpenXR GL: loaded static {} controller GLB ({} bytes)",
                                         handIndex == 0 ? "left" : "right", _controllerModelGlb[handIndex].size());
                            }
                        }
                    }
                    _destroyRenderModelAsset(asset);
                }
            }
        }
        if (!keepModelHandle)
            _destroyRenderModel(model);
    }
    return true;
}

void OpenXRGL::ReadActions(XrTime displayTime)
{
    OpenXRInputState sampled{};
    for (int hand = 0; hand < 2; ++hand)
    {
        OpenXRHandState& state = sampled.hands[hand];
        const XrPath subaction = _handPaths[hand];
        auto readBoolean = [&](XrAction action)
        {
            XrActionStateGetInfo getInfo{XR_TYPE_ACTION_STATE_GET_INFO};
            getInfo.action = action;
            getInfo.subactionPath = subaction;
            XrActionStateBoolean value{XR_TYPE_ACTION_STATE_BOOLEAN};
            if (action == XR_NULL_HANDLE || XR_FAILED(xrGetActionStateBoolean(_session, &getInfo, &value)) ||
                !value.isActive)
                return false;
            state.active = true;
            return value.currentState == XR_TRUE;
        };
        auto readFloat = [&](XrAction action)
        {
            XrActionStateGetInfo getInfo{XR_TYPE_ACTION_STATE_GET_INFO};
            getInfo.action = action;
            getInfo.subactionPath = subaction;
            XrActionStateFloat value{XR_TYPE_ACTION_STATE_FLOAT};
            if (action == XR_NULL_HANDLE || XR_FAILED(xrGetActionStateFloat(_session, &getInfo, &value)) ||
                !value.isActive)
                return 0.0f;
            state.active = true;
            return value.currentState;
        };

        state.select = readBoolean(_selectAction);
        state.menu = readBoolean(_menuAction);
        state.primary = readBoolean(_primaryAction);
        state.secondary = readBoolean(_secondaryAction);
        state.thumbstickClick = readBoolean(_thumbstickClickAction);
        state.trigger = readFloat(_triggerAction);
        state.squeeze = readFloat(_squeezeAction);
        if (readBoolean(_gripClickAction))
            state.squeeze = 1.0f;

        XrActionStateGetInfo thumbInfo{XR_TYPE_ACTION_STATE_GET_INFO};
        thumbInfo.action = _thumbstickAction;
        thumbInfo.subactionPath = subaction;
        XrActionStateVector2f thumb{XR_TYPE_ACTION_STATE_VECTOR2F};
        if (XR_SUCCEEDED(xrGetActionStateVector2f(_session, &thumbInfo, &thumb)) && thumb.isActive)
        {
            state.active = true;
            state.thumbstickX = thumb.currentState.x;
            state.thumbstickY = thumb.currentState.y;
        }

        if (displayTime != 0)
        {
            XrActionStateGetInfo poseInfo{XR_TYPE_ACTION_STATE_GET_INFO};
            poseInfo.action = _gripPoseAction;
            poseInfo.subactionPath = subaction;
            XrActionStatePose gripState{XR_TYPE_ACTION_STATE_POSE};
            if (XR_SUCCEEDED(xrGetActionStatePose(_session, &poseInfo, &gripState)) && gripState.isActive)
            {
                XrSpaceLocation location{XR_TYPE_SPACE_LOCATION};
                if (XR_SUCCEEDED(xrLocateSpace(_gripSpaces[hand], _space, displayTime, &location)) &&
                    (location.locationFlags & (XR_SPACE_LOCATION_POSITION_VALID_BIT |
                                               XR_SPACE_LOCATION_ORIENTATION_VALID_BIT)) ==
                        (XR_SPACE_LOCATION_POSITION_VALID_BIT | XR_SPACE_LOCATION_ORIENTATION_VALID_BIT))
                {
                    state.gripPoseValid = true;
                    state.gripPose = location.pose;
                    state.active = true;
                }
            }
            poseInfo.action = _aimPoseAction;
            XrActionStatePose aimState{XR_TYPE_ACTION_STATE_POSE};
            if (XR_SUCCEEDED(xrGetActionStatePose(_session, &poseInfo, &aimState)) && aimState.isActive)
            {
                XrSpaceLocation location{XR_TYPE_SPACE_LOCATION};
                if (XR_SUCCEEDED(xrLocateSpace(_aimSpaces[hand], _space, displayTime, &location)) &&
                    (location.locationFlags & (XR_SPACE_LOCATION_POSITION_VALID_BIT |
                                               XR_SPACE_LOCATION_ORIENTATION_VALID_BIT)) ==
                        (XR_SPACE_LOCATION_POSITION_VALID_BIT | XR_SPACE_LOCATION_ORIENTATION_VALID_BIT))
                {
                    state.aimPoseValid = true;
                    state.aimPose = location.pose;
                    state.active = true;
                }
            }
        }
        // Log controller changes rather than only the first nonzero sample.
        // Analog values are rounded to tenths to avoid flooding the log with
        // sensor noise while still showing useful trigger and stick changes.
        const OpenXRHandState& previous = _lastLoggedControllerInput[hand];
        const auto axisChanged = [](float current, float before)
        {
            return std::lround(current * 10.0f) != std::lround(before * 10.0f);
        };
        const bool changed = !_hasLoggedControllerInput[hand]
                                 ? (state.active || state.select || state.menu || state.primary || state.secondary ||
                                    state.thumbstickClick || std::fabs(state.trigger) >= 0.05f ||
                                    std::fabs(state.squeeze) >= 0.05f || std::fabs(state.thumbstickX) >= 0.05f ||
                                    std::fabs(state.thumbstickY) >= 0.05f)
                                 : (state.active != previous.active || state.gripPoseValid != previous.gripPoseValid ||
                                    state.aimPoseValid != previous.aimPoseValid || state.select != previous.select ||
                                    state.menu != previous.menu || state.primary != previous.primary ||
                                    state.secondary != previous.secondary ||
                                    state.thumbstickClick != previous.thumbstickClick ||
                                    axisChanged(state.trigger, previous.trigger) ||
                                    axisChanged(state.squeeze, previous.squeeze) ||
                                    axisChanged(state.thumbstickX, previous.thumbstickX) ||
                                    axisChanged(state.thumbstickY, previous.thumbstickY));
        if (changed)
        {
            LOG_INFO(Graphics,
                     "OpenXR GL: {} controller state (active={}, gripPose={}, aimPose={}, select={}, menu={}, primary={}, secondary={}, stickClick={}, trigger={:.1f}, squeeze={:.1f}, stick=({:.1f},{:.1f}))",
                     hand == 0 ? "left" : "right", state.active, state.gripPoseValid, state.aimPoseValid,
                     state.select, state.menu, state.primary, state.secondary, state.thumbstickClick,
                     state.trigger, state.squeeze, state.thumbstickX, state.thumbstickY);
        }
        _lastLoggedControllerInput[hand] = state;
        _hasLoggedControllerInput[hand] = true;
        sampled.active = sampled.active || state.active;
    }
    _inputState = sampled;
}

bool OpenXRGL::ApplyHaptics(Poseidon::XRHand hand, float amplitude, float durationSeconds)
{
    if (!_sessionRunning || !_requested || _hapticAction == XR_NULL_HANDLE)
        return false;
    const int handIndex = static_cast<int>(hand);
    if (handIndex < 0 || handIndex > 1)
        return false;
    XrHapticActionInfo hapticInfo{XR_TYPE_HAPTIC_ACTION_INFO};
    hapticInfo.action = _hapticAction;
    hapticInfo.subactionPath = _handPaths[handIndex];
    if (amplitude <= 0.0f)
        return XR_SUCCEEDED(xrStopHapticFeedback(_session, &hapticInfo));

    XrHapticVibration vibration{XR_TYPE_HAPTIC_VIBRATION};
    vibration.amplitude = std::clamp(amplitude, 0.0f, 1.0f);
    vibration.frequency = XR_FREQUENCY_UNSPECIFIED;
    vibration.duration = static_cast<XrDuration>(std::max(0.05f, durationSeconds) * 1'000'000'000.0f);
    return XR_SUCCEEDED(xrApplyHapticFeedback(_session, &hapticInfo,
                                              reinterpret_cast<const XrHapticBaseHeader*>(&vibration)));
}

bool OpenXRGL::CreateSwapchains()
{
#if !defined(_WIN32)
    return false;
#else
    uint32_t viewCount = 0;
    XrResult result = xrEnumerateViewConfigurationViews(_instance, _system,
        XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, 0, &viewCount, nullptr);
    if (XR_FAILED(result) || viewCount != kEyeCount)
        return FailXR(XR_FAILED(result) ? result : XR_ERROR_VIEW_CONFIGURATION_TYPE_UNSUPPORTED,
                    "xrEnumerateViewConfigurationViews(count)");

    std::vector<XrViewConfigurationView> configViews(viewCount,
        XrViewConfigurationView{XR_TYPE_VIEW_CONFIGURATION_VIEW});
    result = xrEnumerateViewConfigurationViews(_instance, _system, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO,
                                                viewCount, &viewCount, configViews.data());
    if (XR_FAILED(result))
        return FailXR(result, "xrEnumerateViewConfigurationViews(list)");

    uint32_t formatCount = 0;
    result = xrEnumerateSwapchainFormats(_session, 0, &formatCount, nullptr);
    if (XR_FAILED(result))
        return FailXR(result, "xrEnumerateSwapchainFormats(count)");
    std::vector<int64_t> formats(formatCount);
    result = xrEnumerateSwapchainFormats(_session, formatCount, &formatCount, formats.data());
    if (XR_FAILED(result))
        return FailXR(result, "xrEnumerateSwapchainFormats(list)");
    int64_t chosenFormat = 0;
    for (const int64_t candidate : {static_cast<int64_t>(GL_SRGB8_ALPHA8), static_cast<int64_t>(GL_RGBA8)})
    {
        if (std::find(formats.begin(), formats.end(), candidate) != formats.end())
        {
            chosenFormat = candidate;
            break;
        }
    }
    if (!chosenFormat)
        return FailXR(XR_ERROR_SWAPCHAIN_FORMAT_UNSUPPORTED, "selecting an RGBA8 swapchain format");

    for (uint32_t eye = 0; eye < kEyeCount; ++eye)
    {
        Swapchain& swapchain = _swapchains[eye];
        swapchain.width = configViews[eye].recommendedImageRectWidth;
        swapchain.height = configViews[eye].recommendedImageRectHeight;
        XrSwapchainCreateInfo createInfo{XR_TYPE_SWAPCHAIN_CREATE_INFO};
        createInfo.usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_SAMPLED_BIT;
        createInfo.format = chosenFormat;
        // The engine renders through a normal single-sample FBO. If a runtime
        // recommends MSAA, it still accepts sampleCount 1; resolving from a
        // multisample intermediate would need a separate renderer path.
        createInfo.sampleCount = 1;
        createInfo.width = swapchain.width;
        createInfo.height = swapchain.height;
        createInfo.faceCount = 1;
        createInfo.arraySize = 1;
        createInfo.mipCount = 1;
        XrSwapchainCreateInfoFoveationFB foveationCreateInfo{XR_TYPE_SWAPCHAIN_CREATE_INFO_FOVEATION_FB};
        if (_foveationExtensionEnabled && (_eyeTrackedFoveationEnabled || _fixedFoveationRequested))
        {
            foveationCreateInfo.flags = XR_SWAPCHAIN_CREATE_FOVEATION_SCALED_BIN_BIT_FB;
            createInfo.next = &foveationCreateInfo;
        }
        result = xrCreateSwapchain(_session, &createInfo, &swapchain.handle);
        if (XR_FAILED(result) && createInfo.next)
        {
            LOG_WARN(Graphics, "OpenXR GL: foveated swapchain creation failed ({}); retrying without foveation",
                     static_cast<int>(result));
            createInfo.next = nullptr;
            _foveationExtensionEnabled = false;
            _eyeTrackedFoveationEnabled = false;
            result = xrCreateSwapchain(_session, &createInfo, &swapchain.handle);
        }
        if (XR_FAILED(result))
            return FailXR(result, "xrCreateSwapchain");

        uint32_t imageCount = 0;
        result = xrEnumerateSwapchainImages(swapchain.handle, 0, &imageCount, nullptr);
        if (XR_FAILED(result))
            return FailXR(result, "xrEnumerateSwapchainImages(count)");
        std::vector<XrSwapchainImageOpenGLKHR> xrImages(imageCount,
            XrSwapchainImageOpenGLKHR{XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_KHR});
        result = xrEnumerateSwapchainImages(swapchain.handle, imageCount, &imageCount,
            reinterpret_cast<XrSwapchainImageBaseHeader*>(xrImages.data()));
        if (XR_FAILED(result))
            return FailXR(result, "xrEnumerateSwapchainImages(list)");

        swapchain.images.resize(imageCount);
        for (uint32_t image = 0; image < imageCount; ++image)
            swapchain.images[image] = xrImages[image].image;
        swapchain.framebuffers.resize(imageCount, 0);
        swapchain.depthBuffers.resize(imageCount, 0);
        glGenFramebuffers(static_cast<GLsizei>(imageCount), swapchain.framebuffers.data());
        glGenRenderbuffers(static_cast<GLsizei>(imageCount), swapchain.depthBuffers.data());
        for (uint32_t image = 0; image < imageCount; ++image)
        {
            glBindFramebuffer(GL_FRAMEBUFFER, swapchain.framebuffers[image]);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                                   swapchain.images[image], 0);
            glBindRenderbuffer(GL_RENDERBUFFER, swapchain.depthBuffers[image]);
            glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24,
                                  static_cast<GLsizei>(swapchain.width), static_cast<GLsizei>(swapchain.height));
            glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER,
                                      swapchain.depthBuffers[image]);
            const GLenum drawBuffer = GL_COLOR_ATTACHMENT0;
            glDrawBuffers(1, &drawBuffer);
            if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
            {
                glBindFramebuffer(GL_FRAMEBUFFER, 0);
                return FailXR(XR_ERROR_RUNTIME_FAILURE, "creating an eye framebuffer");
            }
        }
    }
    if (_foveationExtensionEnabled && (_eyeTrackedFoveationEnabled || _fixedFoveationRequested))
    {
        XrFoveationEyeTrackedProfileCreateInfoMETA eyeTrackedInfo{
            XR_TYPE_FOVEATION_EYE_TRACKED_PROFILE_CREATE_INFO_META};
        XrFoveationLevelProfileCreateInfoFB levelInfo{XR_TYPE_FOVEATION_LEVEL_PROFILE_CREATE_INFO_FB};
        levelInfo.level = XR_FOVEATION_LEVEL_MEDIUM_FB;
        levelInfo.verticalOffset = 0.0f;
        levelInfo.dynamic = XR_FOVEATION_DYNAMIC_DISABLED_FB;
        levelInfo.next = _eyeTrackedFoveationEnabled ? &eyeTrackedInfo : nullptr;
        XrFoveationProfileCreateInfoFB profileInfo{XR_TYPE_FOVEATION_PROFILE_CREATE_INFO_FB};
        profileInfo.next = &levelInfo;
        result = _createFoveationProfile(_session, &profileInfo, &_foveationProfile);
        if (XR_FAILED(result))
        {
            LOG_WARN(Graphics, "OpenXR GL: foveation profile creation failed ({}); continuing without it",
                     static_cast<int>(result));
            _foveationProfile = XR_NULL_HANDLE;
        }
        else
        {
            bool applied = true;
            for (const Swapchain& swapchain : _swapchains)
            {
                XrSwapchainStateFoveationFB state{XR_TYPE_SWAPCHAIN_STATE_FOVEATION_FB};
                state.profile = _foveationProfile;
                const XrResult updateResult = _updateSwapchain(
                    swapchain.handle, reinterpret_cast<const XrSwapchainStateBaseHeaderFB*>(&state));
                if (XR_FAILED(updateResult))
                {
                    applied = false;
                    LOG_WARN(Graphics, "OpenXR GL: applying foveation to swapchain failed ({})",
                             static_cast<int>(updateResult));
                }
            }
            if (applied)
                LOG_INFO(Graphics, "OpenXR GL: {} foveation enabled at medium level",
                         _eyeTrackedFoveationEnabled ? "eye-tracked" : "centered");
            else
                LOG_WARN(Graphics, "OpenXR GL: foveation profile was not applied to every eye");
        }
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    return true;
#endif
}

bool OpenXRGL::PollEvents()
{
    XrEventDataBuffer event{XR_TYPE_EVENT_DATA_BUFFER};
    for (;;)
    {
        event = XrEventDataBuffer{XR_TYPE_EVENT_DATA_BUFFER};
        const XrResult result = xrPollEvent(_instance, &event);
        if (result == XR_EVENT_UNAVAILABLE)
            break;
        if (XR_FAILED(result))
            return FailXR(result, "xrPollEvent");

        if (event.type == XR_TYPE_EVENT_DATA_INSTANCE_LOSS_PENDING)
        {
            _instanceLossPending = true;
            _requested = false;
            return false;
        }
        if (event.type == XR_TYPE_EVENT_DATA_INTERACTION_PROFILE_CHANGED)
        {
            const auto* changed = reinterpret_cast<const XrEventDataInteractionProfileChanged*>(&event);
            if (changed->session == _session)
            {
                for (size_t hand = 0; hand < 2; ++hand)
                {
                    XrInteractionProfileState profileState{XR_TYPE_INTERACTION_PROFILE_STATE};
                    if (XR_SUCCEEDED(xrGetCurrentInteractionProfile(_session, _handPaths[hand], &profileState)))
                    {
                        char profileName[XR_MAX_PATH_LENGTH]{};
                        uint32_t written = 0;
                        if (profileState.interactionProfile != XR_NULL_PATH &&
                            XR_SUCCEEDED(xrPathToString(_instance, profileState.interactionProfile,
                                                        sizeof(profileName), &written, profileName)))
                            LOG_INFO(Graphics, "OpenXR GL: {} hand uses interaction profile {}",
                                     hand == 0 ? "left" : "right", profileName);
                        else
                            LOG_WARN(Graphics, "OpenXR GL: {} hand has no active interaction profile",
                                     hand == 0 ? "left" : "right");
                    }
                }
            }
        }
        if (event.type != XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED)
            continue;

        const auto* state = reinterpret_cast<const XrEventDataSessionStateChanged*>(&event);
        if (state->session != _session)
            continue;
        _sessionState = state->state;
        LOG_INFO(Graphics, "OpenXR GL: session state changed to {}", static_cast<int>(state->state));
        if (state->state == XR_SESSION_STATE_READY && _requested && !_sessionRunning)
        {
            XrSessionBeginInfo beginInfo{XR_TYPE_SESSION_BEGIN_INFO};
            beginInfo.primaryViewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
            const XrResult beginResult = xrBeginSession(_session, &beginInfo);
            if (XR_FAILED(beginResult))
                return FailXR(beginResult, "xrBeginSession");
            _sessionRunning = true;
            LOG_INFO(Graphics, "OpenXR GL: session entered running state; stereo rendering can begin");
        }
        else if (state->state == XR_SESSION_STATE_STOPPING && _sessionRunning)
        {
            const XrResult endResult = xrEndSession(_session);
            if (XR_FAILED(endResult))
                return FailXR(endResult, "xrEndSession");
            _sessionRunning = false;
            LOG_INFO(Graphics, "OpenXR GL: session stopped; flat rendering active");
        }
        else if (state->state == XR_SESSION_STATE_EXITING || state->state == XR_SESSION_STATE_LOSS_PENDING)
        {
            _requested = false;
            LOG_WARN(Graphics, "OpenXR GL: runtime is exiting or losing the session; flat rendering active");
        }
    }
    return true;
}

bool OpenXRGL::BeginFrame(std::array<OpenXREye, 2>& eyes)
{
    _monoscopicQuadEnabled = false;
    eyes = {};
    if (!_initialized || _instanceLossPending || _frameOpen)
        return false;
    if (!PollEvents())
        return false;
    if (!_sessionRunning)
        return false;
    XrFrameWaitInfo waitInfo{XR_TYPE_FRAME_WAIT_INFO};
    XrResult result = xrWaitFrame(_session, &waitInfo, &_frameState);
    if (XR_FAILED(result))
        return FailXR(result, "xrWaitFrame");
    XrFrameBeginInfo beginInfo{XR_TYPE_FRAME_BEGIN_INFO};
    result = xrBeginFrame(_session, &beginInfo);
    if (XR_FAILED(result))
        return FailXR(result, "xrBeginFrame");
    _frameOpen = true;
    _shouldRender = _requested && _frameState.shouldRender;
    if (!_shouldRender)
        return true;

    XrViewLocateInfo locateInfo{XR_TYPE_VIEW_LOCATE_INFO};
    locateInfo.viewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
    locateInfo.displayTime = _frameState.predictedDisplayTime;
    locateInfo.space = _space;
    XrViewState viewState{XR_TYPE_VIEW_STATE};
    for (XrView& view : _views)
        view = XrView{XR_TYPE_VIEW};
    uint32_t viewCount = 0;
    result = xrLocateViews(_session, &locateInfo, &viewState, kEyeCount, &viewCount, _views.data());
    if (XR_FAILED(result) || viewCount != kEyeCount ||
        (viewState.viewStateFlags & (XR_VIEW_STATE_POSITION_VALID_BIT | XR_VIEW_STATE_ORIENTATION_VALID_BIT)) !=
            (XR_VIEW_STATE_POSITION_VALID_BIT | XR_VIEW_STATE_ORIENTATION_VALID_BIT))
    {
        _shouldRender = false;
        return true;
    }

    if (!_loggedViewOrder)
    {
        LOG_INFO(Graphics, "OpenXR GL: view order positions are x={} (index 0), x={} (index 1)",
                 _views[0].pose.position.x, _views[1].pose.position.x);
        _loggedViewOrder = true;
    }

    _controllerRenderModelPoseValid.fill(false);
    for (size_t hand = 0; hand < _controllerRenderModelSpaces.size(); ++hand)
    {
        if (_controllerRenderModelSpaces[hand] == XR_NULL_HANDLE)
            continue;

        XrSpaceLocation modelLocation{XR_TYPE_SPACE_LOCATION};
        const XrResult locationResult = xrLocateSpace(_controllerRenderModelSpaces[hand], _space,
                                                      _frameState.predictedDisplayTime, &modelLocation);
        constexpr XrSpaceLocationFlags kTrackedPoseFlags = XR_SPACE_LOCATION_POSITION_VALID_BIT |
                                                            XR_SPACE_LOCATION_ORIENTATION_VALID_BIT |
                                                            XR_SPACE_LOCATION_POSITION_TRACKED_BIT |
                                                            XR_SPACE_LOCATION_ORIENTATION_TRACKED_BIT;
        if (XR_SUCCEEDED(locationResult) &&
            (modelLocation.locationFlags & kTrackedPoseFlags) == kTrackedPoseFlags)
        {
            _controllerRenderModelPoses[hand] = modelLocation.pose;
            _controllerRenderModelPoseValid[hand] = true;
        }
    }

    for (uint32_t eye = 0; eye < kEyeCount; ++eye)
    {
        Swapchain& swapchain = _swapchains[eye];
        XrSwapchainImageAcquireInfo acquireInfo{XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
        result = xrAcquireSwapchainImage(swapchain.handle, &acquireInfo, &swapchain.acquiredIndex);
        if (XR_FAILED(result))
        {
            _shouldRender = false;
            break;
        }
        swapchain.acquired = true;
        XrSwapchainImageWaitInfo imageWait{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
        imageWait.timeout = XR_INFINITE_DURATION;
        result = xrWaitSwapchainImage(swapchain.handle, &imageWait);
        if (XR_FAILED(result))
        {
            _shouldRender = false;
            break;
        }

        eyes[eye].pose = _views[eye].pose;
        eyes[eye].fov = _views[eye].fov;
        eyes[eye].framebuffer = swapchain.framebuffers[swapchain.acquiredIndex];
        eyes[eye].width = swapchain.width;
        eyes[eye].height = swapchain.height;
        _projectionViews[eye] = XrCompositionLayerProjectionView{XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW};
        _projectionViews[eye].pose = _views[eye].pose;
        _projectionViews[eye].fov = _views[eye].fov;
        _projectionViews[eye].subImage.swapchain = swapchain.handle;
        _projectionViews[eye].subImage.imageRect.offset = {0, 0};
        _projectionViews[eye].subImage.imageRect.extent = {static_cast<int32_t>(swapchain.width),
                                                            static_cast<int32_t>(swapchain.height)};
        _projectionViews[eye].subImage.imageArrayIndex = 0;
    }
    ReadActions(_frameState.predictedDisplayTime);
    return true;
}

bool OpenXRGL::BeginEye(size_t eye)
{
    if (!_frameOpen || !_shouldRender || eye >= kEyeCount || !_swapchains[eye].acquired)
        return false;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &_previousFramebuffer);
    glGetIntegerv(GL_VIEWPORT, _previousViewport);
    glBindFramebuffer(GL_FRAMEBUFFER, _swapchains[eye].framebuffers[_swapchains[eye].acquiredIndex]);
    glViewport(0, 0, static_cast<GLsizei>(_swapchains[eye].width), static_cast<GLsizei>(_swapchains[eye].height));
    _eyeBound = true;
    return true;
}

void OpenXRGL::SetMonoscopicQuadLayer(const XrPosef& pose, float width, float height)
{
    _monoscopicQuadPose = pose;
    _monoscopicQuadWidth = std::max(0.001f, width);
    _monoscopicQuadHeight = std::max(0.001f, height);
    _monoscopicQuadEnabled = true;
}

void OpenXRGL::EndEye(size_t eye, bool releaseSwapchain)
{
    if (!_frameOpen || eye >= kEyeCount)
        return;
    if (_eyeBound)
    {
        glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(_previousFramebuffer));
        glViewport(_previousViewport[0], _previousViewport[1], _previousViewport[2], _previousViewport[3]);
        _eyeBound = false;
    }
    Swapchain& swapchain = _swapchains[eye];
    if (releaseSwapchain && swapchain.acquired)
    {
        XrSwapchainImageReleaseInfo releaseInfo{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
        if (XR_FAILED(xrReleaseSwapchainImage(swapchain.handle, &releaseInfo)))
            _shouldRender = false;
        swapchain.acquired = false;
        swapchain.acquiredIndex = UINT32_MAX;
    }
}

void OpenXRGL::EndFrame()
{
    if (!_frameOpen)
        return;
    for (size_t eye = 0; eye < kEyeCount; ++eye)
    {
        if (_swapchains[eye].acquired)
            EndEye(eye);
    }

    XrCompositionLayerProjection projection{XR_TYPE_COMPOSITION_LAYER_PROJECTION};
    projection.space = _space;
    projection.viewCount = kEyeCount;
    projection.views = _projectionViews.data();
    XrCompositionLayerQuad monoscopicQuad{XR_TYPE_COMPOSITION_LAYER_QUAD};
    if (_monoscopicQuadEnabled)
    {
        // A mono image has no per-object depth. Submit its swapchain as one
        // finite quad instead of the stereo projection layer, so the runtime
        // applies each eye's view offset to the plane without fabricating
        // disparity between separate world objects.
        monoscopicQuad.space = _space;
        monoscopicQuad.eyeVisibility = XR_EYE_VISIBILITY_BOTH;
        monoscopicQuad.subImage.swapchain = _swapchains[0].handle;
        monoscopicQuad.subImage.imageRect.offset = {0, 0};
        monoscopicQuad.subImage.imageRect.extent = {static_cast<int32_t>(_swapchains[0].width),
                                                    static_cast<int32_t>(_swapchains[0].height)};
        monoscopicQuad.subImage.imageArrayIndex = 0;
        monoscopicQuad.pose = _monoscopicQuadPose;
        monoscopicQuad.size = {_monoscopicQuadWidth, _monoscopicQuadHeight};
    }
    const XrCompositionLayerBaseHeader* monoLayer =
        reinterpret_cast<const XrCompositionLayerBaseHeader*>(&monoscopicQuad);
    const XrCompositionLayerBaseHeader* projectionLayer =
        reinterpret_cast<const XrCompositionLayerBaseHeader*>(&projection);
    const XrCompositionLayerBaseHeader* layers[] = {_monoscopicQuadEnabled ? monoLayer : projectionLayer};
    XrFrameEndInfo endInfo{XR_TYPE_FRAME_END_INFO};
    endInfo.displayTime = _frameState.predictedDisplayTime;
    endInfo.environmentBlendMode = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
    endInfo.layerCount = _shouldRender ? 1u : 0u;
    endInfo.layers = _shouldRender ? layers : nullptr;
    const XrResult result = xrEndFrame(_session, &endInfo);
    _frameOpen = false;
    _shouldRender = false;
    if (XR_FAILED(result))
    {
        SDL_LogError(SDL_LOG_CATEGORY_VIDEO, "OpenXR GL: xrEndFrame failed: %d", result);
        _requested = false;
    }
}

void OpenXRGL::DestroySwapchains()
{
    for (Swapchain& swapchain : _swapchains)
    {
        if (!swapchain.framebuffers.empty())
            glDeleteFramebuffers(static_cast<GLsizei>(swapchain.framebuffers.size()), swapchain.framebuffers.data());
        if (!swapchain.depthBuffers.empty())
            glDeleteRenderbuffers(static_cast<GLsizei>(swapchain.depthBuffers.size()), swapchain.depthBuffers.data());
        swapchain.framebuffers.clear();
        swapchain.depthBuffers.clear();
        swapchain.images.clear();
        if (swapchain.handle != XR_NULL_HANDLE)
        {
            xrDestroySwapchain(swapchain.handle);
            swapchain.handle = XR_NULL_HANDLE;
        }
        swapchain.acquired = false;
        swapchain.acquiredIndex = UINT32_MAX;
    }
}

void OpenXRGL::Destroy()
{
    if (_frameOpen && _session != XR_NULL_HANDLE)
    {
        EndFrame();
    }
    if (_session != XR_NULL_HANDLE && _sessionRunning)
    {
        xrRequestExitSession(_session);
        xrEndSession(_session);
        _sessionRunning = false;
    }
    DestroySwapchains();
    if (_foveationProfile != XR_NULL_HANDLE && _destroyFoveationProfile)
    {
        _destroyFoveationProfile(_foveationProfile);
        _foveationProfile = XR_NULL_HANDLE;
    }
    for (XrSpace& space : _gripSpaces)
    {
        if (space != XR_NULL_HANDLE)
        {
            xrDestroySpace(space);
            space = XR_NULL_HANDLE;
        }
    }
    for (XrSpace& space : _aimSpaces)
    {
        if (space != XR_NULL_HANDLE)
        {
            xrDestroySpace(space);
            space = XR_NULL_HANDLE;
        }
    }
    for (XrSpace& space : _controllerRenderModelSpaces)
    {
        if (space != XR_NULL_HANDLE)
        {
            xrDestroySpace(space);
            space = XR_NULL_HANDLE;
        }
    }
    if (_destroyRenderModel)
    {
        for (XrRenderModelEXT& model : _controllerRenderModels)
        {
            if (model != XR_NULL_HANDLE)
            {
                _destroyRenderModel(model);
                model = XR_NULL_HANDLE;
            }
        }
    }
    if (_space != XR_NULL_HANDLE)
    {
        xrDestroySpace(_space);
        _space = XR_NULL_HANDLE;
    }
    if (_session != XR_NULL_HANDLE)
    {
        xrDestroySession(_session);
        _session = XR_NULL_HANDLE;
    }
    if (_actionSet != XR_NULL_HANDLE)
    {
        xrDestroyActionSet(_actionSet);
        _actionSet = XR_NULL_HANDLE;
    }
    if (_instance != XR_NULL_HANDLE)
    {
        xrDestroyInstance(_instance);
        _instance = XR_NULL_HANDLE;
    }
    _initialized = false;
    _requested = false;
    _frameOpen = false;
    _shouldRender = false;
    _actionsAttached = false;
    _instanceLossPending = false;
    _sessionState = XR_SESSION_STATE_UNKNOWN;
    _inputState = {};
    _controllerModelGlb = {};
    _controllerRenderModelPoses = {};
    _controllerRenderModelPoseValid = {};
    _lastLoggedControllerInput = {};
    _hasLoggedControllerInput = {};
    _frameControllerExtensionEnabled = false;
    _renderModelExtensionEnabled = false;
    _controllerRenderModelsQueried = false;
    _foveationExtensionEnabled = false;
    _eyeTrackedFoveationEnabled = false;
    _fixedFoveationRequested = false;
    _createFoveationProfile = nullptr;
    _destroyFoveationProfile = nullptr;
    _updateSwapchain = nullptr;
    _enumerateInteractionRenderModelIds = nullptr;
    _getRenderModelPoseTopLevelUserPath = nullptr;
    _createRenderModel = nullptr;
    _createRenderModelSpace = nullptr;
    _destroyRenderModel = nullptr;
    _getRenderModelProperties = nullptr;
    _createRenderModelAsset = nullptr;
    _destroyRenderModelAsset = nullptr;
    _getRenderModelAssetData = nullptr;
}

} // namespace Poseidon::GL33
