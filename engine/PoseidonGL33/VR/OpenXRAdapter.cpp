#include <PoseidonGL33/EngineGL33.hpp>
#include <PoseidonGL33/TextureGL33.hpp>
#include <PoseidonGL33/VR/OpenXRAdapterMath.hpp>
#include <PoseidonGL33/VR/OpenXRAdapterSettings.hpp>

#include <Poseidon/Core/Config/UserConfig.hpp>
#include <Poseidon/Graphics/Core/GLClear.hpp>
#include <Poseidon/Graphics/Core/GLPipelineState.hpp>
#include <Poseidon/Graphics/Shared/PNGWriter.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <vector>

// Bridges OpenXR frame poses to the engine's stereo render targets, overlays,
// eye capture, and optional desktop mirror.
using OpenXRAdapterMath::AverageOrientation;
using OpenXRAdapterMath::Inverse;
using OpenXRAdapterMath::Multiply;
using OpenXRAdapterMath::PositiveTangent;
using OpenXRAdapterMath::Rotate;
using OpenXRAdapterMath::ToCWR;
using OpenXRAdapterSettings::HudPlaneDistance;
using OpenXRAdapterSettings::kHudPlaneReferenceDistance;

namespace
{
Matrix4 OrientationFromOpenXR(const XrQuaternionf& q)
{
    Vector3 forward = ToCWR(Rotate(q, Vector3(0, 0, -1)));
    Vector3 up = ToCWR(Rotate(q, Vector3(0, 1, 0)));
    Matrix4 result(MIdentity);
    result.SetDirectionAndUp(forward, up);
    return result;
}

bool CaptureEyeImage(const Poseidon::GL33::OpenXREye& eye, const char* path, int captureMode)
{
    const int width = static_cast<int>(eye.width);
    const int height = static_cast<int>(eye.height);
    if (!eye.framebuffer || width <= 0 || height <= 0)
        return false;

    GLint previousReadFramebuffer = 0;
    GLint previousReadBuffer = GL_BACK;
    GLint previousPackAlignment = 4;
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &previousReadFramebuffer);
    glGetIntegerv(GL_READ_BUFFER, &previousReadBuffer);
    glGetIntegerv(GL_PACK_ALIGNMENT, &previousPackAlignment);

    std::vector<uint8_t> pixels(static_cast<size_t>(width) * static_cast<size_t>(height) * 4);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, eye.framebuffer);
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());

    glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(previousReadFramebuffer));
    glReadBuffer(static_cast<GLenum>(previousReadBuffer));
    glPixelStorei(GL_PACK_ALIGNMENT, previousPackAlignment);

    // OpenGL readback starts at the lower-left; PNG rows start at the top.
    std::vector<uint8_t> topDown(pixels.size());
    const size_t rowBytes = static_cast<size_t>(width) * 4;
    for (int y = 0; y < height; ++y)
        std::copy_n(pixels.data() + static_cast<size_t>(height - 1 - y) * rowBytes, rowBytes,
                    topDown.data() + static_cast<size_t>(y) * rowBytes);
    if (captureMode == 2)
    {
        // Opaque debug captures intentionally omit alpha so image viewers show
        // the eye render against its actual RGB pixels instead of compositing
        // transparent areas over a desktop background.
        std::vector<uint8_t> rgb(static_cast<size_t>(width) * static_cast<size_t>(height) * 3);
        for (size_t pixel = 0, out = 0; pixel < topDown.size(); pixel += 4, out += 3)
        {
            rgb[out + 0] = topDown[pixel + 0];
            rgb[out + 1] = topDown[pixel + 1];
            rgb[out + 2] = topDown[pixel + 2];
        }
        return Poseidon::PNGWriter::WritePNG(path, width, height, 3, rgb.data());
    }
    return Poseidon::PNGWriter::WritePNG(path, width, height, 4, topDown.data());
}
} // namespace
bool EngineGL33::ToggleStereoMode()
{
    if (!_sdlWindow || !_glContext)
        return false;
    _xrOriginPoseValid = false;
    if (!_openXR.Toggle(_sdlWindow, static_cast<SDL_GLContext>(_glContext)))
        return false;
    _xrDesktopMirrorBlackened = false;
    _xrEyeCaptureMode = std::clamp(USER_CONFIG.vrDebugScreenshotMode, 0, 2);
    _xrEyeCapturePending = _openXR.IsRequested() && _xrEyeCaptureMode != 0;
    _xrEyeCaptureMask = 0;
    if (_xrEyeCapturePending)
    {
        ++_xrEyeCaptureSerial;
    }
    return true;
}

