#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include <glad/gl.h>
#include <SDL3/SDL.h>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <unknwn.h>
#ifndef XR_USE_PLATFORM_WIN32
#define XR_USE_PLATFORM_WIN32
#endif
#elif defined(__linux__)
#ifndef XR_USE_PLATFORM_XLIB
#define XR_USE_PLATFORM_XLIB
#endif
#ifndef XR_USE_PLATFORM_WAYLAND
#define XR_USE_PLATFORM_WAYLAND
#endif
#include <X11/Xlib.h>
#include <GL/glx.h>
#endif
#ifndef XR_USE_GRAPHICS_API_OPENGL
#define XR_USE_GRAPHICS_API_OPENGL
#endif
#include <openxr/openxr_platform.h>
#include <Poseidon/VR/XRInputSource.hpp>

namespace Poseidon::GL33
{

// One OpenXR eye view and its acquired OpenGL render target. Pose/FOV stay in
// OpenXR coordinates; the world renderer converts the pose to its own basis.
struct OpenXREye
{
    XrPosef pose{};
    XrFovf fov{};
    GLuint framebuffer = 0;
    uint32_t width = 0;
    uint32_t height = 0;
};

struct OpenXRHandState
{
    bool active = false;
    bool gripPoseValid = false;
    bool aimPoseValid = false;
    bool select = false;
    bool menu = false;
    bool primary = false;
    bool secondary = false;
    bool thumbstickClick = false;
    bool gripClick = false;
    bool dpadRight = false;
    float trigger = 0.0f;
    float squeeze = 0.0f;
    float thumbstickX = 0.0f;
    float thumbstickY = 0.0f;
    XrPosef gripPose{};
    XrPosef aimPose{};
};

struct OpenXRInputState
{
    bool active = false;
    std::array<OpenXRHandState, 2> hands{};
};

// Owns the lazy OpenXR instance/session and two color swapchains. All methods
// are called on the SDL/OpenGL render thread while its GL context is current.
class OpenXRGL
{
  public:
    OpenXRGL() = default;
    ~OpenXRGL();
    OpenXRGL(const OpenXRGL&) = delete;
    OpenXRGL& operator=(const OpenXRGL&) = delete;

    // First true request initializes OpenXR and enables VR. Later calls toggle
    // the requested mode. Failure leaves flat rendering selected.
    bool Toggle(SDL_Window* window, SDL_GLContext context);

    // Polls events and opens one XR frame when the session is running. Returns
    // true when xrWaitFrame/xrBeginFrame succeeded; `ShouldRender()` says
    // whether eye views should be drawn for that frame.
    bool BeginFrame(std::array<OpenXREye, 2>& eyes);
    // Keep XR compositor projection FOV aligned with a zoomed render frustum.
    void SetProjectionFovScale(float scale);
    bool SyncActions();
    const OpenXRInputState& GetInputState() const { return _inputState; }
    const std::string& GetActiveInteractionProfile(Poseidon::XRHand hand) const
    {
        return _activeInteractionProfiles[static_cast<size_t>(hand)];
    }
    const std::string& GetSystemName() const { return _systemName; }
    const std::vector<uint8_t>& GetControllerModelGlb(Poseidon::XRHand hand) const
    {
        return _controllerModelGlb[static_cast<size_t>(hand)];
    }
    bool GetControllerRenderModelPose(Poseidon::XRHand hand, XrPosef& pose) const
    {
        const size_t index = static_cast<size_t>(hand);
        if (index >= _controllerRenderModelPoses.size() || !_controllerRenderModelPoseValid[index])
            return false;
        pose = _controllerRenderModelPoses[index];
        return true;
    }
    bool ApplyHaptics(Poseidon::XRHand hand, float amplitude, float durationSeconds);
    bool ShouldRender() const { return _shouldRender; }
    void SetMonoscopicQuadLayer(const XrPosef& pose, float width, float height);
    void ClearMonoscopicQuadLayer() { _monoscopicQuadEnabled = false; }
    bool BeginEye(size_t eye);
    void EndEye(size_t eye, bool releaseSwapchain = true);
    void EndFrame();

    bool IsFrameOpen() const { return _frameOpen; }
    bool IsRequested() const { return _requested; }
    void Shutdown() { Destroy(); }

  private:
    static constexpr uint32_t kEyeCount = 2;

    struct Swapchain
    {
        XrSwapchain handle = XR_NULL_HANDLE;
        uint32_t width = 0;
        uint32_t height = 0;
        std::vector<GLuint> images;
        std::vector<GLuint> framebuffers;
        std::vector<GLuint> depthBuffers;
        uint32_t acquiredIndex = UINT32_MAX;
        bool acquired = false;
    };

    bool Initialize(SDL_Window* window, SDL_GLContext context);
    bool PollEvents();
    bool CreateSwapchains();
    bool CreateActions();
    bool LoadControllerRenderModels();
    bool SuggestBindings(const char* profilePath, const std::vector<std::pair<XrPath, XrAction>>& bindings);
    void ReadActions(XrTime displayTime);
    void DestroySwapchains();
    void Destroy();
    void UpdateCurrentInteractionProfiles();
    bool FailXR(XrResult result, const char* operation);

