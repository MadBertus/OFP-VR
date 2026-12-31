#include <Poseidon/World/Entities/Infantry/SoldierOldCommon.hpp>
#include <Poseidon/Core/Application.hpp>
#include <Poseidon/Core/Config/UserConfig.hpp>
#include <Poseidon/Input/InputSubsystem.hpp>
#include <Poseidon/World/Scene/Scene.hpp>
#include <Poseidon/World/Scene/Camera/Camera.hpp>
#include <Poseidon/UI/Settings/AspectRatio.hpp>
#include <Poseidon/Foundation/Algorithms/Qsort.hpp>
#include <Poseidon/Foundation/Common/FltOpts.hpp>
#include <Poseidon/Foundation/Containers/Array.hpp>
#include <Poseidon/Foundation/Containers/BankArray.hpp>
#include <Poseidon/Foundation/Containers/StaticArray.hpp>
#include <Poseidon/Foundation/Enums/EnumNames.hpp>
#include <Poseidon/Foundation/Framework/DebugLog.hpp>
#include <Poseidon/Foundation/Framework/Log.hpp>
#include <Poseidon/Foundation/Math/Math3D.hpp>
#include <Poseidon/Foundation/Math/Math3DP.hpp>
#include <Poseidon/Foundation/Math/MathDefs.hpp>
#include <Poseidon/VR/XRMath.hpp>
#include <Poseidon/Foundation/Memory/FastAlloc.hpp>
#include <Poseidon/Foundation/Strings/RString.hpp>
#include <Poseidon/Foundation/Time/Time.hpp>
#include <Poseidon/Foundation/Types/Pointers.hpp>
#include <Poseidon/Foundation/Types/RemoveLinks.hpp>
#include <Poseidon/Foundation/platform.hpp>
#include <Random/randomGen.hpp>

#include <algorithm>
#include <cmath>