bool EngineGL33::QueueStereoEyeScreenshotCapture()
{
    if (!_openXR.IsRequested())
        return false;

    _xrEyeCaptureMode = std::clamp(USER_CONFIG.vrDebugScreenshotMode, 0, 2);
    if (_xrEyeCaptureMode == 0)
    {
        _xrEyeCapturePending = false;
        _xrEyeCaptureMask = 0;
        return false;
    }
    _xrEyeCapturePending = true;
    _xrEyeCaptureMask = 0;
    ++_xrEyeCaptureSerial;
    return true;
}

bool EngineGL33::BeginStereoFrame(std::array<Poseidon::StereoEyeView, 2>& views)
{
    _xrStereoFrameStatsPending = false;
    _xrStereoTextFrameOpen = false;
    if (!_openXR.BeginFrame(_xrEyes))
        return false;
    if (!_openXR.ShouldRender())
    {
        _openXR.EndFrame();
        return false;
    }
    if (!_xrOriginPoseValid)
    {
        _xrOriginPose = _xrEyes[0].pose;
        _xrOriginPose.orientation = AverageOrientation(_xrEyes[0].pose.orientation, _xrEyes[1].pose.orientation);
        // Anchor the game camera at the midpoint between the physical eye
        // views, then keep each eye's full ±IPD offset around that center.
        _xrOriginPose.position.x = (_xrEyes[0].pose.position.x + _xrEyes[1].pose.position.x) * 0.5f;
        _xrOriginPose.position.y = (_xrEyes[0].pose.position.y + _xrEyes[1].pose.position.y) * 0.5f;
        _xrOriginPose.position.z = (_xrEyes[0].pose.position.z + _xrEyes[1].pose.position.z) * 0.5f;
        _xrOriginPoseValid = true;
    }

    const XrQuaternionf originInverse = Inverse(_xrOriginPose.orientation);
    const XrQuaternionf centerOrientation =
        AverageOrientation(_xrEyes[0].pose.orientation, _xrEyes[1].pose.orientation);
    const XrQuaternionf hudHeadInverse = Inverse(centerOrientation);
    const XrVector3f hudHeadPosition{(_xrEyes[0].pose.position.x + _xrEyes[1].pose.position.x) * 0.5f,
                                     (_xrEyes[0].pose.position.y + _xrEyes[1].pose.position.y) * 0.5f,
                                     (_xrEyes[0].pose.position.z + _xrEyes[1].pose.position.z) * 0.5f};
    const float hudDistance = HudPlaneDistance();
    XrFovf monoscopicRenderFov{(_xrEyes[0].fov.angleLeft + _xrEyes[1].fov.angleLeft) * 0.5f,
                               (_xrEyes[0].fov.angleRight + _xrEyes[1].fov.angleRight) * 0.5f,
                               (_xrEyes[0].fov.angleUp + _xrEyes[1].fov.angleUp) * 0.5f,
                               (_xrEyes[0].fov.angleDown + _xrEyes[1].fov.angleDown) * 0.5f};
    if (USER_CONFIG.vrMonoscopic)
    {
        // A monoscopic camera has no scene depth to reproject, so submit its
        // centered image as a finite world-space quad. OpenXR's compositor
        // then projects that one plane separately from each physical eye,
        // providing the correct binocular offset without inventing scene depth.
        // Build the quad from the union of both eye frusta at the HUD distance:
        // asymmetric FOVs and eye separation must not crop either eye's image.
        float minX = 0.0f;
        float maxX = 0.0f;
        float minY = 0.0f;
        float maxY = 0.0f;
        bool haveBounds = false;
        for (const auto& eye : _xrEyes)
        {
            const Vector3 eyeDelta(eye.pose.position.x - hudHeadPosition.x, eye.pose.position.y - hudHeadPosition.y,
                                   eye.pose.position.z - hudHeadPosition.z);
            const Vector3 eyeLocal = Rotate(hudHeadInverse, eyeDelta);
            const float eyeLeft = PositiveTangent(eye.fov.angleLeft);
            const float eyeRight = PositiveTangent(eye.fov.angleRight);
            const float eyeUp = PositiveTangent(eye.fov.angleUp);
            const float eyeDown = PositiveTangent(eye.fov.angleDown);
            const float eyeMinX = eyeLocal.X() - hudDistance * eyeLeft;
            const float eyeMaxX = eyeLocal.X() + hudDistance * eyeRight;
            const float eyeMinY = eyeLocal.Y() - hudDistance * eyeDown;
            const float eyeMaxY = eyeLocal.Y() + hudDistance * eyeUp;
            if (!haveBounds)
            {
                minX = eyeMinX;
                maxX = eyeMaxX;
                minY = eyeMinY;
                maxY = eyeMaxY;
                haveBounds = true;
            }
            else
            {
                minX = std::min(minX, eyeMinX);
                maxX = std::max(maxX, eyeMaxX);
                minY = std::min(minY, eyeMinY);
                maxY = std::max(maxY, eyeMaxY);
            }
        }

        // This 1% edge guard avoids a sampling seam at the union frustum edge.
        // It expands only the submitted plane, not either eye's world frustum.
        constexpr float kQuadEdgeGuard = 1.01f;
        const float quadCenterX = (minX + maxX) * 0.5f;
        const float quadCenterY = (minY + maxY) * 0.5f;
        const float halfWidth = (maxX - minX) * 0.5f * kQuadEdgeGuard;
        const float halfHeight = (maxY - minY) * 0.5f * kQuadEdgeGuard;
        minX = quadCenterX - halfWidth;
        maxX = quadCenterX + halfWidth;
        minY = quadCenterY - halfHeight;
        maxY = quadCenterY + halfHeight;
        monoscopicRenderFov.angleLeft = -std::atan(std::max(0.001f, -minX / hudDistance));
        monoscopicRenderFov.angleRight = std::atan(std::max(0.001f, maxX / hudDistance));
        monoscopicRenderFov.angleDown = -std::atan(std::max(0.001f, -minY / hudDistance));
        monoscopicRenderFov.angleUp = std::atan(std::max(0.001f, maxY / hudDistance));
        const float quadWidth = std::max(0.1f, maxX - minX);
        const float quadHeight = std::max(0.1f, maxY - minY);
        const Vector3 quadOffset = Rotate(centerOrientation, Vector3(quadCenterX, quadCenterY, -hudDistance));
        XrPosef monoQuadPose{};
        monoQuadPose.orientation = centerOrientation;
        monoQuadPose.position = {hudHeadPosition.x + quadOffset.X(), hudHeadPosition.y + quadOffset.Y(),
                                 hudHeadPosition.z + quadOffset.Z()};
        _openXR.SetMonoscopicQuadLayer(monoQuadPose, quadWidth, quadHeight);
    }
    else
    {
        _openXR.ClearMonoscopicQuadLayer();
    }
    for (size_t eye = 0; eye < views.size(); ++eye)
    {
        const auto& xr = _xrEyes[eye];
        XrPosef renderPose = xr.pose;
        XrFovf renderFov = xr.fov;
        if (USER_CONFIG.vrMonoscopic)
        {
            renderPose.orientation = centerOrientation;
            renderPose.position = hudHeadPosition;
            renderFov = monoscopicRenderFov;
        }
        // Express the tracked orientation delta in the activation camera's
        // local basis so the game camera can compose it as base * relative.
        const XrQuaternionf deltaRotation = Multiply(originInverse, renderPose.orientation);
        Matrix4 relative = OrientationFromOpenXR(deltaRotation);
        const Vector3 stageDelta(renderPose.position.x - _xrOriginPose.position.x,
                                 renderPose.position.y - _xrOriginPose.position.y,
                                 renderPose.position.z - _xrOriginPose.position.z);
        const Vector3 cameraLocalDelta = ToCWR(Rotate(originInverse, stageDelta));
        relative.SetPosition(cameraLocalDelta);

        auto& view = views[eye];
        view.pose = relative;
        view.left = PositiveTangent(renderFov.angleLeft);
        view.right = PositiveTangent(renderFov.angleRight);
        view.up = PositiveTangent(renderFov.angleUp);
        view.down = PositiveTangent(renderFov.angleDown);
        view.width = static_cast<int>(xr.width);
        view.height = static_cast<int>(xr.height);

        // Render the screen-sized legacy HUD on the configured head-locked plane.
        // Preserve the physical screen size from the previous 2 m placement,
        // so the menu occupies one quarter of its old angular width and height.
        const Vector3 eyeDelta(renderPose.position.x - hudHeadPosition.x, renderPose.position.y - hudHeadPosition.y,
                               renderPose.position.z - hudHeadPosition.z);
        const Vector3 eyeLocal = ToCWR(Rotate(hudHeadInverse, eyeDelta));
        const XrFovf& hudFov = USER_CONFIG.vrMonoscopic ? renderFov : xr.fov;
        const float left = PositiveTangent(hudFov.angleLeft);
        const float right = PositiveTangent(hudFov.angleRight);
        const float up = PositiveTangent(hudFov.angleUp);
        const float down = PositiveTangent(hudFov.angleDown);
        const float horizontalSum = std::max(0.001f, left + right);
        const float verticalSum = std::max(0.001f, up + down);
        const float leftHorizontalSum =
            PositiveTangent(_xrEyes[0].fov.angleLeft) + PositiveTangent(_xrEyes[0].fov.angleRight);
        const float rightHorizontalSum =
            PositiveTangent(_xrEyes[1].fov.angleLeft) + PositiveTangent(_xrEyes[1].fov.angleRight);
        const float leftVerticalSum =
            PositiveTangent(_xrEyes[0].fov.angleUp) + PositiveTangent(_xrEyes[0].fov.angleDown);
        const float rightVerticalSum =
            PositiveTangent(_xrEyes[1].fov.angleUp) + PositiveTangent(_xrEyes[1].fov.angleDown);
        const float centeredHorizontalSum = USER_CONFIG.vrMonoscopic
                                                ? horizontalSum
                                                : std::max(0.001f, (leftHorizontalSum + rightHorizontalSum) * 0.5f);
        const float centeredVerticalSum =
            USER_CONFIG.vrMonoscopic ? verticalSum : std::max(0.001f, (leftVerticalSum + rightVerticalSum) * 0.5f);
        const float planeScale = kHudPlaneReferenceDistance / hudDistance;
        _xrHudProjectionScale[eye][0] = planeScale * centeredHorizontalSum / horizontalSum;
        _xrHudProjectionScale[eye][1] = planeScale * centeredVerticalSum / verticalSum;
        _xrHudProjectionOffset[eye][0] =
            (left - right) / horizontalSum - eyeLocal.X() * 2.0f / (hudDistance * horizontalSum);
        _xrHudProjectionOffset[eye][1] = (down - up) / verticalSum - eyeLocal.Y() * 2.0f / (hudDistance * verticalSum);
    }
    return true;
}