    XrInstance _instance = XR_NULL_HANDLE;
    XrSystemId _system = XR_NULL_SYSTEM_ID;
    XrSession _session = XR_NULL_HANDLE;
    XrSpace _space = XR_NULL_HANDLE;
    XrActionSet _actionSet = XR_NULL_HANDLE;
    XrAction _selectAction = XR_NULL_HANDLE;
    XrAction _menuAction = XR_NULL_HANDLE;
    XrAction _primaryAction = XR_NULL_HANDLE;
    XrAction _secondaryAction = XR_NULL_HANDLE;
    XrAction _triggerAction = XR_NULL_HANDLE;
    XrAction _squeezeAction = XR_NULL_HANDLE;
    XrAction _gripClickAction = XR_NULL_HANDLE;
    XrAction _thumbstickAction = XR_NULL_HANDLE;
    XrAction _thumbstickClickAction = XR_NULL_HANDLE;
    XrAction _dpadRightAction = XR_NULL_HANDLE;
    XrAction _gripPoseAction = XR_NULL_HANDLE;
    XrAction _aimPoseAction = XR_NULL_HANDLE;
    XrAction _hapticAction = XR_NULL_HANDLE;
    XrPath _handPaths[2] = {XR_NULL_PATH, XR_NULL_PATH};
    XrSpace _gripSpaces[2] = {XR_NULL_HANDLE, XR_NULL_HANDLE};
    XrSpace _aimSpaces[2] = {XR_NULL_HANDLE, XR_NULL_HANDLE};
    std::array<XrRenderModelEXT, 2> _controllerRenderModels{XR_NULL_HANDLE, XR_NULL_HANDLE};
    std::array<XrSpace, 2> _controllerRenderModelSpaces{XR_NULL_HANDLE, XR_NULL_HANDLE};
    std::array<XrPosef, 2> _controllerRenderModelPoses{};
    std::array<bool, 2> _controllerRenderModelPoseValid{};
    OpenXRInputState _inputState{};
    std::array<std::vector<uint8_t>, 2> _controllerModelGlb{};
    std::array<std::string, 2> _activeInteractionProfiles{};
    std::string _systemName;
    XrSessionState _sessionState = XR_SESSION_STATE_UNKNOWN;
    std::array<Swapchain, kEyeCount> _swapchains{};
    bool _monoscopicQuadEnabled = false;
    XrPosef _monoscopicQuadPose{};
    float _monoscopicQuadWidth = 0.0f;
    float _monoscopicQuadHeight = 0.0f;
    std::array<XrView, kEyeCount> _views{};
    std::array<XrCompositionLayerProjectionView, kEyeCount> _projectionViews{};
    XrFrameState _frameState{XR_TYPE_FRAME_STATE};
    bool _initialized = false;
    bool _requested = false;
    bool _sessionRunning = false;
    bool _frameOpen = false;
    bool _shouldRender = false;
    bool _instanceLossPending = false;
    bool _frameControllerExtensionEnabled = false;
    bool _renderModelExtensionEnabled = false;
    bool _controllerRenderModelsQueried = false;
    bool _foveationExtensionEnabled = false;
    bool _eyeTrackedFoveationEnabled = false;
    bool _fixedFoveationRequested = false;
    XrFoveationProfileFB _foveationProfile = XR_NULL_HANDLE;
    PFN_xrCreateFoveationProfileFB _createFoveationProfile = nullptr;
    PFN_xrDestroyFoveationProfileFB _destroyFoveationProfile = nullptr;
    PFN_xrUpdateSwapchainFB _updateSwapchain = nullptr;
    PFN_xrEnumerateInteractionRenderModelIdsEXT _enumerateInteractionRenderModelIds = nullptr;
    PFN_xrGetRenderModelPoseTopLevelUserPathEXT _getRenderModelPoseTopLevelUserPath = nullptr;
    PFN_xrCreateRenderModelEXT _createRenderModel = nullptr;
    PFN_xrCreateRenderModelSpaceEXT _createRenderModelSpace = nullptr;
    PFN_xrDestroyRenderModelEXT _destroyRenderModel = nullptr;
    PFN_xrGetRenderModelPropertiesEXT _getRenderModelProperties = nullptr;
    PFN_xrCreateRenderModelAssetEXT _createRenderModelAsset = nullptr;
    PFN_xrDestroyRenderModelAssetEXT _destroyRenderModelAsset = nullptr;
    PFN_xrGetRenderModelAssetDataEXT _getRenderModelAssetData = nullptr;
    bool _loggedViewOrder = false;
    std::array<OpenXRHandState, 2> _lastLoggedControllerInput{};
    std::array<bool, 2> _hasLoggedControllerInput{};
    bool _actionsAttached = false;
    bool _eyeBound = false;
    GLint _previousFramebuffer = 0;
    GLint _previousViewport[4] = {0, 0, 0, 0};
    GLboolean _previousScissorEnabled = GL_FALSE;
    GLint _previousScissorBox[4] = {0, 0, 0, 0};
};

} // namespace Poseidon::GL33
