#include <PoseidonGL33/VR/OpenXRGL.hpp>
#include <PoseidonGL33/VR/OpenXRResultNames.hpp>
#include <Poseidon/Foundation/Framework/Log.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include <SDL3/SDL.h>

namespace Poseidon::GL33
{

// OpenXR action bindings, interaction profiles, controller render models, and
// haptics. Frame submission remains in OpenXRSwapchains.cpp.

bool OpenXRGL::SuggestBindings(const char* profilePath, const std::vector<std::pair<XrPath, XrAction>>& bindings)
{
    XrPath profile = XR_NULL_PATH;
    XrResult result = xrStringToPath(_instance, profilePath, &profile);
    if (XR_FAILED(result))
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_INPUT, "OpenXR GL: binding profile path unavailable: %s (%d)", profilePath,
                    result);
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
        !make("dpad_right", "D-pad Right", XR_ACTION_TYPE_BOOLEAN_INPUT, _dpadRightAction) ||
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
        add(touch, "/input/squeeze/click", _gripClickAction);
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
        add(valve, "/input/squeeze/click", _gripClickAction);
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
            add(frame, "/input/dpad_right/click", _dpadRightAction);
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
        // Keep grip-click separate from Select: the combat profile maps
        // Select to fire, and the UI cursor uses Select as a click.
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

    UpdateCurrentInteractionProfiles();
    const XrTime sampleTime = _frameState.predictedDisplayTime;
    ReadActions(sampleTime);
    if (_inputState.active && _renderModelExtensionEnabled && !_controllerRenderModelsQueried)
        LoadControllerRenderModels();
    return _inputState.active;
}

void OpenXRGL::UpdateCurrentInteractionProfiles()
{
    if (!_session || !_instance)
        return;

    for (size_t hand = 0; hand < 2; ++hand)
    {
        XrInteractionProfileState profileState{XR_TYPE_INTERACTION_PROFILE_STATE};
        if (XR_FAILED(xrGetCurrentInteractionProfile(_session, _handPaths[hand], &profileState)))
            continue;

        std::string profileName;
        if (profileState.interactionProfile != XR_NULL_PATH)
        {
            char buffer[XR_MAX_PATH_LENGTH]{};
            uint32_t written = 0;
            if (XR_SUCCEEDED(xrPathToString(_instance, profileState.interactionProfile,
                                            static_cast<uint32_t>(sizeof(buffer)), &written, buffer)))
                profileName = buffer;
        }

        if (_activeInteractionProfiles[hand] == profileName)
            continue;
        _activeInteractionProfiles[hand] = std::move(profileName);
        if (_activeInteractionProfiles[hand].empty())
            LOG_INFO(Graphics, "OpenXR GL: {} hand has no active interaction profile", hand == 0 ? "left" : "right");
        else
            LOG_INFO(Graphics, "OpenXR GL: {} hand uses interaction profile {}", hand == 0 ? "left" : "right",
                     _activeInteractionProfiles[hand]);
    }
}

bool OpenXRGL::LoadControllerRenderModels()
{
    if (!_session || !_enumerateInteractionRenderModelIds || !_getRenderModelPoseTopLevelUserPath ||
        !_createRenderModel || !_destroyRenderModel || !_getRenderModelProperties || !_createRenderModelAsset ||
        !_destroyRenderModelAsset || !_getRenderModelAssetData)
        return false;

    XrInteractionRenderModelIdsEnumerateInfoEXT enumerateInfo{XR_TYPE_INTERACTION_RENDER_MODEL_IDS_ENUMERATE_INFO_EXT};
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
            if (userPath == _handPaths[0])
                handIndex = 0;
            else if (userPath == _handPaths[1])
                handIndex = 1;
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
                    LOG_WARN(Graphics,
                             "OpenXR GL: could not create {} controller render-model space ({}); using grip pose",
                             handIndex == 0 ? "left" : "right", Detail::OpenXRResultName(spaceResult));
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
                            if (bytes.size() >= 12 && bytes[0] == 'g' && bytes[1] == 'l' && bytes[2] == 'T' &&
                                bytes[3] == 'F')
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
        state.gripClick = readBoolean(_gripClickAction);
        state.dpadRight = readBoolean(_dpadRightAction);
        state.trigger = readFloat(_triggerAction);
        state.squeeze = readFloat(_squeezeAction);
        if (state.gripClick)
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
                    (location.locationFlags &
                     (XR_SPACE_LOCATION_POSITION_VALID_BIT | XR_SPACE_LOCATION_ORIENTATION_VALID_BIT)) ==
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
                    (location.locationFlags &
                     (XR_SPACE_LOCATION_POSITION_VALID_BIT | XR_SPACE_LOCATION_ORIENTATION_VALID_BIT)) ==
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
        { return std::lround(current * 10.0f) != std::lround(before * 10.0f); };
        const bool changed =
            !_hasLoggedControllerInput[hand]
                ? (state.active || state.select || state.menu || state.primary || state.secondary ||
                   state.thumbstickClick || state.gripClick || state.dpadRight || std::fabs(state.trigger) >= 0.05f ||
                   std::fabs(state.squeeze) >= 0.05f || std::fabs(state.thumbstickX) >= 0.05f ||
                   std::fabs(state.thumbstickY) >= 0.05f)
                : (state.active != previous.active || state.gripPoseValid != previous.gripPoseValid ||
                   state.aimPoseValid != previous.aimPoseValid || state.select != previous.select ||
                   state.menu != previous.menu || state.primary != previous.primary ||
                   state.secondary != previous.secondary || state.thumbstickClick != previous.thumbstickClick ||
                   state.gripClick != previous.gripClick || state.dpadRight != previous.dpadRight ||
                   axisChanged(state.trigger, previous.trigger) || axisChanged(state.squeeze, previous.squeeze) ||
                   axisChanged(state.thumbstickX, previous.thumbstickX) ||
                   axisChanged(state.thumbstickY, previous.thumbstickY));
        if (changed)
        {
            LOG_INFO(Graphics,
                     "OpenXR GL: {} controller state (active={}, gripPose={}, aimPose={}, select={}, menu={}, "
                     "primary={}, secondary={}, stickClick={}, gripClick={}, dpadRight={}, trigger={:.1f}, "
                     "squeeze={:.1f}, stick=({:.1f},{:.1f}))",
                     hand == 0 ? "left" : "right", state.active, state.gripPoseValid, state.aimPoseValid, state.select,
                     state.menu, state.primary, state.secondary, state.thumbstickClick, state.gripClick,
                     state.dpadRight, state.trigger, state.squeeze, state.thumbstickX, state.thumbstickY);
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
    return XR_SUCCEEDED(
        xrApplyHapticFeedback(_session, &hapticInfo, reinterpret_cast<const XrHapticBaseHeader*>(&vibration)));
}

} // namespace Poseidon::GL33