void EngineGL33::SetStereoProjectionScale(float scale)
{
    _openXR.SetProjectionFovScale(scale);
}

bool EngineGL33::BeginStereoEye(size_t eye)
{
    if (eye >= _xrEyes.size())
        return false;

    // Each eye gets its own camera transform and off-center projection. The
    // previous eye may have finished while the GL backend still considered a
    // 3D pass active; in that state BeginPass() only changes the pass label
    // and deliberately keeps the existing frame constants. Force the next
    // world draw to bootstrap a fresh frame from the camera that World sets
    // for this eye. This is especially important for the shader terrain pass,
    // which can be the first 3D draw after per-eye setup.
    BeginScreenPass();
    InvalidatePipelineCache();
    _worldViewportActive = false;

    // Resize and bind the engine's offscreen target before OpenXR snapshots
    // the current GL framebuffer in BeginEye(). Otherwise that snapshot can
    // retain the desktop-sized FBO name that ApplyPendingRenderScale deletes.
    _xrEyeFramebuffer = _xrEyes[eye].framebuffer;
    _xrCurrentStereoEye = static_cast<int>(eye);
    _xrHeadLockedOverlay = false;
    _xrEyeWidth = static_cast<int>(_xrEyes[eye].width);
    _xrEyeHeight = static_cast<int>(_xrEyes[eye].height);
    _xrPreviousWidth = _w;
    _xrPreviousHeight = _h;
    _w = _xrEyeWidth;
    _h = _xrEyeHeight;
    ApplyPendingRenderScale();
    UploadVSScreenConstants();
    BindFrameRenderTarget();
    if (!_openXR.BeginEye(eye))
    {
        _xrEyeFramebuffer = 0;
        _xrCurrentStereoEye = -1;
        _xrEyeWidth = _xrEyeHeight = 0;
        _xrHeadLockedOverlay = false;
        _w = _xrPreviousWidth;
        _h = _xrPreviousHeight;
        ApplyPendingRenderScale();
        UploadVSScreenConstants();
        BindFrameRenderTarget();
        return false;
    }

    if (USER_CONFIG.vrMonoscopic && eye == 1)
    {
        // Mono mode is one centered render presented to both eyes. Copy the
        // completed left image while both OpenXR swapchain images are still
        // acquired, avoiding a second world/UI pass with divergent state.
        GLint previousReadFramebuffer = 0;
        GLint previousDrawFramebuffer = 0;
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &previousReadFramebuffer);
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &previousDrawFramebuffer);
        const GLboolean scissorWasEnabled = glIsEnabled(GL_SCISSOR_TEST);
        glDisable(GL_SCISSOR_TEST);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, _xrEyes[0].framebuffer);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, _xrEyes[1].framebuffer);
        glBlitFramebuffer(0, 0, static_cast<GLint>(_xrEyes[0].width), static_cast<GLint>(_xrEyes[0].height), 0, 0,
                          static_cast<GLint>(_xrEyes[1].width), static_cast<GLint>(_xrEyes[1].height),
                          GL_COLOR_BUFFER_BIT, GL_LINEAR);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(previousReadFramebuffer));
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, static_cast<GLuint>(previousDrawFramebuffer));
        if (scissorWasEnabled)
            glEnable(GL_SCISSOR_TEST);
    }
    return true;
}

