#include <PoseidonGL33/VR/OpenXRGL.hpp>
#include <PoseidonGL33/VR/OpenXRResultNames.hpp>
#include <Poseidon/Foundation/Framework/Log.hpp>
#include <Poseidon/Core/Config/UserConfig.hpp>

#include <algorithm>
#include <cstdio>
#include <cstring>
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
bool HasExtension(const std::vector<XrExtensionProperties>& extensions, const char* name)
{
    return std::any_of(extensions.begin(), extensions.end(), [name](const XrExtensionProperties& extension)
                       { return std::strcmp(extension.extensionName, name) == 0; });
}

uint32_t ExtensionVersion(const std::vector<XrExtensionProperties>& extensions, const char* name)
{
    const auto found = std::find_if(extensions.begin(), extensions.end(), [name](const XrExtensionProperties& extension)
                                    { return std::strcmp(extension.extensionName, name) == 0; });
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
        std::snprintf(resultName, sizeof(resultName), "%s (%d)", Detail::OpenXRResultName(result),
                      static_cast<int>(result));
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
#if !defined(_WIN32) && !defined(__linux__)
    (void)window;
    (void)context;
    LOG_ERROR(Graphics, "OpenXR GL: no native OpenGL graphics binding is available on this platform");
    SDL_LogWarn(SDL_LOG_CATEGORY_VIDEO, "OpenXR GL: no native OpenGL graphics binding is available on this platform");
    return false;
#else
    if (!window || !context || SDL_GL_GetCurrentContext() != context || SDL_GL_GetCurrentWindow() != window)
    {
        LOG_ERROR(Graphics, "OpenXR GL: SDL OpenGL context is not current on the render thread");
        SDL_LogError(SDL_LOG_CATEGORY_VIDEO, "OpenXR GL: SDL OpenGL context must be current on the render thread");
        return false;
    }

    uint32_t extensionCount = 0;
    XrResult result = xrEnumerateInstanceExtensionProperties(nullptr, 0, &extensionCount, nullptr);
    if (XR_FAILED(result))
        return FailXR(result, "xrEnumerateInstanceExtensionProperties(count)");

    std::vector<XrExtensionProperties> extensions(extensionCount, XrExtensionProperties{XR_TYPE_EXTENSION_PROPERTIES});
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
    _foveationExtensionEnabled =
        HasExtension(extensions, kFoveationExtension) && HasExtension(extensions, kFoveationConfigExtension) &&
        HasExtension(extensions, kSwapchainUpdateExtension) && HasGlExtension("GL_QCOM_texture_foveated");
    const bool eyeTrackedFoveationExtension =
        _foveationExtensionEnabled && HasExtension(extensions, kEyeTrackedFoveationExtension);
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
        LOG_INFO(Graphics,
                 "OpenXR GL: runtime controller render-model extensions are available (render model v{}, interaction "
                 "model v{}, uuid v{}{})",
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
        LOG_WARN(
            Graphics,
            "OpenXR GL: Steam Frame controller interaction extension is unavailable; using compatibility profiles");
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
        LOG_INFO(
            Graphics,
            "OpenXR GL: runtime foveation unavailable (requires FB foveation extensions and GL_QCOM_texture_foveated)");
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
        LOG_WARN(Graphics,
                 "OpenXR GL: xrCreateInstance with controller models at OpenXR 1.1 failed ({}); retrying at 1.0",
                 Detail::OpenXRResultName(result));
        instanceInfo.applicationInfo.apiVersion = kOpenXR10;
        _instance = XR_NULL_HANDLE;
        result = createInstance();
    }
    if (XR_FAILED(result) && _renderModelExtensionEnabled)
    {
        LOG_WARN(Graphics,
                 "OpenXR GL: controller-model extensions were rejected at OpenXR 1.0 too ({}); retrying without "
                 "runtime controller models",
                 Detail::OpenXRResultName(result));
        enabledExtensions.erase(
            std::remove_if(enabledExtensions.begin(), enabledExtensions.end(),
                           [](const char* name)
                           {
                               return std::strcmp(name, XR_EXT_RENDER_MODEL_EXTENSION_NAME) == 0 ||
                                      std::strcmp(name, XR_EXT_INTERACTION_RENDER_MODEL_EXTENSION_NAME) == 0 ||
                                      std::strcmp(name, XR_EXT_UUID_EXTENSION_NAME) == 0;
                           }),
            enabledExtensions.end());
        _renderModelExtensionEnabled = false;
        _instance = XR_NULL_HANDLE;
        instanceInfo.applicationInfo.apiVersion = kOpenXR10;
        result = createInstance();
    }
    if (XR_FAILED(result) && _foveationExtensionEnabled)
    {
        LOG_WARN(Graphics, "OpenXR GL: xrCreateInstance rejected foveation extensions ({}); retrying without foveation",
                 Detail::OpenXRResultName(result));
        enabledExtensions.erase(
            std::remove_if(enabledExtensions.begin(), enabledExtensions.end(),
                           [](const char* name)
                           {
                               return std::strcmp(name, XR_FB_FOVEATION_EXTENSION_NAME) == 0 ||
                                      std::strcmp(name, XR_FB_FOVEATION_CONFIGURATION_EXTENSION_NAME) == 0 ||
                                      std::strcmp(name, XR_FB_SWAPCHAIN_UPDATE_STATE_EXTENSION_NAME) == 0 ||
                                      std::strcmp(name, XR_META_FOVEATION_EYE_TRACKED_EXTENSION_NAME) == 0;
                           }),
            enabledExtensions.end());
        _foveationExtensionEnabled = false;
        _eyeTrackedFoveationEnabled = false;
        _instance = XR_NULL_HANDLE;
        result = createInstance();
    }
    if (XR_FAILED(result) && _frameControllerExtensionEnabled)
    {
        LOG_WARN(Graphics,
                 "OpenXR GL: xrCreateInstance rejected the Steam Frame interaction extension ({}); retrying without it",
                 Detail::OpenXRResultName(result));
        enabledExtensions.erase(
            std::remove(enabledExtensions.begin(), enabledExtensions.end(), kFrameControllerExtension),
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
        const bool functionsLoaded = loadFunction("xrEnumerateInteractionRenderModelIdsEXT", enumerateIds) &&
                                     loadFunction("xrGetRenderModelPoseTopLevelUserPathEXT", getTopLevelPath) &&
                                     loadFunction("xrCreateRenderModelEXT", createModel) &&
                                     loadFunction("xrDestroyRenderModelEXT", destroyModel) &&
                                     loadFunction("xrGetRenderModelPropertiesEXT", getProperties) &&
                                     loadFunction("xrCreateRenderModelAssetEXT", createAsset) &&
                                     loadFunction("xrDestroyRenderModelAssetEXT", destroyAsset) &&
                                     loadFunction("xrGetRenderModelAssetDataEXT", getAssetData);
        if (functionsLoaded)
        {
            _enumerateInteractionRenderModelIds =
                reinterpret_cast<PFN_xrEnumerateInteractionRenderModelIdsEXT>(enumerateIds);
            _getRenderModelPoseTopLevelUserPath =
                reinterpret_cast<PFN_xrGetRenderModelPoseTopLevelUserPathEXT>(getTopLevelPath);
            _createRenderModel = reinterpret_cast<PFN_xrCreateRenderModelEXT>(createModel);
            if (loadFunction("xrCreateRenderModelSpaceEXT", createModelSpace))
                _createRenderModelSpace = reinterpret_cast<PFN_xrCreateRenderModelSpaceEXT>(createModelSpace);
            else
                LOG_WARN(Graphics, "OpenXR GL: runtime model-space pose entry point is unavailable; controller assets "
                                   "will use grip poses");
            _destroyRenderModel = reinterpret_cast<PFN_xrDestroyRenderModelEXT>(destroyModel);
            _getRenderModelProperties = reinterpret_cast<PFN_xrGetRenderModelPropertiesEXT>(getProperties);
            _createRenderModelAsset = reinterpret_cast<PFN_xrCreateRenderModelAssetEXT>(createAsset);
            _destroyRenderModelAsset = reinterpret_cast<PFN_xrDestroyRenderModelAssetEXT>(destroyAsset);
            _getRenderModelAssetData = reinterpret_cast<PFN_xrGetRenderModelAssetDataEXT>(getAssetData);
        }
        else
        {
            _renderModelExtensionEnabled = false;
            LOG_WARN(Graphics,
                     "OpenXR GL: render-model entry points are incomplete; using pose-based controller visuals");
        }
    }

    XrSystemGetInfo systemInfo{XR_TYPE_SYSTEM_GET_INFO};
    systemInfo.formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
    result = xrGetSystem(_instance, &systemInfo, &_system);
    if (XR_FAILED(result))
        return FailXR(result, "xrGetSystem(HMD)");

    XrSystemFoveationEyeTrackedPropertiesMETA eyeTrackedProperties{
        XR_TYPE_SYSTEM_FOVEATION_EYE_TRACKED_PROPERTIES_META};
    XrSystemProperties systemProperties{XR_TYPE_SYSTEM_PROPERTIES};
    if (eyeTrackedFoveationExtension)
        systemProperties.next = &eyeTrackedProperties;
    if (XR_SUCCEEDED(xrGetSystemProperties(_instance, _system, &systemProperties)))
    {
        _systemName = systemProperties.systemName;
        LOG_INFO(Graphics, "OpenXR GL: active system is '{}'", _systemName);
        if (eyeTrackedFoveationExtension && eyeTrackedProperties.supportsFoveationEyeTracked)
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
    const XrVersion currentGlVersion =
        XR_MAKE_VERSION(static_cast<uint64_t>(glMajor), static_cast<uint64_t>(glMinor), 0);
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
                     "OpenXR GL: current OpenGL %d.%d is outside runtime-supported version range %u.%u-%u.%u", glMajor,
                     glMinor, minMajor, minMinor, maxMajor, maxMinor);
        Destroy();
        return false;
    }

    XrSessionCreateInfo sessionInfo{XR_TYPE_SESSION_CREATE_INFO};
    sessionInfo.systemId = _system;
#if defined(_WIN32)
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
    sessionInfo.next = &graphicsBinding;
    result = xrCreateSession(_instance, &sessionInfo, &_session);
    if (XR_FAILED(result))
        return FailXR(result, "xrCreateSession(WGL binding)");
#elif defined(__linux__)
    const char* videoDriver = SDL_GetCurrentVideoDriver();
    if (videoDriver && std::strcmp(videoDriver, "wayland") == 0)
    {
        const SDL_PropertiesID windowProperties = SDL_GetWindowProperties(window);
        auto* display = reinterpret_cast<struct wl_display*>(
            SDL_GetPointerProperty(windowProperties, SDL_PROP_WINDOW_WAYLAND_DISPLAY_POINTER, nullptr));
        if (!display)
        {
            SDL_LogError(SDL_LOG_CATEGORY_VIDEO, "OpenXR GL: SDL Wayland window did not expose its wl_display");
            Destroy();
            return false;
        }

        XrGraphicsBindingOpenGLWaylandKHR graphicsBinding{XR_TYPE_GRAPHICS_BINDING_OPENGL_WAYLAND_KHR};
        graphicsBinding.display = display;
        sessionInfo.next = &graphicsBinding;
        result = xrCreateSession(_instance, &sessionInfo, &_session);
        if (XR_FAILED(result))
            return FailXR(result, "xrCreateSession(Wayland binding)");
    }
    else
    {
        Display* glDisplay = glXGetCurrentDisplay();
        GLXDrawable glDrawable = glXGetCurrentDrawable();
        GLXContext glContext = glXGetCurrentContext();
        int fbConfigId = 0;
        if (!glDisplay || !glDrawable || !glContext ||
            glXQueryContext(glDisplay, glContext, GLX_FBCONFIG_ID, &fbConfigId) != Success)
        {
            SDL_LogError(SDL_LOG_CATEGORY_VIDEO, "OpenXR GL: SDL's current context has no matching GLX display/config");
            Destroy();
            return false;
        }

        const int configAttributes[] = {GLX_FBCONFIG_ID, fbConfigId, None};
        int configCount = 0;
        GLXFBConfig* configs = glXChooseFBConfig(glDisplay, DefaultScreen(glDisplay), configAttributes, &configCount);
        if (!configs || configCount == 0)
        {
            if (configs)
                XFree(configs);
            SDL_LogError(SDL_LOG_CATEGORY_VIDEO, "OpenXR GL: could not resolve the current GLX framebuffer config");
            Destroy();
            return false;
        }

        int visualId = 0;
        const int visualResult = glXGetFBConfigAttrib(glDisplay, configs[0], GLX_VISUAL_ID, &visualId);
        if (visualResult != Success || visualId == 0)
        {
            XFree(configs);
            SDL_LogError(SDL_LOG_CATEGORY_VIDEO, "OpenXR GL: current GLX framebuffer config has no X visual");
            Destroy();
            return false;
        }

        XrGraphicsBindingOpenGLXlibKHR graphicsBinding{XR_TYPE_GRAPHICS_BINDING_OPENGL_XLIB_KHR};
        graphicsBinding.xDisplay = glDisplay;
        graphicsBinding.visualid = static_cast<uint32_t>(visualId);
        graphicsBinding.glxFBConfig = configs[0];
        graphicsBinding.glxDrawable = glDrawable;
        graphicsBinding.glxContext = glContext;
        XFree(configs);
        sessionInfo.next = &graphicsBinding;
        result = xrCreateSession(_instance, &sessionInfo, &_session);
        if (XR_FAILED(result))
            return FailXR(result, "xrCreateSession(GLX binding)");
    }
#endif

    uint32_t referenceSpaceCount = 0;
    bool localSpaceSupported = false;
    bool localFloorSpaceSupported = false;
    bool stageSpaceSupported = false;
    result = xrEnumerateReferenceSpaces(_session, 0, &referenceSpaceCount, nullptr);
    if (XR_SUCCEEDED(result) && referenceSpaceCount > 0)
    {
        std::vector<XrReferenceSpaceType> referenceSpaces(referenceSpaceCount);
        result =
            xrEnumerateReferenceSpaces(_session, referenceSpaceCount, &referenceSpaceCount, referenceSpaces.data());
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
             "OpenXR GL: runtime reference spaces local={} localFloor={} stage={} (using LOCAL; game camera is "
             "anchored at virtual eye height)",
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
    _activeInteractionProfiles = {};
    _systemName.clear();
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