namespace Poseidon
{
using namespace Foundation;
using Foundation::EnumName;

namespace
{
// Rotate a weapon's existing proxy basis until the actual muzzle axis points
// along the requested direction. Weapon muzzle axes are not guaranteed to be
// the proxy's +Z axis, so setting Matrix4::Direction directly can leave the
// visible barrel yawed away from the head-based sight line.
void AlignWeaponMuzzle(Matrix4& weaponTransform, Vector3Val muzzleDirection, Vector3Val targetDirection,
                       Vector3Val targetUp)
{
    Vector3 currentDirection = weaponTransform.Rotate(muzzleDirection).Normalized();
    Vector3 currentUp = weaponTransform.DirectionUp();
    currentUp -= currentDirection * (currentUp * currentDirection);
    if (currentUp.SquareSize() < 0.000001f)
    {
        currentUp = VUp - currentDirection * (VUp * currentDirection);
    }
    currentUp.Normalize();

    Vector3 wantedDirection = targetDirection.Normalized();
    Vector3 wantedUp = targetUp - wantedDirection * (targetUp * wantedDirection);
    if (wantedUp.SquareSize() < 0.000001f)
    {
        wantedUp = currentUp - wantedDirection * (currentUp * wantedDirection);
    }
    wantedUp.Normalize();

    Matrix3 currentFrame(MDirection, currentDirection, currentUp);
    Matrix3 wantedFrame(MDirection, wantedDirection, wantedUp);
    Matrix3 correction = wantedFrame * currentFrame.InverseRotation();
    weaponTransform.SetDirectionAndUp(correction * weaponTransform.Direction(),
                                      correction * weaponTransform.DirectionUp());
}
} // namespace

bool Man::CastProxyShadow(int level, int index) const
{
    return true;
}

Object* Man::GetProxy(LODShapeWithShadow*& shape, int level, Matrix4& transform, Matrix4& invTransform,
                      const FrameBase& parentPos, int i) const
{
    // draw visible guns / weapons
    Shape* sShape = _shape->LevelOpaque(level);
    const ManType* type = Type();

    const WeightInfo& weights = type->GetWeights();
    const AnimationRTWeights& wgt = weights[level];

    if (Type()->_nvGogglesProxyIndex[level] == i)
    {
        // night vision
        // check if night vision should be shown
        if (!IsNVWanted() || !IsNVEnabled())
        {
            return nullptr;
        }
    }
    const ProxyObject& proxy = sShape->Proxy(i);
    const NamedSelection& sel = sShape->NamedSel(proxy.selection);
    int point = sel[0];
    PoseidonAssert(sel.Size() > 0);
    const AnimationRTWeight& wg = wgt[point];
    int matIndex = wg[0].GetSel();

    const WeaponType* weapon = nullptr;
    LODShapeWithShadow* pshape = nullptr;
    if (matIndex == type->_rpgMatIndex)
    {
        if (!_showSecondaryWeapon)
        {
            return nullptr;
        }

        int index = FindWeaponType(MaskSlotSecondary, MaskSlotPrimary);
        if (index >= 0)
        {
            weapon = GetWeaponSystem(index);
            if (!weapon)
                return nullptr;
            pshape = weapon->_model;
            if (_currentWeapon >= 0 && _currentWeapon < NMagazineSlots())
            {
                const MagazineSlot& slot = GetMagazineSlot(_currentWeapon);
                const MagazineType* magazineType = slot._magazine ? slot._magazine->_type : nullptr;
                if (slot._weapon == weapon && slot._magazine && magazineType && slot._magazine->_ammo > 0)
                {
                    LODShapeWithShadow* special = magazineType->_model;
                    if (special)
                    {
                        pshape = special;
                    }
                }
            }
            weapon = nullptr; // store only primary weapon
        }
    }
    else if (matIndex == type->_gunMatIndex)
    {
        if (!_showPrimaryWeapon)
        {
            return nullptr;
        }

        int index = FindWeaponType(MaskSlotPrimary);
        if (index >= 0)
        {
            weapon = GetWeaponSystem(index);
            if (!weapon)
                return nullptr;
            pshape = weapon->_model;
            if (_currentWeapon >= 0 && _currentWeapon < NMagazineSlots())
            {
                const MagazineSlot& slot = GetMagazineSlot(_currentWeapon);
                const MagazineType* magazineType = slot._magazine ? slot._magazine->_type : nullptr;
                if (slot._weapon == weapon && slot._magazine && magazineType && slot._magazine->_ammo > 0)
                {
                    LODShapeWithShadow* special = magazineType->_model;
                    if (special)
                    {
                        pshape = special;
                    }
                }
            }
        }
    }
    else if (matIndex == type->_handMatIndex)
    {
        if (ShowItemInHand())
        {
            const WeaponType* weapon = Poseidon::FindBinocularWeapon(_weapons);
            if (weapon)
            {
                pshape = weapon->_model;
            }
        }
    }
    else if (matIndex == type->_rightHandMatIndex)
    {
        if (ShowItemInRightHand())
        {
            const WeaponType* weapon = Poseidon::FindBinocularWeapon(_weapons);
            if (weapon)
            {
                pshape = weapon->_model;
            }
        }
        if (ShowHandGun())
        {
            const WeaponType* weapon = nullptr;
            for (int i = 0; i < NWeaponSystems(); i++)
            {
                if (GetWeaponSystem(i)->_weaponType & MaskSlotHandGun)
                {
                    weapon = GetWeaponSystem(i);
                    break;
                }
            }
            if (weapon)
            {
                pshape = weapon->_model;
            }
        }
    }

    if (!pshape)
    {
        return nullptr;
    }

    Matrix4 animTransform = AnimateProxyMatrix(level, proxy);

    // The head-based optics mode points the rendered weapon at the HMD view
    // center. Weapon proxies are animated separately from the body vertex
    // matrix below, so apply the same direction here as well.
    const auto& xr = InputSubsystem::Instance().GetXRInputSource();
    if (IsSelectedWeaponInHand() && USER_CONFIG.vrOpticsAimMode == 1 && !BinocularSelected() && xr.active && GWorld &&
        GWorld->CameraOn() == this && GWorld->GetCameraType() == CamGunner && GScene && GScene->GetCamera())
    {
        int aimingMatrixIndex = type->_gunMatIndex;
        if (_currentWeapon >= 0 && _currentWeapon < NMagazineSlots())
        {
            const WeaponType* selectedWeapon = GetMagazineSlot(_currentWeapon)._weapon;
            if (selectedWeapon && (selectedWeapon->_weaponType & MaskSlotSecondary) &&
                !(selectedWeapon->_weaponType & MaskSlotPrimary))
                aimingMatrixIndex = type->_rpgMatIndex;
        }
        if (matIndex == aimingMatrixIndex)
        {
            if (_currentWeapon >= 0 && _currentWeapon < NMagazineSlots())
            {
                const MuzzleType* muzzle = GetMagazineSlot(_currentWeapon)._muzzle;
                if (muzzle)
                {
                    AlignWeaponMuzzle(animTransform, muzzle->_muzzleDir,
                                      DirectionWorldToModel(GScene->GetCamera()->Direction()),
                                      DirectionWorldToModel(GScene->GetCamera()->DirectionUp()));
                }
            }
        }
    }

    animTransform.Orthogonalize();
    transform = transform * animTransform;

    // if shape is reversed, reverse orientation
    if (pshape->Remarks() & REM_REVERSED)
    {
        Matrix4 swapM(MScale, -1, +1, -1);
        transform = transform * swapM;
    }
    invTransform = transform.InverseScaled();

    shape = pshape;
    return proxy.obj;
}

int Man::GetProxyComplexity(int level, const FrameBase& pos, float dist2) const
{
    int nFaces = base::GetProxyComplexity(level, pos, dist2);
    // Note: calculate weapons complexity
    return nFaces;
}

void Man::DrawProxies(int level, ClipFlags clipFlags, const Matrix4& transform, const Matrix4& invTransform,
                      float dist2, float z2, const LightList& lights)
{
    base::DrawProxies(level, clipFlags, transform, invTransform, dist2, z2, lights);

    Shape* sShape = _shape->LevelOpaque(level);
    const ManType* type = Type();

    const WeightInfo& weights = type->GetWeights();
    const AnimationRTWeights& wgt = weights[level];

    for (int i = 0; i < sShape->NProxies(); i++)
    {
        if (Type()->_nvGogglesProxyIndex[level] == i)
        {
            // night vision
            // check if night vision should be shown
            if (!IsNVWanted() || !IsNVEnabled() || !_showHead)
            {
                continue;
            }
        }
        const ProxyObject& proxy = sShape->Proxy(i);
        const NamedSelection& sel = sShape->NamedSel(proxy.selection);
        int point = sel[0];
        PoseidonAssert(sel.Size() > 0);
        const AnimationRTWeight& wg = wgt[point];
        int matIndex = wg[0].GetSel();

        const WeaponType* weapon = nullptr;
        LODShapeWithShadow* pshape = nullptr;
        const AnimationAnimatedTexture* animFire = nullptr;
        if (matIndex == type->_rpgMatIndex)
        {
            if (!_showSecondaryWeapon)
            {
                continue;
            }

            int index = FindWeaponType(MaskSlotSecondary, MaskSlotPrimary);
            if (index >= 0)
            {
                weapon = GetWeaponSystem(index);
                if (!weapon)
                    continue;
                pshape = weapon->_model;
                animFire = &weapon->_animFire;
                if (_currentWeapon >= 0 && _currentWeapon < NMagazineSlots())
                {
                    const MagazineSlot& slot = GetMagazineSlot(_currentWeapon);
                    const MagazineType* magazineType = slot._magazine ? slot._magazine->_type : nullptr;
                    if (slot._weapon == weapon && slot._magazine && magazineType && slot._magazine->_ammo > 0)
                    {
                        LODShapeWithShadow* special = magazineType->_model;
                        if (special)
                        {
                            pshape = special;
                            animFire = &magazineType->_animFire;
                        }
                    }
                }
                weapon = nullptr; // store only primary weapon
            }
        }
        else if (matIndex == type->_gunMatIndex)
        {
            if (!_showPrimaryWeapon)
            {
                continue;
            }

            int index = FindWeaponType(MaskSlotPrimary);
            if (index >= 0)
            {
                weapon = GetWeaponSystem(index);
                if (!weapon)
                    continue;
                pshape = weapon->_model;
                animFire = &weapon->_animFire;
                if (_currentWeapon >= 0 && _currentWeapon < NMagazineSlots())
                {
                    const MagazineSlot& slot = GetMagazineSlot(_currentWeapon);
                    const MagazineType* magazineType = slot._magazine ? slot._magazine->_type : nullptr;
                    if (slot._weapon == weapon && slot._magazine && magazineType && slot._magazine->_ammo > 0)
                    {
                        LODShapeWithShadow* special = magazineType->_model;
                        if (special)
                        {
                            pshape = special;
                            animFire = &magazineType->_animFire;
                        }
                    }
                }
            }
        }
        else if (matIndex == type->_handMatIndex)
        {
            if (ShowItemInHand())
            {
                weapon = Poseidon::FindBinocularWeapon(_weapons);
                if (weapon)
                {
                    pshape = weapon->_model;
                }
            }
        }
        else if (matIndex == type->_rightHandMatIndex)
        {
            if (ShowItemInRightHand())
            {
                weapon = Poseidon::FindBinocularWeapon(_weapons);
                if (weapon)
                {
                    pshape = weapon->_model;
                }
            }
            if (ShowHandGun())
            {
                for (int i = 0; i < NWeaponSystems(); i++)
                {
                    const WeaponType* candidate = GetWeaponSystem(i);
                    if (candidate && (candidate->_weaponType & MaskSlotHandGun))
                    {
                        weapon = GetWeaponSystem(i);
                        break;
                    }
                }
                if (weapon)
                {
                    pshape = weapon->_model;
                    animFire = &weapon->_animFire;
                    // The proxy path can encounter a stale magazine reference
                    // while infantry weapon slots are being replaced. The
                    // weapon model already contains its normal magazine; do
                    // not dereference the optional special magazine model here.
                }
            }
        }
        else if (Type()->_nvGogglesProxyIndex[level] == i)
        {
            pshape = proxy.obj->GetShape();
        }

        if (!pshape)
        {
            continue;
        }

        Matrix4 animTransform = AnimateProxyMatrix(level, proxy);

        // DrawProxies builds the weapon transform independently from GetProxy,
        // so mirror the head-based optics orientation in the actual draw path.
        const auto& xr = InputSubsystem::Instance().GetXRInputSource();
        if (IsSelectedWeaponInHand() && USER_CONFIG.vrOpticsAimMode == 1 && !BinocularSelected() && xr.active && GWorld &&
            GWorld->CameraOn() == this && GWorld->GetCameraType() == CamGunner && GScene && GScene->GetCamera())
        {
            int aimingMatrixIndex = type->_gunMatIndex;
            if (_currentWeapon >= 0 && _currentWeapon < NMagazineSlots())
            {
                const WeaponType* selectedWeapon = GetMagazineSlot(_currentWeapon)._weapon;
                if (selectedWeapon && (selectedWeapon->_weaponType & MaskSlotSecondary) &&
                    !(selectedWeapon->_weaponType & MaskSlotPrimary))
                    aimingMatrixIndex = type->_rpgMatIndex;
            }
            if (matIndex == aimingMatrixIndex)
            {
                if (_currentWeapon >= 0 && _currentWeapon < NMagazineSlots())
                {
                    const MuzzleType* muzzle = GetMagazineSlot(_currentWeapon)._muzzle;
                    if (muzzle)
                    {
                        AlignWeaponMuzzle(animTransform, muzzle->_muzzleDir,
                                          DirectionWorldToModel(GScene->GetCamera()->Direction()),
                                          DirectionWorldToModel(GScene->GetCamera()->DirectionUp()));
                    }
                }
            }
        }

        Matrix4 pTransform = transform * animTransform;

        if (pshape->Remarks() & REM_REVERSED)
        {
            Matrix4 swapM(MScale, -1, +1, -1);
            pTransform = pTransform * swapM;
        }
        Matrix4Val invPTransform = pTransform.InverseScaled();

        int pLevel = -1;
        if (!pshape)
        {
            pshape = proxy.obj->GetShape();
        }
        if (level == type->_insideView)
        {
            pLevel = pshape->FindSpecLevel(VIEW_PILOT);
        }
        if (pLevel < 0)
        {
            pLevel = GScene->LevelFromDistance2(pshape, dist2, pTransform.Scale(), pTransform.Direction(),
                                                GScene->GetCamera()->Direction());
        }
        if (pLevel == LOD_INVISIBLE)
        {
            continue;
        }

        if (animFire)
        {
            if (weapon == _mGunFireWeapon && (_mGunFireFrames > 0 || Glob.uiTime < _mGunFireTime + 0.05f))
            {
                animFire->Unhide(pshape, pLevel);
                animFire->SetPhase(pshape, pLevel, _mGunFirePhase);
            }
            else
            {
                animFire->Hide(pshape, pLevel);
            }
        }

        if (weapon && weapon->_revolving.GetSelection(pLevel) >= 0)
        {
            const MagazineSlot* slot = nullptr;
            for (int i = 0; i < NMagazineSlots(); i++)
            {
                const MagazineSlot& s = GetMagazineSlot(i);
                if (s._weapon == weapon)
                {
                    slot = &s;
                    break;
                }
            }

            if (slot)
            {
                const Magazine* magazine = slot->_magazine;
                if (magazine)
                {
                    const MagazineType* magazineType = magazine->_type;
                    if (magazineType && magazineType->_modes.Size() > 0 && magazineType->_modes[0] &&
                        magazineType->_modes[0]->_reloadTime > 0.0f && magazineType->_maxAmmo > 0.0f)
                    {
                        float reload = magazine->_reload / magazineType->_modes[0]->_reloadTime;
                        saturate(reload, 0, 1);
                        float coef = (magazine->_ammo + reload) / magazineType->_maxAmmo;
                        weapon->_revolving.Rotate(pshape, -2.0f * H_PI * coef, pLevel);
                        // LOG_DEBUG(Physics, "reload {:.2f}, ammo {}, coef {:.2f}", reload, magazine->_ammo, coef);
                    }
                }
            }
        }

        Shape* shape = pshape->LevelOpaque(pLevel);
        int shapeSpec = shape->Special();
        const bool isCockpitProxy = (level == type->_insideView || GWorld->GetCameraType() == CamGunner);
        if (isCockpitProxy)
        {
            shapeSpec |= NoDropdown | FogDisabled;
        }
        const render::PassKindHint savedHint = GEngine->GetPassKindHint();
        if (isCockpitProxy)
        {
            GEngine->SetPassKindHint(render::PassKindHint::Cockpit);
        }
        shape->PrepareTextures(z2, shapeSpec);
        shape->Draw(this, lights, ClipAll, shapeSpec, pTransform, invPTransform);
        GEngine->SetPassKindHint(savedHint);
    }

    _mGunFireFrames--;
}

void Man::DrawNVOptics()
{
    if (IsNVEnabled())
    {
        Ref<WeaponType> goggles = WeaponTypes.New("NVGoggles");
        const MuzzleType* muzzle = goggles->_muzzles[0];
        LODShapeWithShadow* oShape = muzzle->_opticsModel;
        if (oShape)
        {
            int phase = toIntFloor(5.0f * GRandGen.RandomValue());
            muzzle->_animFire.SetPhase(oShape, 0, phase);
            // 4:3 vignette — preserve 4:3 + pillarbox while bars are on, else stretch.
            const bool preserve4x3 = AspectRatio::ArePillarboxBarsEnabled();
            GEngine->SetXRHeadLockedOverlay(true);
            Draw2D(oShape, 0, PackedWhite, /*preserveAspect4x3*/ preserve4x3);
            Object::DrawWidescreenPillarbox();
            GEngine->SetXRHeadLockedOverlay(false);
        }
    }
}

void Man::DrawCameraCockpit()
{
    const float timeDelay = 0.3f;
    const float timePlus = 0.3f;
    const float timeMinus = 2;
    if (_whenScreamed < Glob.time + timeDelay && _whenScreamed >= Glob.time - (timeDelay + timePlus + timeMinus))
    {
        float redTime = Glob.time - _whenScreamed - timeDelay;
        float redFactor;
        if (redTime > timePlus)
        {
            redFactor = 1 - (redTime - timePlus) * (1.0f / timeMinus);
        }
        else
        {
            redFactor = redTime * (1.0f / timePlus);
        }
        if (redFactor > 0)
        {
            float alpha = redFactor * 0.5f;
            PackedColor color = PackedColor(Color(0.5f, 0, 0, alpha));
            const float w = GEngine->Width();
            const float h = GEngine->Height();
            MipInfo mip = GEngine->TextBank()->UseMipmap(nullptr, 0, 0);
            GEngine->SetXRHeadLockedOverlay(true);
            GEngine->Draw2D(mip, color, Rect2DAbs(0, 0, w, h));
            GEngine->SetXRHeadLockedOverlay(false);
        }
    }
}

int Man::PassNum(int lod)
{
    if (GEngine->CanGrass())
    {
        if (!_shape)
        {
            return 0;
        }
        Shape* shape = _shape->Level(lod);
        if (!shape)
        {
            return 0;
        }
        const int spec = shape->Special() | GetObjSpecial();
        const render::LegacySpec specT = render::SplitLegacy(spec);
        // soldier cockpit is pass 2 (alpha-transparent objects)
        // it may often interact with the scene, especially with grass
        // therefore it should not be drawn in pass 3 as other cockpits
        if (render::Has(specT.routing, render::Routing::NoDropdown))
        {
            if (GWorld->GetCameraType() == CamGunner)
            {
                return 3;
            }
            if (render::Has(specT.backend, render::Backend::IsAlpha))
            {
                return 2; // alpha-transparent objects interacting with grass
            }
            return 1;
        }
    }
    return base::PassNum(lod);
}

void Man::Draw(int level, ClipFlags clipFlags, const FrameBase& pos)
{
    if (level == LOD_INVISIBLE)
    {
        return;
    }
#if _ENABLE_CHEATS
    if (GWorld->CameraOn() == this)
    {
        if (CHECK_DIAG(DETransparent))
        {
            return;
        }
    }
#endif
    if (GWorld->GetCameraType() == CamGunner && GWorld->CameraOn() == this)
    {
        if (_currentWeapon >= 0 && _currentWeapon < NMagazineSlots())
        {
            const MagazineSlot& slot = GetMagazineSlot(_currentWeapon);
            WeaponType* weapon = slot._weapon;
            MuzzleType* muzzle = slot._muzzle;
            if (muzzle && weapon)
            {
                LODShapeWithShadow* oShape = GetOpticsModel(this);
                if (oShape)
                {
                    bool showFire = false;
                    if (_mGunFireFrames > 0 || Glob.uiTime < _mGunFireTime + 0.05f)
                    {
                        if ((weapon->_weaponType & MaskSlotPrimary) != 0)
                        {
                            showFire = true;
                        }
                    }

                    if (showFire)
                    {
                        muzzle->_animFire.Unhide(oShape, 0);
                        muzzle->_animFire.SetPhase(oShape, 0, _mGunFirePhase);
                    }
                    else
                    {
                        muzzle->_animFire.Hide(oShape, 0);
                    }
                    _mGunFireFrames--;
                    // binoculars are a 4:3 vignette (scopes keep full width) — stretch when bars off.
                    const bool isBinocular = BinocularSelected();
                    const bool preserve4x3 = isBinocular && AspectRatio::ArePillarboxBarsEnabled();
                    GEngine->SetXRHeadLockedOverlay(true);
                    float overlayOffsetX = 0.0f;
                    float overlayOffsetY = 0.0f;
                    float overlayScale = 1.0f;
                    if (!isBinocular && GEngine->IsStereoRendering() && GScene && GScene->GetCamera())
                    {
                        // GetWeaponRelDirection selects the hand-driven barrel
                        // in mode 0 and HMD forward in mode 1. Manual fire then
                        // applies the same zeroing correction before FireMGun.
                        // Project that final direction through this eye's
                        // frustum so asymmetric eye centers are respected.
                        Vector3 aimDirection = GetWeaponRelDirection(_currentWeapon);
                        if (QIsManual())
                        {
                            AdjustWeapon(_currentWeapon, GWorld->GetCameraType(), GScene->GetCamera()->Left(),
                                         aimDirection);
                        }
                        DirectionModelToWorld(aimDirection, aimDirection);
                        Vector3 viewDirection = GScene->GetCamera()->GetInvTransform().Rotate(aimDirection);
                        // Keep a finite forward divisor even when the barrel is
                        // outside the eye frustum; lateral/up direction still
                        // determines which edge the overlay approaches.
                        viewDirection[2] = std::max(0.05f, std::fabs(viewDirection.Z()));
                        float screenX = 0.5f;
                        float screenY = 0.5f;
                        GScene->GetCamera()->ProjectToScreen(viewDirection, screenX, screenY);
                        overlayOffsetX = 2.0f * screenX - 1.0f;
                        overlayOffsetY = 1.0f - 2.0f * screenY;

                        const float radius = std::sqrt(overlayOffsetX * overlayOffsetX +
                                                       overlayOffsetY * overlayOffsetY);
                        constexpr float kMaxOverlayCenterRadius = 0.82f;
                        if (radius > kMaxOverlayCenterRadius)
                        {
                            const float edgeScale = kMaxOverlayCenterRadius / radius;
                            overlayScale = std::clamp(edgeScale, 0.12f, 1.0f);
                            overlayOffsetX *= edgeScale;
                            overlayOffsetY *= edgeScale;
                        }
                    }
                    GEngine->SetXRHeadLockedOverlayTransform(overlayOffsetX, overlayOffsetY, overlayScale);
                    if (isBinocular)
                    {
                        // Binocular art is centered on the shared head-forward
                        // ray in both eyes; preserve its full-screen size.
                        GEngine->SetXRHeadLockedOverlayForwardRay();
                    }
                    Draw2D(oShape, 0, GetOpticsColor(this), /*preserveAspect4x3*/ preserve4x3);
                    if (isBinocular)
                        Object::DrawWidescreenPillarbox();
                    GEngine->SetXRHeadLockedOverlay(false);
                }
            }
        }
        return;
    }

    base::Draw(level, clipFlags, pos);
}

#if ALPHA_SPLIT

void Man::DrawAlpha(int level, ClipFlags clipFlags)
{
    if (level == LOD_INVISIBLE)
        return;
    float resol = _shape->Resolution(level);
    if (resol >= VIEW_GUNNER * 0.99f && resol <= VIEW_GUNNER * 1.01f)
    {
        Draw2D(level);
        return;
    }
    base::DrawAlpha(level, clipFlags);
}
#endif

bool Man::IsAnimated(int level) const
{
    return true;
}
bool Man::IsAnimatedShadow(int level) const
{
    return !ShadowPoseFrozen(); // settled corpse shadow no longer changes
}

void Man::AttachWave(IWave* wave, float freq)
{
    _head.AttachWave(wave, freq);
}

float Man::GetSpeaking() const
{
    if (_head._randomLip || _head._lipInfo)
    {
        return 1;
    }
    return 0;
}

void Man::SetRandomLip(bool set)
{
    _head.SetRandomLip(set);
}

void Man::ShowHead(int level, bool show)
{
    _showHead = show;
    if (show)
    {
        Type()->_headHide.Unhide(_shape, level);
        Type()->_neckHide.Unhide(_shape, level);
    }
    else
    {
        Type()->_headHide.Hide(_shape, level);
        Type()->_neckHide.Hide(_shape, level);
    }
}

void Man::ShowWeapons(bool showPrimary, bool showSecondary)
{
    _showPrimaryWeapon = showPrimary;
    _showSecondaryWeapon = showSecondary;
}

float Man::LandSlope(bool& forceStand) const
{
    float dx, dz;
    Texture* tex = nullptr;
    Object* obj = nullptr;
    forceStand = false;
    GLandscape->RoadSurfaceY(Position() + VUp * 0.5f, &dx, &dz, &tex, &obj);
    if (obj)
    {
        forceStand = true;
    }
    float slope = dx * Direction().X() + dz * Direction().Z();
    return slope;
}

bool Man::IsAbleToStand() const
{
    if (GetHit(Type()->_legsHit) >= 0.9f)
    {
        return false;
    }
    // check landscape slope
    return true;
}

bool Man::IsAbleToFire() const
{
    return true;
}

LODShapeWithShadow* Man::GetOpticsModel(Person* person)
{
    LODShapeWithShadow* ret = base::GetOpticsModel(person);
    if (!ret)
    {
        return ret;
    }
    if (BinocularSelected() && !EnableBinocular())
    {
        return nullptr;
    }
    if (LauncherSelected() && !EnableMissile())
    {
        return nullptr;
    }
    if (!EnableOptics())
    {
        return nullptr;
    }
    return ret;
}

bool Man::GetForceOptics(Person* person) const
{
    bool ret = base::GetForceOptics(person);
    if (!ret)
    {
        return false;
    }
    if (!EnableBinocular())
    {
        return false;
    }
    return true;
}

const float ManHitLimit = 0.7f;
const float ManHitLimitHead = 0.8f;

void Man::WoundsAnimation(int level)
{
    if (!ENGINE_CONFIG.blood)
    {
        return;
    }

    const ManType* type = Type();
    bool bodyWound = GetHitCont(type->_bodyHit) >= ManHitLimit;
    bool headWound = GetHitCont(type->_headHit) >= ManHitLimitHead;
    bool handsWound = GetHitCont(type->_handsHit) >= ManHitLimit;
    bool legsWound = GetHitCont(type->_legsHit) >= ManHitLimit;
    if (bodyWound)
    {
        type->_bodyWound.Apply(_shape, level);
    }
    if (/*_showHead && */ headWound)
    {
        type->_headWound.ApplyModified(_shape, level, type->_head._textureOrig, _head._textureWounded);
    }
    if (handsWound)
    {
        type->_lArmWound.ApplyModified(_shape, level, type->_head._textureOrig, _head._textureWounded);
        type->_rArmWound.ApplyModified(_shape, level, type->_head._textureOrig, _head._textureWounded);
    }
    if (legsWound)
    {
        type->_lLegWound.Apply(_shape, level);
        type->_rLegWound.Apply(_shape, level);
    }
}

void Man::WoundsDeanimation(int level)
{
    if (!ENGINE_CONFIG.blood)
    {
        return;
    }

    const ManType* type = Type();
    bool bodyWound = GetHitCont(type->_bodyHit) >= ManHitLimit;
    bool headWound = GetHitCont(type->_headHit) >= ManHitLimitHead;
    bool handsWound = GetHitCont(type->_handsHit) >= ManHitLimit;
    bool legsWound = GetHitCont(type->_legsHit) >= ManHitLimit;
    if (bodyWound)
    {
        type->_bodyWound.Restore(_shape, level);
    }
    if (/*_showHead && */ headWound)
    {
        type->_headWound.Restore(_shape, level);
    }
    if (handsWound)
    {
        type->_lArmWound.Restore(_shape, level);
        type->_rArmWound.Restore(_shape, level);
    }
    if (legsWound)
    {
        type->_lLegWound.Restore(_shape, level);
        type->_rLegWound.Restore(_shape, level);
    }
}

void Man::BasicAnimation(int level)
{
    const ManType* type = Type();

    Shape* shape = _shape->Level(level);
    if (shape)
    {
        {
            Matrix4 headOrient(MDirection, -VAside, VUp);
            AnimateMatrix(headOrient, Type()->_headOnlyWeight);
            Matrix3 headTrans;
            if (_headTransIdent && _gunTransIdent)
            {
                headTrans = headOrient.Orientation();
            }
            else
            {
                headTrans = headOrient.Orientation() * GunTransform().Orientation() * _headTrans.Orientation();
            }
            _head.Animate(type->_head, _shape, level, _isDead, headTrans, !_showHead);
        }

        WoundsAnimation(level);

        Vector3 min = shape->MinOrig();
        Vector3 max = shape->MaxOrig();
        Vector3 bCenter = shape->BSphereCenterOrig();
        float bRadius = shape->BSphereRadiusOrig();
        // enlarge to encompass the full animated pose range
        Vector3 factor(2, 1.2f, 3);
        float sFactor = 3;
        min = bCenter + factor.Modulate(min - bCenter);
        max = bCenter + factor.Modulate(max - bCenter);
        bRadius *= sFactor;
        shape->SetMinMax(min, max, bCenter, bRadius);
    }
    base::Animate(level);
}

void Man::AnimatedMinMax(int level, Vector3* minMax)
{
    Shape* shape = _shape->Level(level);

    Vector3 min = shape->MinOrig();
    Vector3 max = shape->MaxOrig();
    Vector3 bCenter = shape->BSphereCenterOrig();
    float factor = 2;
    minMax[0] = bCenter + (min - bCenter) * factor;
    minMax[1] = bCenter + (max - bCenter) * factor;
}

void Man::AnimatedBSphere(int level, Vector3& bCenter, float& bRadius, bool isAnimated)
{
    Shape* shape = _shape->Level(level);

    bCenter = shape->BSphereCenterOrig();
    float factor = 2;
    bRadius = shape->BSphereRadiusOrig() * factor;
}

void Man::BasicDeanimation(int level)
{
    const ManType* type = Type();
    Shape* shape = _shape->Level(level);
    if (shape)
    {
        WoundsDeanimation(level);

        {
            Matrix4 headOrient(MDirection, -VAside, VUp);
            AnimateMatrix(headOrient, Type()->_headOnlyWeight);

            Matrix3 headTrans;
            if (_headTransIdent && _gunTransIdent)
            {
                headTrans = headOrient.Orientation();
            }
            else
            {
                headTrans = headOrient.Orientation() * GunTransform().Orientation() * _headTrans.Orientation();
            }
            _head.Deanimate(type->_head, _shape, level, _isDead, headTrans, !_showHead);
        }
    }

    base::Deanimate(level);
}

UnitPosition Man::GetUnitPosition() const
{
    return _unitPos;
}

void Man::SetUnitPosition(UnitPosition status)
{
    _unitPos = status;
}

void Man::SetVRHeadHeightStance(float headHeightMeters, bool enabled)
{
    if (!enabled || _isDead || !std::isfinite(headHeightMeters))
    {
        _vrHeadHeightStance = -1;
        return;
    }

    // Approximate the authored head heights of the three supported body
    // poses, then retain the closest pose. Small hysteresis keeps the
    // animation from chattering at the two boundaries while the stick is
    // moving smoothly.
    constexpr float lyingHeadHeight = 0.45f;
    constexpr float crouchedHeadHeight = 1.05f;
    constexpr float standingHeadHeight = 1.65f;
    constexpr float hysteresis = 0.08f;
    constexpr float lyingCrouchBoundary = (lyingHeadHeight + crouchedHeadHeight) * 0.5f;
    constexpr float crouchStandBoundary = (crouchedHeadHeight + standingHeadHeight) * 0.5f;

    if (_vrHeadHeightStance < 0)
    {
        _vrHeadHeightStance = headHeightMeters < lyingCrouchBoundary ? 0
                              : headHeightMeters < crouchStandBoundary ? 1
                                                                      : 2;
        return;
    }

    if (_vrHeadHeightStance == 0 && headHeightMeters > lyingCrouchBoundary + hysteresis)
        _vrHeadHeightStance = headHeightMeters > crouchStandBoundary + hysteresis ? 2 : 1;
    else if (_vrHeadHeightStance == 1)
    {
        if (headHeightMeters < lyingCrouchBoundary - hysteresis)
            _vrHeadHeightStance = 0;
        else if (headHeightMeters > crouchStandBoundary + hysteresis)
            _vrHeadHeightStance = 2;
    }
    else if (_vrHeadHeightStance == 2 && headHeightMeters < crouchStandBoundary - hysteresis)
    {
        _vrHeadHeightStance = headHeightMeters < lyingCrouchBoundary - hysteresis ? 0 : 1;
    }
}

void Man::ApplyAnimation(int level, RStringB move, float time)
{
    const ManType* type = Type();
    WeightInfo& weights = type->GetWeights();
    MoveId moveId = type->GetMoveId(move);
    AnimationRT* anim = type->GetAnimation(moveId);
    if (anim)
    {
        anim->Apply(weights, GetShape(), level, time);
    }
    BasicAnimation(level);
}

void Man::ApplyDeanimation(int level)
{
    BasicDeanimation(level);
}

float Man::GetAnimSpeed(RStringB move)
{
    const ManType* type = Type();
    MoveId moveId = type->GetMoveId(move);
    const MoveInfo* info = Type()->GetMoveInfo(moveId);
    if (info)
    {
        return info->GetSpeed();
    }
    return 1;
}

Vector3 Man::GetPilotPosition(CameraType camType) const
{
    const ManType* type = Type();
    int level = _shape->FindMemoryLevel();

    int selIndex = type->_pilotPoint;
    const NamedSelection& sel = _shape->Level(level)->NamedSel(selIndex);
    if (sel.Size() <= 0)
    {
        return VZero;
    }
    return AnimatePoint(level, sel[0]);
}

void Man::Animate(int level)
{
    const auto& xr = InputSubsystem::Instance().GetXRInputSource();
    const bool vrPlayerCamera = xr.active && !_isDead && GWorld && GWorld->CameraOn() == this &&
                                !GWorld->GetCameraScript() && !GWorld->GetCutEffect() &&
                                !GWorld->GetCameraEffect();
    const bool trackedRightHandAvailable =
        vrPlayerCamera && (GWorld->GetCameraType() == CamInternal || GWorld->GetCameraType() == CamGunner) &&
        xr.hands[1].active && xr.hands[1].gripPoseValid;
    if (!trackedRightHandAvailable)
        _vrRightHandPoseValidLatest = false;
    if (level >= 0 && level < MAX_LOD_LEVELS)
        _vrRightHandPoseValid[level] = false;

    Shape* shape = _shape->Level(level);
    if (!shape)
    {
        return;
    }
    const ManType* type = Type();

    // check for special case: animating one-point level
    if (shape->NPos() == 1)
    {
        // singular case
        shape->SaveOriginalPos();
        shape->SetPos(0) = AnimatePoint(level, 0);
        return;
    }
    MATRIX_4_ARRAY(matrix, 128);

    if (_primaryFactor > 0.01f)
    {
        AnimationRT* anim = type->GetAnimation(_primaryMove.id);
        if (anim)
        {
            anim->PrepareMatrices(matrix, _primaryTime, _primaryFactor);
        }
    }
    if (_primaryFactor < 0.99f)
    {
        AnimationRT* anim = type->GetAnimation(_secondaryMove.id);
        if (anim)
        {
            anim->PrepareMatrices(matrix, _secondaryTime, 1 - _primaryFactor);
        }
    }

    if (matrix.Size() > 0)
    {
        int memory = _shape->FindMemoryLevel();
        if (type->_headAxisPoint >= 0 && !_headTransIdent)
        {
            BLEND_ANIM(head);
            const BlendAnimSelections& headRes = GetHead(head);

            AnimationRT::CombineTransform(type->GetWeights(), _shape, memory, matrix, _headTrans, headRes.Data(),
                                          headRes.Size());
        }

        if (type->_aimingAxisPoint >= 0 && !_gunTransIdent)
        {
            BLEND_ANIM(aiming);
            const BlendAnimSelections& aimingRes = GetAiming(aiming);

            AnimationRT::CombineTransform(type->GetWeights(), _shape, memory, matrix, _gunTrans, aimingRes.Data(),
                                          aimingRes.Size());
        }

        // legs selection needs to be applied only to graphical lods
        if (_shape->Resolution(level) < 1000 || level == type->_insideView)
        {
            BLEND_ANIM(legs);
            const BlendAnimSelections& legsRes = GetLegs(legs);

            // apply legs selections
            AnimationRT::CombineTransform(type->GetWeights(), _shape, memory, matrix, _legTrans, legsRes.Data(),
                                          legsRes.Size());
        }

        // The CWR skeleton stores named sections rather than parent links.
        // Solve each arm from its animated shoulder/elbow/wrist pivots and
        // apply the result to the corresponding named bone matrices.
        if (level >= 0 && level < MAX_LOD_LEVELS && vrPlayerCamera &&
            (GWorld->GetCameraType() == CamInternal || GWorld->GetCameraType() == CamGunner) &&
            GScene && GScene->GetCamera() && type->GetSkeleton())
        {
            // Shadow preparation can invoke Animate before a shape has saved
            // its original vertex table. Save it before VR hand IK indexes
            // OrigPos; this is a no-op when the table is already valid.
            shape->SaveOriginalPos();
            if (!shape->OriginalPosValid())
                return;
            // OpenXR hand poses are expressed in the activation reference
            // space. Use World's saved pre-eye camera transform; the current
            // scene camera already includes this eye's HMD pose, which would
            // otherwise be applied a second time and make the arm differ per eye.
            const Matrix4& cameraAnchor = GWorld->GetStereoBaseCameraTransform();
            const Skeleton* skeleton = type->GetSkeleton();
            const char* shoulderNames[] = {"lrameno", "prameno"};
            const char* upperNames[] = {"lbiceps", "pbiceps"};
            const char* forearmNames[] = {"lloket", "ploket"};
            const char* handNames[] = {"lruka", "pruka"};
            struct JointPoints
            {
                int first = -1;
                int second = -1;
            };
            const auto selectionFor = [shape](const char* name) -> const NamedSelection* {
                const int selectionIndex = shape->FindNamedSel(name);
                if (selectionIndex < 0)
                    return nullptr;
                return &shape->NamedSel(selectionIndex);
            };
            // A named section is a fuzzy vertex set, not a joint. Find the
            // closest points where neighboring sections meet instead of
            // treating each section's file-order first vertex as a pivot.
            // Cache the result per LOD; original model positions are stable.
            if (level >= 0 && level < MAX_LOD_LEVELS && !_vrArmJointPointsReady[level])
            {
                for (int i = 0; i < 16; ++i)
                    _vrArmJointPoints[level][i] = -1;

                const auto closestBoundary = [shape, &selectionFor](const char* firstName,
                                                                      const char* secondName) {
                    JointPoints result;
                    const NamedSelection* first = selectionFor(firstName);
                    const NamedSelection* second = selectionFor(secondName);
                    if (!first || !second || first->Size() <= 0 || second->Size() <= 0)
                        return result;

                    float closestDistance2 = 1e30f;
                    for (int i = 0; i < first->Size(); ++i)
                    {
                        const int firstPoint = first->operator[](i);
                        if (first->Weight(i) == 0 || firstPoint < 0 || firstPoint >= shape->NPos())
                            continue;
                        const Vector3 firstPosition = shape->OrigPos(firstPoint);
                        for (int j = 0; j < second->Size(); ++j)
                        {
                            const int secondPoint = second->operator[](j);
                            if (second->Weight(j) == 0 || secondPoint < 0 || secondPoint >= shape->NPos())
                                continue;
                            const float distance2 = (firstPosition - shape->OrigPos(secondPoint)).SquareSize();
                            if (distance2 < closestDistance2)
                            {
                                closestDistance2 = distance2;
                                result = {firstPoint, secondPoint};
                            }
                        }
                    }
                    return result;
                };

                for (int hand = 0; hand < 2; ++hand)
                {
                    const int offset = hand * 8;
                    const JointPoints shoulderJoint = closestBoundary(shoulderNames[hand], upperNames[hand]);
                    const JointPoints elbowJoint = closestBoundary(upperNames[hand], forearmNames[hand]);
                    const JointPoints wristJoint = closestBoundary(forearmNames[hand], handNames[hand]);
                    const JointPoints shoulderRoot = closestBoundary("hrudnik", shoulderNames[hand]);
                    _vrArmJointPoints[level][offset + 0] = shoulderJoint.first;
                    _vrArmJointPoints[level][offset + 1] = shoulderJoint.second;
                    _vrArmJointPoints[level][offset + 2] = elbowJoint.first;
                    _vrArmJointPoints[level][offset + 3] = elbowJoint.second;
                    _vrArmJointPoints[level][offset + 4] = wristJoint.first;
                    _vrArmJointPoints[level][offset + 5] = wristJoint.second;
                    _vrArmJointPoints[level][offset + 6] = shoulderRoot.first;
                    _vrArmJointPoints[level][offset + 7] = shoulderRoot.second;
                }
                _vrArmJointPointsReady[level] = true;
            }
            const auto aimBoneAt = [&](int bone, int pivotPoint, int axisPoint, Vector3Val destination) {
                if (bone < 0 || bone >= matrix.Size() || pivotPoint < 0 || axisPoint < 0)
                    return;
                Matrix4& boneMatrix = matrix[bone];
                const Vector3 pivot = boneMatrix * shape->OrigPos(pivotPoint);
                Vector3 currentDirection = boneMatrix * shape->OrigPos(axisPoint) - pivot;
                Vector3 targetDirection = destination - pivot;
                if (currentDirection.SquareSize() < 0.000001f || targetDirection.SquareSize() < 0.000001f)
                    return;
                currentDirection.Normalize();
                targetDirection.Normalize();

                Vector3 currentUp = boneMatrix.DirectionUp();
                currentUp -= currentDirection * (currentUp * currentDirection);
                if (currentUp.SquareSize() < 0.000001f)
                    currentUp = VUp - currentDirection * (VUp * currentDirection);
                if (currentUp.SquareSize() < 0.000001f)
                    currentUp = VAside - currentDirection * (VAside * currentDirection);
                currentUp.Normalize();

                Vector3 targetUp = currentUp - targetDirection * (currentUp * targetDirection);
                if (targetUp.SquareSize() < 0.000001f)
                    targetUp = VUp - targetDirection * (VUp * targetDirection);
                // The target may be almost parallel to world up. In that
                // case the projected VUp fallback is also degenerate; use
                // the engine's lateral axis before normalizing the frame.
                if (targetUp.SquareSize() < 0.000001f)
                    targetUp = VAside - targetDirection * (VAside * targetDirection);
                targetUp.Normalize();

                Matrix3 currentFrame(MDirection, currentDirection, currentUp);
                Matrix3 targetFrame(MDirection, targetDirection, targetUp);
                Matrix3 delta = targetFrame * currentFrame.InverseRotation();
                boneMatrix.SetDirectionAndUp(delta * boneMatrix.Direction(), delta * boneMatrix.DirectionUp());
                const Vector3 pivotAfter = boneMatrix * shape->OrigPos(pivotPoint);
                boneMatrix.SetPosition(boneMatrix.Position() + pivot - pivotAfter);
            };

            for (int hand = 0; hand < 2; ++hand)
            {
                const XRHandInput& tracked = xr.hands[hand];
                const int shoulderBone = skeleton->FindBone(shoulderNames[hand]);
                const int upperBone = skeleton->FindBone(upperNames[hand]);
                const int forearmBone = skeleton->FindBone(forearmNames[hand]);
                const int handBone = skeleton->FindBone(handNames[hand]);
                if (!tracked.active || !tracked.gripPoseValid || shoulderBone < 0 || upperBone < 0 ||
                    forearmBone < 0 || handBone < 0 || shoulderBone >= matrix.Size() || upperBone >= matrix.Size() ||
                    forearmBone >= matrix.Size() || handBone >= matrix.Size())
                    continue;

                const int offset = hand * 8;
                const JointPoints shoulderJoint = {_vrArmJointPoints[level][offset + 0],
                                                   _vrArmJointPoints[level][offset + 1]};
                const JointPoints elbowJoint = {_vrArmJointPoints[level][offset + 2],
                                                _vrArmJointPoints[level][offset + 3]};
                const JointPoints wristJoint = {_vrArmJointPoints[level][offset + 4],
                                                _vrArmJointPoints[level][offset + 5]};
                const JointPoints shoulderRoot = {_vrArmJointPoints[level][offset + 6],
                                                  _vrArmJointPoints[level][offset + 7]};
                if (shoulderJoint.first < 0 || shoulderJoint.second < 0 || elbowJoint.first < 0 ||
                    elbowJoint.second < 0 || wristJoint.first < 0 || wristJoint.second < 0)
                    continue;

                const Vector3 trackedLocal(tracked.gripPosition[0], tracked.gripPosition[1],
                                           tracked.gripPosition[2]);
                const Vector3 trackedWorld = cameraAnchor.FastTransform(trackedLocal);
                Vector3 target = PositionWorldToModel(trackedWorld);

                const Vector3 shoulder = matrix[upperBone] * shape->OrigPos(shoulderJoint.second);
                const Vector3 elbow = matrix[forearmBone] * shape->OrigPos(elbowJoint.second);
                const Vector3 wrist = matrix[handBone] * shape->OrigPos(wristJoint.second);
                const float upperLength = sqrt((elbow - shoulder).SquareSize());
                const float forearmLength = sqrt((wrist - elbow).SquareSize());
                if (upperLength < 0.05f || forearmLength < 0.05f || upperLength > 1.0f || forearmLength > 1.0f)
                    continue;

                Vector3 shoulderToHand = target - shoulder;
                float handDistance = sqrt(shoulderToHand.SquareSize());
                if (handDistance < 0.0001f)
                {
                    shoulderToHand = wrist - shoulder;
                    handDistance = sqrt(shoulderToHand.SquareSize());
                }
                if (handDistance < 0.0001f)
                    continue;
                const Vector3 armAxis = shoulderToHand / handDistance;
                const float minReach = fabs(upperLength - forearmLength) + 0.01f;
                const float maxReach = std::max(minReach, upperLength + forearmLength - 0.01f);
                handDistance = std::clamp(handDistance, minReach, maxReach);
                target = shoulder + armAxis * handDistance;

                Vector3 bendDirection = elbow - (shoulder + armAxis * ((elbow - shoulder) * armAxis));
                if (bendDirection.SquareSize() < 0.0001f)
                {
                    bendDirection = DirectionWorldToModel(cameraAnchor.Rotate(VAside));
                    bendDirection -= armAxis * (bendDirection * armAxis);
                }
                if (bendDirection.SquareSize() < 0.0001f)
                {
                    bendDirection = VUp - armAxis * (VUp * armAxis);
                }
                bendDirection.Normalize();
                const float along = (upperLength * upperLength - forearmLength * forearmLength +
                                     handDistance * handDistance) / (2.0f * handDistance);
                const float height = sqrt(std::max(0.0f, upperLength * upperLength - along * along));
                const Vector3 elbowTarget = shoulder + armAxis * along + bendDirection * height;

                // Solve each section around actual neighboring-section seam
                // vertices. Keeping the shoulder's torso seam anchored avoids
                // pulling the whole shoulder toward the elbow target. The
                // named sections are independent transforms, so explicitly
                // move the forearm's elbow seam to the solved upper-arm elbow
                // before rotating it. Otherwise its pivot stays at the
                // animated elbow and the forearm visibly separates from the
                // upper arm as the tracked wrist moves.
                if (shoulderRoot.first >= 0 && shoulderRoot.second >= 0)
                    aimBoneAt(shoulderBone, shoulderRoot.second, shoulderJoint.first, shoulder);
                aimBoneAt(upperBone, shoulderJoint.second, elbowJoint.first, elbowTarget);
                const Vector3 forearmPivot = matrix[forearmBone] * shape->OrigPos(elbowJoint.second);
                matrix[forearmBone].SetPosition(matrix[forearmBone].Position() + elbowTarget - forearmPivot);
                aimBoneAt(forearmBone, elbowJoint.second, wristJoint.first, target);

                Matrix4& handMatrix = matrix[handBone];
                const Matrix4 animatedHand = handMatrix;
                const Vector3 controllerForward = cameraAnchor.Rotate(
                    VR::RotateVectorByQuaternion(tracked.gripOrientation, Vector3(0.0f, 0.0f, 1.0f)));
                const Vector3 controllerUp = cameraAnchor.Rotate(
                    VR::RotateVectorByQuaternion(tracked.gripOrientation, Vector3(0.0f, 1.0f, 0.0f)));
                Vector3 forwardWorld = controllerForward;
                Vector3 upWorld = controllerUp;
                if (hand == 1)
                {
                    // Restore the previously tested pruka correction: roll
                    // around the controller-forward axis while keeping the
                    // barrel direction unchanged. The later 90-degree pitch
                    // made the in-game hand/gun point down and sideways.
                    upWorld = -controllerUp;
                }
                handMatrix.SetDirectionAndUp(DirectionWorldToModel(forwardWorld), DirectionWorldToModel(upWorld));
                const Vector3 orientedCurrent = handMatrix * shape->OrigPos(wristJoint.second);
                const Vector3 handTargetOffset = target - orientedCurrent;
                handMatrix.SetPosition(handMatrix.Position() + handTargetOffset);
                if (hand == 1)
                {
                    if (level >= 0 && level < MAX_LOD_LEVELS)
                    {
                        _vrRightHandDelta[level] = handMatrix * animatedHand.InverseScaled();
                        _vrRightHandPoseValid[level] = true;
                        _vrRightHandDeltaLatest = _vrRightHandDelta[level];
                        _vrRightHandPoseValidLatest = true;
                        const WeaponType* selectedWeapon = nullptr;
                        if (_currentWeapon >= 0 && _currentWeapon < NMagazineSlots())
                            selectedWeapon = GetMagazineSlot(_currentWeapon)._weapon;
                        const bool selectedWeaponInHand = selectedWeapon && IsSelectedWeaponInHand();
                        const bool selectedSecondary = selectedWeaponInHand &&
                                                       (selectedWeapon->_weaponType & MaskSlotSecondary) &&
                                                       !(selectedWeapon->_weaponType & MaskSlotPrimary);
                        const bool selectedPrimary = selectedWeaponInHand &&
                                                     (selectedWeapon->_weaponType & MaskSlotPrimary) &&
                                                     !selectedSecondary;
                        if (selectedPrimary && type->_gunMatIndex >= 0 && type->_gunMatIndex < matrix.Size())
                            matrix[type->_gunMatIndex] = _vrRightHandDelta[level] * matrix[type->_gunMatIndex];
                        if (selectedSecondary && type->_rpgMatIndex >= 0 && type->_rpgMatIndex < matrix.Size())
                        {
                            matrix[type->_rpgMatIndex] = _vrRightHandDelta[level] * matrix[type->_rpgMatIndex];
                        }

                        // Head-based irons/scope mode keeps the overlay at the
                        // eye center and temporarily turns the rendered gun to
                        // the HMD view direction. Without optics, the next
                        // animated frame returns to the tracked-hand pose.
                        if (selectedWeaponInHand && USER_CONFIG.vrOpticsAimMode == 1 && !BinocularSelected() &&
                            xr.active && GWorld &&
                            GWorld->CameraOn() == this &&
                            GWorld->GetCameraType() == CamGunner && GScene && GScene->GetCamera())
                        {
                            int weaponMatrixIndex = type->_gunMatIndex;
                            if (_currentWeapon >= 0 && _currentWeapon < NMagazineSlots())
                            {
                                const WeaponType* selectedWeapon = GetMagazineSlot(_currentWeapon)._weapon;
                                if (selectedWeapon && (selectedWeapon->_weaponType & MaskSlotSecondary) &&
                                    !(selectedWeapon->_weaponType & MaskSlotPrimary) && type->_rpgMatIndex >= 0)
                                    weaponMatrixIndex = type->_rpgMatIndex;
                            }
                            if (weaponMatrixIndex >= 0 && weaponMatrixIndex < matrix.Size())
                            {
                                if (_currentWeapon >= 0 && _currentWeapon < NMagazineSlots())
                                {
                                    const MuzzleType* muzzle = GetMagazineSlot(_currentWeapon)._muzzle;
                                    if (muzzle)
                                    {
                                        AlignWeaponMuzzle(
                                            matrix[weaponMatrixIndex], muzzle->_muzzleDir,
                                            DirectionWorldToModel(GScene->GetCamera()->Direction()),
                                            DirectionWorldToModel(GScene->GetCamera()->DirectionUp()));
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        // Keep only a live local player's head section aligned with the HMD.
        // A dead body and any scripted/cutscene camera must remain in its
        // authored animation instead of following the tracked headset.
        if (USER_CONFIG.vrHeadHeightControl && xr.active && !_isDead && IsLocal() && GWorld &&
            GWorld->CameraOn() == this && GWorld->GetCameraType() == CamInternal &&
            !GWorld->GetCameraScript() && !GWorld->GetCutEffect() && !GWorld->GetCameraEffect() && GScene &&
            GScene->GetCamera() && type->GetSkeleton())
        {
            const int headBone = type->GetSkeleton()->FindBone("hlava");
            const int headSelectionIndex = shape->FindNamedSel("hlava");
            if (headBone >= 0 && headBone < matrix.Size() && headSelectionIndex >= 0)
            {
                const NamedSelection& selection = shape->NamedSel(headSelectionIndex);
                if (selection.Size() > 0)
                {
                    const int point = selection[0];
                    if (point >= 0 && point < shape->NPos())
                    {
                        Vector3 target = PositionWorldToModel(GScene->GetCamera()->Position());
                        Matrix4& head = matrix[headBone];
                        Vector3 offset = target - head * shape->OrigPos(point);
                        head.SetPosition(head.Position() + offset);
                    }
                }
            }
        }

        // A locally restrained live character reaches toward the grab point.
        // CWR has named arm sections but no usable parent chain, so rotate the
        // upper arm and forearm independently toward the target and place the
        // wrist at it. This is a per-Man two-segment approximation.
        if (_vrGrabTargetActive && !_isDead && type->GetSkeleton())
        {
            const char* upperName = _vrGrabTargetRightHand ? "pbiceps" : "lbiceps";
            const char* forearmName = _vrGrabTargetRightHand ? "ploket" : "lloket";
            const char* handName = _vrGrabTargetRightHand ? "pruka" : "lruka";
            const char* chainNames[] = {upperName, forearmName};
            const Vector3 target = PositionWorldToModel(_vrGrabTargetWorld);
            for (const char* chainName : chainNames)
            {
                const int bone = type->GetSkeleton()->FindBone(chainName);
                const int selectionIndex = shape->FindNamedSel(chainName);
                if (bone < 0 || bone >= matrix.Size() || selectionIndex < 0)
                    continue;
                const NamedSelection& selection = shape->NamedSel(selectionIndex);
                if (selection.Size() <= 0)
                    continue;
                const int point = selection[0];
                if (point < 0 || point >= shape->NPos())
                    continue;
                Matrix4& segment = matrix[bone];
                const Vector3 pivot = segment * shape->OrigPos(point);
                Vector3 toward = target - pivot;
                if (toward.SquareSize() < 0.000001f)
                    continue;
                toward.Normalize();
                segment.SetDirectionAndUp(toward, Vector3(0, 1, 0));
                const Vector3 pivotAfter = segment * shape->OrigPos(point);
                segment.SetPosition(segment.Position() + (pivot - pivotAfter));
            }

            const int handBone = type->GetSkeleton()->FindBone(handName);
            const int handSelectionIndex = shape->FindNamedSel(handName);
            if (handBone >= 0 && handBone < matrix.Size() && handSelectionIndex >= 0)
            {
                const NamedSelection& selection = shape->NamedSel(handSelectionIndex);
                if (selection.Size() > 0)
                {
                    const int point = selection[0];
                    if (point >= 0 && point < shape->NPos())
                    {
                        Matrix4& hand = matrix[handBone];
                        Vector3 offset = target - hand * shape->OrigPos(point);
                        const float maxOffset = 0.75f;
                        if (offset.SquareSize() > maxOffset * maxOffset)
                            offset *= maxOffset / sqrt(offset.SquareSize());
                        hand.SetPosition(hand.Position() + offset);
                    }
                }
            }
        }

        AnimationRT::ApplyMatrices(type->GetWeights(), _shape, level, matrix);
    }

    BasicAnimation(level);
}

void Man::Deanimate(int level)
{
    Shape* shape = _shape->Level(level);
    if (!shape)
    {
        return;
    }
    if (shape->NPos() == 1)
    {
        return;
    }

    BasicDeanimation(level);
}

DEFINE_FAST_ALLOCATOR(ActionMap)

template <>
const EnumName* Foundation::GetEnumNames(ManAction action)
{
    static const EnumName ManActionNames[] = {
#define ACTION(x) EnumName(ManAct##x, #x),
#include <Poseidon/World/Entities/Infantry/ManActions.hpp>
#undef ACTION
        EnumName()};
    return ManActionNames;
}

ActionMap::ActionMap(const ActionMapName& name)
{
    _name = name;
    const ParamEntry& e = *_name.entry;

    _turnSpeed = e >> "turnSpeed";
    _upDegree = e >> "upDegree";
    _limitFast = e >> "limitFast";

#define ACTION(x) _actions[ManAct##x] = _name.motion->GetMoveId(e >> #x);
#include <Poseidon/World/Entities/Infantry/ManActions.hpp>
#undef ACTION
}

MovesType::MovesType(const MovesTypeName& name)
{
    _name = name;

    _moves.Realloc(_name.motionType->MoveIdN());
    _moves.Resize(_name.motionType->MoveIdN());

    const ParamEntry& moves = _name.motionType->GetEntry();
    const ParamEntry& states = moves >> "States";

    const ParamEntry* statesExt = moves.FindEntry("StatesExt");

    // load appropriate skeleton?
    WeightInfoName wname;
    wname.shape = _name.shape;
    wname.skeleton = _name.motionType->GetSkeleton();

    LODShapeWithShadow* shape = _name.shape;
    _weights = WeigthBank.New(wname);
    for (int i = 0; i < _moves.Size(); i++)
    {
        MoveId id = MoveId(i);
        RStringB moveName = _name.motionType->GetMoveName(id);
        if (!states.FindEntry(moveName))
        {
            continue;
        }
        const ParamEntry* entry = &(states >> moveName);
        if (statesExt)
        {
            const ParamEntry* entryExt = statesExt->FindEntry(moveName);
            if (entryExt)
            {
                entry = entryExt;
            }
        }
        MoveInfo& moveI = _moves[i];
        moveI = MoveInfo(_name.motionType, *entry);

        AnimationRT* anim = moveI;
        if (anim)
        {
            _name.motionType->GetSkeleton()->Prepare(shape, GetWeights());
            anim->SetLooped((*entry) >> "looped");
        }
    }
}

MovesType::~MovesType() = default;

DynEnum GActionVehNames;

void ManCompact()
{
    MovesTypes.Compact();
}

} // namespace Poseidon
void ManCleanUp()
{
    using namespace Poseidon;
    AnimationRTBank.Clear();
    WeigthBank.Clear();
    MovesTypes.Clear();
}
namespace Poseidon
{

BlendAnimSelections::BlendAnimSelections() = default;

static int CompBlendAnim(const BlendAnimInfo* i1, const BlendAnimInfo* i2)
{
    return i1->matrixIndex - i2->matrixIndex;
}

void BlendAnimSelections::Load(Skeleton* skelet, const ParamEntry& cfg)
{
    Clear();
    Realloc(cfg.GetSize() / 2);
    for (int i = 0; i < cfg.GetSize() - 1; i += 2)
    {
        RStringB name = cfg[i];
        float factor = cfg[i + 1];
        BlendAnimInfo& info = Set(Add());
        int index = skelet->FindBone(name);
        info.matrixIndex = index;
        info.factor = factor;
    }
    // sort by matrix index
    QSort(Data(), Size(), CompBlendAnim);
}

void BlendAnimSelections::AddOther(const BlendAnimSelections& src, float factor)
{
    // both arrays are sorted by matrixIndex; process the lower one each step to stay in sync
    int i = 0, srcI = 0;

    while (i < Size() && srcI < src.Size())
    {
        BlendAnimInfo& info = Set(i);
        const BlendAnimInfo& srcInfo = src.Get(srcI);
        if (info.matrixIndex == srcInfo.matrixIndex)
        {
            info.factor += srcInfo.factor * factor;
            i++;
            srcI++;
        }
        else if (info.matrixIndex > srcInfo.matrixIndex)
        {
            BlendAnimInfo& set = Set(Add());
            set.matrixIndex = srcInfo.matrixIndex;
            set.factor = srcInfo.factor * factor;
            srcI++;
        }
        else
        {
            i++;
        }
    }
    for (; srcI < src.Size(); srcI++)
    {
        const BlendAnimInfo& srcInfo = src.Get(srcI);
        BlendAnimInfo& set = Set(Add());
        set.matrixIndex = srcInfo.matrixIndex;
        set.factor = srcInfo.factor * factor;
    }
}

BlendAnimType::BlendAnimType(const BlendAnimTypeName& name)
{
    _name = name;
    Load(name.motion->GetSkeleton(), *name.cfg);
}

MoveInfo::MoveInfo(MotionType* motion, const ParamEntry& entry)
{
    _motion = motion;

    const ParamEntry& actionMaps = motion->GetEntry() >> "Actions";
    const ParamEntry& blendAnimTypes = motion->GetEntry() >> "BlendAnims";

    motion->InitNoActions(&(actionMaps >> "NoActions"));

    RStringB file = entry >> "file";
    if (file.GetLength() > 0)
    {
        AnimationRTName name;
        name.name = GetAnimationName(file);
        name.skeleton = motion->GetSkeleton();

        bool preload = entry >> "preload";
        _move = AnimationRTBank.New(name);
        if (preload)
        {
            _move->AddPreloadCount();
        }
    }
    RStringB actionsName = entry >> "Actions";
    _actions = motion->NewActionMap(&(actionMaps >> actionsName));
    _disableWeapons = entry >> "disableWeapons";
    _disableWeaponsLong = entry >> "disableWeaponsLong";
    _enableOptics = entry >> "enableOptics";
    _showWeaponAim = entry >> "showWeaponAim";
    _enableMissile = entry >> "enableMissile";
    _enableBinocular = entry >> "enableBinocular";

    _showItemInHand = entry >> "showItemInHand";
    _showItemInRightHand = entry >> "showItemInRightHand";
    _showHandGun = entry >> "showHandGun";

    _onLandBeg = entry >> "onLandBeg";
    _onLandEnd = entry >> "onLandEnd";
    _onLadder = entry >> "onLadder";

    _speed = entry >> "speed";
    if (_speed < 0)
    {
        _speed = -1 / _speed;
    }
    _duty = entry >> "duty";
    _soundEnabled = entry >> "soundEnabled";

    _soundOverride = entry >> "soundOverride"; // default - no override
    _soundEdge1 = entry >> "soundEdge1";       // default - no override
    _soundEdge2 = entry >> "soundEdge2";       // default - no override

    _relSpeedMin = entry >> "relSpeedMin";
    _relSpeedMax = entry >> "relSpeedMax";
    RStringB aimingName = entry >> "aiming";
    RStringB legsName = entry >> "legs";
    RStringB headName = entry >> "head";
    _aiming = motion->NewBlendAnimType(blendAnimTypes >> aimingName);
    _legs = motion->NewBlendAnimType(blendAnimTypes >> legsName);
    _head = motion->NewBlendAnimType(blendAnimTypes >> headName);

    _equivalentTo = motion->GetMoveId(entry >> "equivalentTo");
    _variantAfterMin = (entry >> "variantAfter")[0];
    _variantAfterMid = (entry >> "variantAfter")[1];
    _variantAfterMax = (entry >> "variantAfter")[2];
    _interpolSpeed = entry >> "interpolationSpeed";
    _interpolRestart = entry >> "interpolationRestart";

    _limitGunMovement = entry >> "limitGunMovement";

    _terminal = entry >> "terminal"; // all movement stops here

    _aimPrecision = entry >> "aimPrecision";

    _visibleSize = entry >> "visibleSize";

    LoadVariants(_variantsPlayer, nullptr, entry >> "variantsPlayer");
    LoadVariants(_variantsAI, &_variantsPlayer, entry >> "variantsAI");
}

void MoveInfo::LoadVariants(AutoArray<MoveVariant>& vars, AutoArray<MoveVariant>* defaultVars,
                            const ParamEntry& cfg) const
{
    // check first name
    // if the array is {""}, use default variants (if any)
    if (cfg.GetSize() == 1)
    {
        RStringB single = cfg[0];
        if (single.GetLength() == 0)
        {
            if (defaultVars)
            {
                vars = *defaultVars;
                return;
            }
            else
            {
                RptF("No default vars in %s", (const char*)cfg.GetContext());
                return;
            }
        }
    }

    float totalP = 0;
    for (int i = 0; i < cfg.GetSize(); i += 2)
    {
        RStringB name = cfg[i];
        float prop = i + 1 < cfg.GetSize() ? cfg[i + 1] : 1 - totalP;
        MoveVariant& var = vars[vars.Add()];
        var._move = _motion->GetMoveId(name);
        var._probab = prop;
        totalP += prop;
    }
}

MoveId MoveInfo::RandomVariant(const AutoArray<MoveVariant>& vars, float rnd) const
{
    int i = 0;
    for (; i < vars.Size(); i++)
    {
        float prop = vars[i]._probab;
        rnd -= prop;
        if (rnd <= 0)
        {
            break;
        }
    }
    if (i >= vars.Size())
    {
        return MoveIdNone;
    }
    return vars[i]._move;
}

float MoveInfo::GetVariantAfter() const
{
    return GRandGen.Gauss(_variantAfterMin, _variantAfterMid, _variantAfterMax);
}

MoveId MoveInfo::RandomVariantPlayer() const
{
    float rnd = GRandGen.RandomValue();
    return RandomVariant(_variantsPlayer, rnd);
}

MoveId MoveInfo::RandomVariantAI() const
{
    float rnd = GRandGen.RandomValue();
    return RandomVariant(_variantsAI, rnd);
}

ManType::ManType(const ParamEntry* param) : VehicleType(param)
{
    _scopeLevel = 1;
}

void ManType::Load(const ParamEntry& par)
{
    base::Load(par);

    _lightPos = VZero;
    _lightDir = VZero;

    _isMan = par >> "isMan";
    _minGunElev = (float)(par >> "minGunElev") * (H_PI / 180);
    _maxGunElev = (float)(par >> "maxGunElev") * (H_PI / 180);
    _minGunTurn = (float)(par >> "minGunTurn") * (H_PI / 180);
    _maxGunTurn = (float)(par >> "maxGunTurn") * (H_PI / 180);
    _minGunTurnAI = (float)(par >> "minGunTurnAI") * (H_PI / 180);
    _maxGunTurnAI = (float)(par >> "maxGunTurnAI") * (H_PI / 180);

    // trieder fixed to ±30°/±60° — not config-driven
    _minTriedrElev = -30 * (H_PI / 180);
    _maxTriedrElev = +60 * (H_PI / 180);
    _minTriedrTurn = -30 * (H_PI / 180);
    _maxTriedrTurn = +30 * (H_PI / 180);

    _minHeadTurnAI = (float)(par >> "minHeadTurnAI") * (H_PI / 180);
    _maxHeadTurnAI = (float)(par >> "maxHeadTurnAI") * (H_PI / 180);

    _canHideBodies = par >> "canHideBodies";
    _canDeactivateMines = par >> "canDeactivateMines";

    _head.Load(par);

    _hitSound.Load(par, "hitSounds");

    GetValue(_addSound, par >> "additionalSound");

    _woman = false;
    const ParamEntry* entry = par.FindEntry("woman");
    if (entry)
    {
        _woman = *entry;
    }
}

void ManType::InitShape()
{
    _scopeLevel = 2;

    base::InitShape();

    const ParamEntry& par = *_par;

    for (int l = 0; l < MAX_LOD_LEVELS; l++)
    {
        _nvGogglesProxyIndex[l] = -1;
        if (l >= _shape->NLevels())
        {
            continue;
        }
        Shape* shape = _shape->Level(l);
        if (!shape)
        {
            continue;
        }
        for (int p = 0; p < shape->NProxies(); p++)
        {
            const ProxyObject& po = shape->Proxy(p);
            if (strcmpi(po.name, "nvg_proxy"))
            {
                continue;
            }
            _nvGogglesProxyIndex[l] = p;
            break;
        }
    }

    Shape* mem = _shape->MemoryLevel();
    PoseidonAssert(mem);

    _cameraPoint = mem ? mem->PointIndex("zamerny") : -1;
    _pilotPoint = mem ? mem->FindNamedSel("pilot") : -1;

    _gunPosIndex = mem ? mem->PointIndex("usti hlavne") : -1;
    _gunEndIndex = mem ? mem->PointIndex("konec hlavne") : -1;

    WoundInfo woundInfo;
    woundInfo.LoadAndRegister(_shape, par >> "wounds");
    _headWound.Init(_shape, woundInfo, "head injury", nullptr);
    _bodyWound.Init(_shape, woundInfo, "body injury", nullptr);
    _lArmWound.Init(_shape, woundInfo, "l arm injury", nullptr);
    _rArmWound.Init(_shape, woundInfo, "r arm injury", "p arm injury");
    _lLegWound.Init(_shape, woundInfo, "l leg injury", nullptr);
    _rLegWound.Init(_shape, woundInfo, "r leg injury", "p leg injury");

    _head.InitShape(par, _shape);

    _headHide.Init(_shape, "hlava", nullptr);
    _neckHide.Init(_shape, "krk", nullptr);

    _lightPos = _shape->MemoryPoint("L svetlo");
    _lightDir = _shape->MemoryPoint("konec L svetla") - _lightPos;
    _lightDir.Normalize();

    _insideView = 0;
    _gunnerView = 0;

    _stepLIndex = mem ? mem->PointIndex("stopaL") : -1;
    _stepRIndex = mem ? mem->PointIndex("stopaP") : -1;

    _aimPoint = -1;
    _aimingAxisPoint = -1;
    _headAxisPoint = -1;
    if (mem)
    {
        _aimPoint = mem->PointIndex("zamerny");
        if (_aimPoint < 0)
        {
            LOG_DEBUG(Physics, "No aim point in {}", (const char*)GetName());
        }
        _aimingAxisPoint = mem->PointIndex("osa mireni");
        _headAxisPoint = mem->PointIndex("osa otaceni");
        if (_headAxisPoint < 0)
        {
            _headAxisPoint = _aimingAxisPoint;
        }
    }

    int level;
    level = _shape->FindSpecLevel(VIEW_PILOT);
    if (level >= 0)
    {
        _insideView = level;
        Shape* shape = _shape->LevelOpaque(level);
        shape->MakeCockpit();
    }
    level = _shape->FindSpecLevel(VIEW_GUNNER);
    if (level >= 0)
    {
        _gunnerView = level;
        Shape* shape = _shape->LevelOpaque(level);
        shape->MakeCockpit();
    }

    RStringB moveName = par >> "Moves";
    const ParamEntry& moves = Pars >> moveName;
    MotionType::Load(moves);

    MovesTypeName name;
    name.shape = _shape;
    name.motionType = this;
    _moveType = MovesTypes.New(name);

    if (_isMan)
    {
        _gunMatIndex = _moveType->GetSkeleton()->FindBone("zbran");
        _rpgMatIndex = _moveType->GetSkeleton()->FindBone("roura");
        _handMatIndex = _moveType->GetSkeleton()->FindBone("lruka");
        _rightHandMatIndex = _moveType->GetSkeleton()->FindBone("pruka");
        if (_gunMatIndex < 0)
        {
            LOG_ERROR(Physics, "Bone 'zbran' not found in {}", (const char*)_shape->GetName());
        }
        if (_rpgMatIndex < 0)
        {
            LOG_ERROR(Physics, "Bone 'roura' not found in {}", (const char*)_shape->GetName());
        }
        if (_handMatIndex < 0)
        {
            LOG_ERROR(Physics, "Bone 'lruka' not found in {}", (const char*)_shape->GetName());
        }
        if (_rightHandMatIndex < 0)
        {
            LOG_ERROR(Physics, "Bone 'pruka' not found in {}", (const char*)_shape->GetName());
        }
    }
    else
    {
        _gunMatIndex = -1;
        _rpgMatIndex = -1;
        _handMatIndex = -1;
        _rightHandMatIndex = -1;
    }

    // Note: search proxies in memory level instead of MemoryLevel()
    Shape* proxyContainer = _shape->MemoryLevel();
    _priWeaponIndex = -1; // index of corresponding proxy
    _secWeaponIndex = -1;
    _handGunIndex = -1;
    if (proxyContainer)
    {
        for (int i = 0; i < proxyContainer->NProxies(); i++)
        {
            const ProxyObject& proxy = proxyContainer->Proxy(i);
            if (dyn_cast<ProxySecWeapon, Object>(proxy.obj))
            {
                _secWeaponIndex = i;
            }
            else if (dyn_cast<ProxyHandGun, Object>(proxy.obj))
            {
                _handGunIndex = i;
            }
            else if (dyn_cast<ProxyWeapon, Object>(proxy.obj))
            {
                _priWeaponIndex = i;
            }
        }
    }

    int headIndex = GetSkeleton()->FindBone("hlava");
    if (headIndex >= 0)
    {
        _headOnlyWeight.Add(AnimationRTPair(headIndex, 1));
    }
    else
    {
        if (_isMan)
        {
            LOG_ERROR(Physics, "Bone 'hlava' not found in {}", (const char*)_shape->GetName());
        }
    }

    DEF_HIT(_shape, _headHit, "hlava", nullptr, GetArmor() * (float)(par >> "armorHead"));
    DEF_HIT(_shape, _bodyHit, "telo", nullptr, GetArmor() * (float)(par >> "armorBody"));
    DEF_HIT(_shape, _handsHit, "ruce", nullptr, GetArmor() * (float)(par >> "armorHands"));
    DEF_HIT(_shape, _legsHit, "nohy", nullptr, GetArmor() * (float)(par >> "armorLegs"));
}

void ManType::DeinitShape()
{
    _headWound.Unload();
    _bodyWound.Unload();
    _lArmWound.Unload();
    _rArmWound.Unload();
    _lLegWound.Unload();
    _rLegWound.Unload();

    MotionType::Unload();
    _moveType = nullptr;
    // Note: compact MovesTypes bank
}

ActionMap* ManType::GetActionMap(MoveId move) const
{
    ActionMap* map = _moveType->GetActionMap(move);
    if (!map)
    {
        map = MotionType::GetNoActions();
    }
    return map;
}

} // namespace Poseidon