void EngineGL33::EndStereoEye(size_t eye)
{
    if (eye >= _xrEyes.size() || !_openXR.IsFrameOpen())
        return;

    // Complete gamma/debug overlays while this eye's image is still acquired.
    BackToFront();
    if (_xrEyeCapturePending)
    {
        std::error_code directoryError;
        std::filesystem::create_directories("logs", directoryError);
        char path[128]{};
        std::snprintf(path, sizeof(path), "logs/vr-eye-pair-%04u-%s.png", _xrEyeCaptureSerial,
                      eye == 0 ? "left" : "right");
        const bool captured = !directoryError && CaptureEyeImage(_xrEyes[eye], path, _xrEyeCaptureMode);
        if (captured)
        {
            _xrEyeCaptureMask |= static_cast<uint8_t>(1u << eye);
        }
        if (_xrEyeCaptureMask == 0x3)
        {
            _xrEyeCapturePending = false;
            _xrEyeCaptureMode = 0;
        }
    }
    // Keep a configurable desktop mirror while VR is active. This copy is a
    // convenience preview only; the OpenXR projection layer uses its own eye
    // poses, FOVs, and full-resolution swapchains.
    const int mirrorSelection = std::clamp(USER_CONFIG.vrMirrorEye, 0, 2);
    const bool mirrorBothEyes = mirrorSelection == 2;
    const size_t mirrorEye = mirrorSelection == 0 ? 0u : 1u;
    // Both eye images are complete only after the right-eye pass. Keep the
    // left swapchain image acquired until then so it can be copied safely.
    const bool mirrorPassComplete = mirrorBothEyes ? eye == 1 : eye == mirrorEye;
    if (USER_CONFIG.vrMirrorEnabled && mirrorPassComplete && _sdlWindow &&
        _xrEyes[mirrorEye].framebuffer != 0 && (!mirrorBothEyes || _xrEyes[0].framebuffer != 0))
    {
        int mirrorWidth = _xrPreviousWidth;
        int mirrorHeight = _xrPreviousHeight;
        SDL_GetWindowSizeInPixels(_sdlWindow, &mirrorWidth, &mirrorHeight);
        const int leftWidth = static_cast<int>(_xrEyes[0].width);
        const int leftHeight = static_cast<int>(_xrEyes[0].height);
        const int rightWidth = static_cast<int>(_xrEyes[1].width);
        const int rightHeight = static_cast<int>(_xrEyes[1].height);
        const int eyeWidth = static_cast<int>(_xrEyes[mirrorEye].width);
        const int eyeHeight = static_cast<int>(_xrEyes[mirrorEye].height);
        const int sourceWidth = mirrorBothEyes ? leftWidth + rightWidth : eyeWidth;
        const int sourceHeight = mirrorBothEyes ? std::max(leftHeight, rightHeight) : eyeHeight;
        if (mirrorWidth > 0 && mirrorHeight > 0 && sourceWidth > 0 && sourceHeight > 0 &&
            (!mirrorBothEyes || (leftWidth > 0 && leftHeight > 0 && rightWidth > 0 && rightHeight > 0)))
        {
            // Fit the selected eye (or the two-eye strip) into the desktop
            // window while preserving each swapchain's pixel aspect ratio.
            const float scale =
                std::min(static_cast<float>(mirrorWidth) / sourceWidth,
                         static_cast<float>(mirrorHeight) / sourceHeight);
            const int leftOutputWidth = std::max(1, static_cast<int>(leftWidth * scale + 0.5f));
            const int leftOutputHeight = std::max(1, static_cast<int>(leftHeight * scale + 0.5f));
            const int rightOutputWidth = std::max(1, static_cast<int>(rightWidth * scale + 0.5f));
            const int rightOutputHeight = std::max(1, static_cast<int>(rightHeight * scale + 0.5f));
            const int eyeOutputWidth = std::max(1, static_cast<int>(eyeWidth * scale + 0.5f));
            const int eyeOutputHeight = std::max(1, static_cast<int>(eyeHeight * scale + 0.5f));
            const int outputWidth = mirrorBothEyes ? leftOutputWidth + rightOutputWidth : eyeOutputWidth;
            const int outputHeight = mirrorBothEyes ? std::max(leftOutputHeight, rightOutputHeight) : eyeOutputHeight;
            const int outputX = (mirrorWidth - outputWidth) / 2;
            const int outputY = (mirrorHeight - outputHeight) / 2;

            glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
            const GLboolean scissorWasEnabled = glIsEnabled(GL_SCISSOR_TEST);
            glDisable(GL_SCISSOR_TEST);
            Poseidon::render::pipeline::SetClearColor(0.0f, 0.0f, 0.0f, 1.0f);
            Poseidon::render::clear::WithMask(GL_COLOR_BUFFER_BIT);
            if (mirrorBothEyes)
            {
                glBindFramebuffer(GL_READ_FRAMEBUFFER, _xrEyes[0].framebuffer);
                const int leftOutputY = outputY + (outputHeight - leftOutputHeight) / 2;
                glBlitFramebuffer(0, 0, leftWidth, leftHeight, outputX, leftOutputY,
                                  outputX + leftOutputWidth, leftOutputY + leftOutputHeight, GL_COLOR_BUFFER_BIT,
                                  GL_LINEAR);
                glBindFramebuffer(GL_READ_FRAMEBUFFER, _xrEyes[1].framebuffer);
                const int rightOutputY = outputY + (outputHeight - rightOutputHeight) / 2;
                glBlitFramebuffer(0, 0, rightWidth, rightHeight, outputX + leftOutputWidth, rightOutputY,
                                  outputX + outputWidth, rightOutputY + rightOutputHeight, GL_COLOR_BUFFER_BIT,
                                  GL_LINEAR);
            }
            else
            {
                glBindFramebuffer(GL_READ_FRAMEBUFFER, _xrEyes[mirrorEye].framebuffer);
                glBlitFramebuffer(0, 0, eyeWidth, eyeHeight, outputX, outputY, outputX + outputWidth,
                                  outputY + outputHeight, GL_COLOR_BUFFER_BIT, GL_LINEAR);
            }
            if (scissorWasEnabled)
                glEnable(GL_SCISSOR_TEST);
            SDL_GL_SwapWindow(_sdlWindow);
            _xrDesktopMirrorBlackened = false;
        }
    }
    else if (!USER_CONFIG.vrMirrorEnabled && !_xrDesktopMirrorBlackened && _sdlWindow)
    {
        // The stereo frame suppresses the normal desktop BackToFront swap.
        // When mirroring is switched off, clear the last mirrored image once
        // so the desktop does not keep showing a stale eye frame.
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
        const GLboolean scissorWasEnabled = glIsEnabled(GL_SCISSOR_TEST);
        glDisable(GL_SCISSOR_TEST);
        Poseidon::render::pipeline::SetClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        Poseidon::render::clear::WithMask(GL_COLOR_BUFFER_BIT);
        if (scissorWasEnabled)
            glEnable(GL_SCISSOR_TEST);
        SDL_GL_SwapWindow(_sdlWindow);
        _xrDesktopMirrorBlackened = true;
    }
    // Keep eye 0 acquired through eye 1 for mono rendering or a both-eye
    // desktop mirror. EndStereoFrame releases it after both views are ready.
    const bool keepFirstEyeForFrame =
        eye == 0 && (USER_CONFIG.vrMonoscopic || (USER_CONFIG.vrMirrorEnabled && mirrorBothEyes));
    _openXR.EndEye(eye, !keepFirstEyeForFrame);
    _xrEyeFramebuffer = 0;
    _xrCurrentStereoEye = -1;
    _xrHeadLockedOverlay = false;
    _w = _xrPreviousWidth;
    _h = _xrPreviousHeight;
    UploadVSScreenConstants();
    _xrEyeWidth = _xrEyeHeight = 0;
    _xrStereoFramePresented = true;
}

