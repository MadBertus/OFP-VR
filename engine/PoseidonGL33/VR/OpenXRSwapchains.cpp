#include <PoseidonGL33/VR/OpenXRGL.hpp>
#include <Poseidon/Foundation/Framework/Log.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

#include <SDL3/SDL.h>

namespace Poseidon::GL33
{

// OpenXR eye swapchains, per-frame/per-eye synchronization, and projection
// layer submission. Session construction and teardown remain in OpenXRGL.cpp.

bool OpenXRGL::CreateSwapchains()
{
    uint32_t viewCount = 0;
    XrResult result = xrEnumerateViewConfigurationViews(_instance, _system, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO,
                                                        0, &viewCount, nullptr);
    if (XR_FAILED(result) || viewCount != kEyeCount)
        return FailXR(XR_FAILED(result) ? result : XR_ERROR_VIEW_CONFIGURATION_TYPE_UNSUPPORTED,
                      "xrEnumerateViewConfigurationViews(count)");

    std::vector<XrViewConfigurationView> configViews(viewCount,
                                                     XrViewConfigurationView{XR_TYPE_VIEW_CONFIGURATION_VIEW});
    result = xrEnumerateViewConfigurationViews(_instance, _system, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, viewCount,
                                               &viewCount, configViews.data());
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
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, swapchain.images[image], 0);
            glBindRenderbuffer(GL_RENDERBUFFER, swapchain.depthBuffers[image]);
            glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, static_cast<GLsizei>(swapchain.width),
                                  static_cast<GLsizei>(swapchain.height));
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
                const XrResult updateResult =
                    _updateSwapchain(swapchain.handle, reinterpret_cast<const XrSwapchainStateBaseHeaderFB*>(&state));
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
                UpdateCurrentInteractionProfiles();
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
        const XrResult locationResult =
            xrLocateSpace(_controllerRenderModelSpaces[hand], _space, _frameState.predictedDisplayTime, &modelLocation);
        constexpr XrSpaceLocationFlags kTrackedPoseFlags =
            XR_SPACE_LOCATION_POSITION_VALID_BIT | XR_SPACE_LOCATION_ORIENTATION_VALID_BIT |
            XR_SPACE_LOCATION_POSITION_TRACKED_BIT | XR_SPACE_LOCATION_ORIENTATION_TRACKED_BIT;
        if (XR_SUCCEEDED(locationResult) && (modelLocation.locationFlags & kTrackedPoseFlags) == kTrackedPoseFlags)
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

void OpenXRGL::SetProjectionFovScale(float scale)
{
    if (!_frameOpen || !_shouldRender || !std::isfinite(scale))
        return;

    scale = std::clamp(scale, 0.05f, 4.0f);
    for (size_t eye = 0; eye < kEyeCount; ++eye)
    {
        // The game camera works in tangent space. Adjust each asymmetric side
        // independently and submit the same resulting FOV to the compositor.
        const XrFovf& source = _views[eye].fov;
        XrFovf& target = _projectionViews[eye].fov;
        target.angleLeft = std::atan(std::tan(source.angleLeft) * scale);
        target.angleRight = std::atan(std::tan(source.angleRight) * scale);
        target.angleUp = std::atan(std::tan(source.angleUp) * scale);
        target.angleDown = std::atan(std::tan(source.angleDown) * scale);
    }
}

bool OpenXRGL::BeginEye(size_t eye)
{
    if (!_frameOpen || !_shouldRender || eye >= kEyeCount || !_swapchains[eye].acquired)
        return false;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &_previousFramebuffer);
    glGetIntegerv(GL_VIEWPORT, _previousViewport);
    glGetBooleanv(GL_SCISSOR_TEST, &_previousScissorEnabled);
    glGetIntegerv(GL_SCISSOR_BOX, _previousScissorBox);
    glBindFramebuffer(GL_FRAMEBUFFER, _swapchains[eye].framebuffers[_swapchains[eye].acquiredIndex]);
    glViewport(0, 0, static_cast<GLsizei>(_swapchains[eye].width), static_cast<GLsizei>(_swapchains[eye].height));
    // A prior flat UI pass may have left scissoring enabled. Clear the full
    // OpenXR eye image and render its edges without inheriting that rectangle.
    glDisable(GL_SCISSOR_TEST);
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
        glScissor(_previousScissorBox[0], _previousScissorBox[1], _previousScissorBox[2], _previousScissorBox[3]);
        if (_previousScissorEnabled)
            glEnable(GL_SCISSOR_TEST);
        else
            glDisable(GL_SCISSOR_TEST);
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

} // namespace Poseidon::GL33