void EngineGL33::SetXRHeadLockedOverlay(bool enabled)
{
    const bool active = enabled && _xrCurrentStereoEye >= 0;
    if (_xrHeadLockedOverlay == active)
        return;

    // Screen-space geometry is queued. Commit it with the projection that
    // was active when it was queued before changing the shared screen UBO;
    // otherwise optics/HUD draws inherit whichever projection is active at
    // the end of the frame.
    FlushAndFreeAllQueues(_queueNo, true);
    _xrHeadLockedOverlay = active;
    _xrOverlayOffsetX = 0.0f;
    _xrOverlayOffsetY = 0.0f;
    _xrOverlayScale = 1.0f;
    UploadVSScreenConstants();
}

void EngineGL33::SetXRHeadLockedOverlayTransform(float offsetX, float offsetY, float scale)
{
    if (!_xrHeadLockedOverlay || _xrCurrentStereoEye < 0)
        return;
    offsetX = std::isfinite(offsetX) ? std::clamp(offsetX, -0.95f, 0.95f) : 0.0f;
    offsetY = std::isfinite(offsetY) ? std::clamp(offsetY, -0.95f, 0.95f) : 0.0f;
    scale = std::isfinite(scale) ? std::clamp(scale, 0.12f, 1.0f) : 1.0f;
    if (std::fabs(offsetX - _xrOverlayOffsetX) < 0.0001f && std::fabs(offsetY - _xrOverlayOffsetY) < 0.0001f &&
        std::fabs(scale - _xrOverlayScale) < 0.0001f)
        return;
    FlushAndFreeAllQueues(_queueNo, true);
    _xrOverlayOffsetX = offsetX;
    _xrOverlayOffsetY = offsetY;
    _xrOverlayScale = scale;
    UploadVSScreenConstants();
}

void EngineGL33::SetXRHeadLockedOverlayForwardRay()
{
    if (!_xrHeadLockedOverlay || _xrCurrentStereoEye < 0 ||
        _xrCurrentStereoEye >= static_cast<int>(_xrHudProjectionOffset.size()))
        return;

    // The full-eye overlay normally centers at NDC (0, 0) in each raster.
    // OpenXR eye projections are asymmetric and each eye is laterally offset,
    // so the common head-forward ray lands at a different NDC point per eye.
    // Reuse the forward-ray offsets computed for the legacy HUD plane, but
    // keep the overlay scale at 1 so the optic art retains its screen size.
    SetXRHeadLockedOverlayTransform(_xrHudProjectionOffset[_xrCurrentStereoEye][0],
                                    _xrHudProjectionOffset[_xrCurrentStereoEye][1], 1.0f);
}

void EngineGL33::EndStereoFrame()
{
    const bool frameWasOpen = _openXR.IsFrameOpen();
    if (frameWasOpen)
        _openXR.EndFrame();

    if (_xrStereoFrameStatsPending && frameWasOpen)
        base::FinishDraw();
    _xrStereoFrameStatsPending = false;

    if (_xrStereoTextFrameOpen && _textBank)
        _textBank->FinishFrame();
    _xrStereoTextFrameOpen = false;

    // The eye pass uses an eye-sized AA target. Restore the desktop-sized
    // target after both eyes have been submitted so returning to flat mode
    // never stretches that eye target across the monitor.
    if (!_xrEyeFramebuffer)
    {
        ApplyPendingRenderScale();
        BindFrameRenderTarget();
    }
}
