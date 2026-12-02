#include <TiltedOnlinePCH.h>

#include <Services/RideService.h>

#include <Services/OverlayService.h>
#include <Services/PapyrusService.h>
#include <Services/PartyService.h>
#include <Services/TransportService.h>
#include <World.h>

#include <Components.h>
#include <Events/DisconnectedEvent.h>
#include <Events/UpdateEvent.h>
#include <Messages/NotifyRide.h>
#include <Messages/RideRequest.h>

#include <AI/AIProcess.h>
#include <Camera/PlayerCamera.h>
#include <AI/Movement/PlayerControls.h>
#include <Games/ActorExtension.h>
#include <Havok/bhkCharacterController.h>
#include <Interface/UI.h>
#include <NetImmerse/NiNode.h>
#include <PlayerCharacter.h>

#include <atomic>
#include <cstring>
#include <unordered_map>
#include <unordered_set>

extern thread_local bool g_forceAnimation;

namespace
{
// Where the passenger sits: kSeatBack behind the driver (towards the horse's tail), kSeatUp higher. Without the
// driver's skeleton, the hips go kSeatHipHeight above the horse's feet (a rider's hips are about that high).
constexpr float kSeatBack = 45.f;
constexpr float kSeatUp = 0.f;
constexpr float kSeatHipHeight = 125.f;
// Cart idle only: it moves the body off the actor's position (up, and sideways: it's the cart bench's idle), so the
// actor is placed so that the hips, not the feet, land on the seat. Until the skeleton tells, assume this; a measured
// offset further than kMaxHipOffset from the feet is ignored.
constexpr float kDefaultHipUp = 70.f;
constexpr float kMaxHipOffset = 250.f;
// How fast the measured offsets (hips, body yaw, the horse's late move) follow the skeleton, per frame.
constexpr float kHipOffsetSmoothing = 0.2f;
constexpr float kIdleYawSmoothing = 0.1f;
constexpr float kLateMoveSmoothing = 0.3f;
constexpr float kDriverLocalSmoothing = 0.02f;
// A horse that moves further than this between two frames teleported (a load, a correction): no prediction then.
constexpr float kMaxLateMove = 80.f;
constexpr const char* kHipNode = "NPC Pelvis [Pelv]";
constexpr const char* kLeftThighNode = "NPC L Thigh [LThg]";
constexpr const char* kRightThighNode = "NPC R Thigh [RThg]";
// The pose drops out of the seat when the pelvis moves this far from its seated height for kPoseLostGrace.
constexpr float kPoseLostHeight = 30.f;
constexpr auto kPoseSettle = 1s;
constexpr auto kPoseLostGrace = 1s;
// The horse's (and its rider's) behavior graph walks, trots and gallops on "moveStart" and stops on "moveStop": the
// horse's speed in game units per second (the "Speed" graph variable) at which they're sent.
constexpr float kMoveStartSpeed = 20.f;
constexpr float kMoveStopSpeed = 8.f;
constexpr auto kStatsInterval = 3s;
// "IsSprinting" has to hold this long before sprinting starts or stops (it flickers for a frame now and then).
constexpr auto kSprintHold = 150ms;
// Longer than the mount animation (Paired_Mount.hkx, about 2.5 s).
constexpr auto kMountAnimationLength = 4s;
// While seated, the passenger's character controller doesn't collide with other characters (it would shove the horse
// along), and the horse can't be pushed. Restored when they part.
constexpr uint32_t kPassengerFlags = bhkCharacterController::kNoCharacterCollisions | bhkCharacterController::kNotPushable;
constexpr uint32_t kMountFlags = bhkCharacterController::kNotPushable;
// Where the passenger lands when they get off: beside the horse, on its left (the side riders get off on).
constexpr float kDismountSide = 90.f;
// The sitting pose: the humanoid behavior graph's own horse-riding state (what loading a save on horseback uses), so the
// passenger sits astride facing the horse's head and rides with the same walk/trot/gallop animations as the driver.
// If the graph refuses it, the cart passengers' seated loop (Helgen, carriages) instead, turned to face forward.
constexpr const char* kRiderSitEvent = "HorseEnterInstant";
constexpr const char* kCartSitEvent = "IdleCartTravelPlayerEnterInstant";
// Leaving the riding state, then back to the default state.
constexpr const char* kRiderStandEvent = "HorseExitOut";
constexpr const char* kStandEvent = "IdleForceDefaultState";
// The driver's riding-state variables, copied to the passenger every frame so that both play the same animation.
constexpr const char* kRiderFloatVariables[] = {"Speed", "Direction", "TurnDelta", "HorseSpeedSampled"};
constexpr const char* kRiderIntVariables[] = {"iSyncIdleLocomotion", "iSyncForwardState", "iSyncTurnDirection", "iSyncSprintState"};
constexpr const char* kRiderBoolVariables[] = {"IsSprinting", "IsMoving"};
// Getting on: the rider's own mount animation can't be used (played without the horse's half, it crouches and drops
// into the riding state after about 0.6 s, the body sprawled across the horse meanwhile). So the passenger steps to the
// horse's left side standing (kClimbStepLength, turning to face where the horse faces), then, in the riding pose, is
// lifted from there onto the seat (kClimbRiseLength): up first, then over the horse's back, along a small arc
// (kClimbArc), the pelvis starting where it was while standing.
// Getting off: the vanilla dismount clip, from the seat down to beside the horse. kLeaveMove: the part of the clip
// (0..1) during which the body is carried across.
constexpr const char* kDismountEvent = "HorseExit";
constexpr const char* kMountEvent = "HorseEnter";
// Getting on with the game's mount clip (Paired_Mount.hkx, 1.67 s, no root motion): it starts standing beside the
// horse's left flank, facing it (kMountClipYaw from the horse's heading), and its last pose has the pelvis
// kMountClipPelvis from the clip's root (forward, right, up in the root's axes), on the saddle, the body turned to
// face the horse's head. The graph drops into the riding state by itself about 1.53 s in; kMountSwitch: when we do
// that ourselves (the last pose holds from about 1.3 s). Measured in game.
constexpr float kMountClipYaw = 1.5707963f;
const NiPoint3 kMountClipPelvis{glm::vec3(67.f, -4.f, 134.f)};
constexpr auto kMountSwitch = 1450ms;
// The step ends kMountStepDrop above where the clip plays, so that the actor drops that much as the clip starts: if it
// doesn't move then (or by less than about 2 units), the local player's graph leaves the clip at once and blends into
// the riding state crouched on the ground beside the horse (other players' copies play it either way). Measured.
constexpr float kMountStepDrop = 3.f;
// The seat is reached over kMountSettle after the clip.
constexpr auto kMountSettle = 300ms;
// The step to where the clip starts: kMountStepMin plus the distance at kMountStepSpeed (units/s), at most kMountStepMax.
constexpr float kMountStepMin = 0.25f;
constexpr float kMountStepSpeed = 300.f;
constexpr float kMountStepMax = 0.8f;
constexpr auto kClimbStepLength = 500ms;
constexpr auto kClimbRiseLength = 1100ms;
constexpr float kClimbArc = 12.f;
constexpr float kStandingPelvisHeight = 70.f;
constexpr auto kLeaveLength = 2000ms;
constexpr float kLeaveMoveStart = 0.15f;
constexpr float kLeaveMoveEnd = 0.6f;
// The pelvis is about this close to the feet in the riding state (whose root is the saddle), about 70 above standing.
constexpr float kRidingPelvisHeight = 30.f;
constexpr auto kTransitionLogInterval = 250ms;
// Per-frame trace lines ([RideTrace]) for a while after getting on and off, when the horse starts or stops, and for
// kTraceWindow every kTraceEvery while riding.
constexpr bool kTrace = true;
constexpr auto kTraceWindow = 3s;
constexpr auto kTraceEvery = 12s;
constexpr auto kTraceClimb = 5s;
// Bones sampled to tell whether a skeleton animates (see PoseSample).
constexpr size_t kMaxPoseBones = 96;
// Also tell the game the passenger rides the horse (Actor.SetVehicle, what the Helgen cart uses). Off: our own per-frame
// placement holds them in place, and with it on, getting on turned the passenger's copy of the horse sideways. (Tried
// again on the horse owner's side only: it doesn't stop the passenger's body pushing the horse sideways either.)
constexpr bool kUseVehicle = false;

// How close the local player has to be to a ridden horse to climb on (game units, about 3.5 m).
constexpr float kBoardReach = 250.f;
// Where a player has to be to count as a horse's rider: right above it (horizontally), and at least this high above its
// feet. The other players' copies ride through the mount package, which doesn't set the game's own riding state
// (IsOnMount, IsBeingRidden stay false), so their position is what tells.
constexpr float kRiderReach = 100.f;
constexpr float kRiderMinHeight = 60.f;
// A copy of the horse may lag behind its rider getting off or on: how long before the ride ends without them.
constexpr auto kHorseLostGrace = 2s;
constexpr auto kBoardCooldown = 1s;

constexpr int kActivateKey = 'E';
constexpr int32_t kSeatedControls = BSInputEnableManager::kMovement | BSInputEnableManager::kFighting | BSInputEnableManager::kSneaking;

std::unordered_set<uint32_t> s_seatedFormIds;
// Read from the actor movement update (HoldsInPlace, OnActorMoved), which may run off the main thread: atomics.
std::atomic<bool> s_holdPlayer{};
std::chrono::steady_clock::time_point s_watchPlayerUntil{};

// Remote copies getting on or off a horse, until when (see IsMounting).
std::unordered_map<uint32_t, std::chrono::steady_clock::time_point> s_mountingUntil;
// The game's mount and dismount (Paired_Mount.hkx, Paired_Dismount.hkx) take about 2 s.
constexpr auto kRiderMountHold = 2200ms;

bool PlayerIsInGame() noexcept
{
    DWORD processId = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &processId);
    if (processId != GetCurrentProcessId())
        return false;
    if (World::Get().GetOverlayService().GetActive())
        return false;
    UI* pUI = UI::Get();
    return pUI && pUI->numPausesGame == 0 && !pUI->modal && !pUI->GetMenuOpen("Console") && !pUI->IsUnpausedMenuOpen();
}

void Hud(const std::string& acMessage) noexcept
{
    Utils::ShowHudMessage(String(acMessage));
}

// The game's own Papyrus natives, looked up by name; null until the VM registered them.
bool IsBeingRidden(const Actor* apActor) noexcept
{
    const void* cpFunction = apActor ? World::Get().ctx().at<PapyrusService>().Get("Actor", "IsBeingRidden") : nullptr;
    if (!cpFunction)
        return false;
    PapyrusFunction<bool, Actor> isBeingRidden(cpFunction);
    return isBeingRidden(apActor);
}

bool IsOnMount(const Actor* apActor) noexcept
{
    const void* cpFunction = apActor ? World::Get().ctx().at<PapyrusService>().Get("Actor", "IsOnMount") : nullptr;
    if (!cpFunction)
        return false;
    PapyrusFunction<bool, Actor> isOnMount(cpFunction);
    return isOnMount(apActor);
}

// Whether that actor rides that horse: the game says so, or it sits right above it (see kRiderMinHeight).
bool SitsOn(Actor* apRider, Actor* apMount) noexcept
{
    if (IsOnMount(apRider) && IsBeingRidden(apMount))
        return true;
    const float cDx = apRider->position.x - apMount->position.x;
    const float cDy = apRider->position.y - apMount->position.y;
    return cDx * cDx + cDy * cDy <= kRiderReach * kRiderReach && apRider->position.z - apMount->position.z >= kRiderMinHeight;
}

void SetVehicle(Actor* apActor, TESObjectREFR* apVehicle) noexcept
{
    if (!kUseVehicle || !apActor)
        return;
    if (const void* cpFunction = World::Get().ctx().at<PapyrusService>().Get("Actor", "SetVehicle"))
    {
        PapyrusFunction<void, Actor, TESObjectREFR*> setVehicle(cpFunction);
        setVehicle(apActor, apVehicle);
    }
}

// g_forceAnimation lets it play on a remote copy and keeps it from being sent to the other players, who play it on
// their own copies.
bool SendForcedAnimationEvent(Actor* apActor, const char* acpEvent) noexcept
{
    BSFixedString event(acpEvent);
    g_forceAnimation = true;
    const bool cAccepted = apActor->SendAnimationEvent(&event);
    g_forceAnimation = false;
    return cAccepted;
}

// Whether the two are in the same place: the same interior cell, or the same worldspace outside (riding across a cell
// border puts the horse and its riders in neighboring cells for a moment, as each copy crosses on its own).
bool SameSpace(TESObjectREFR* apA, TESObjectREFR* apB) noexcept
{
    TESObjectCELL* pCellA = apA->GetParentCellEx();
    TESObjectCELL* pCellB = apB->GetParentCellEx();
    if (pCellA == pCellB)
        return pCellA != nullptr;
    TESWorldSpace* pWorldA = apA->GetWorldSpace();
    return pWorldA != nullptr && pWorldA == apB->GetWorldSpace();
}

// A horse copy plays the mount animation ("pa_HorseEnter", a paired animation synced to its rider's) when its rider gets
// on, and leaves it on "PairEnd" at the end of the clip. A copy's rider doesn't play its half the same way, so the copy
// may never get there: stuck in the mount state, it refuses every walk/run event and slides along standing. Returns
// whether the copy was stuck (and now isn't).
bool EndMountAnimation(Actor* apMount) noexcept
{
    const bool cEnded = SendForcedAnimationEvent(apMount, "PairEnd");
    if (cEnded)
        spdlog::info("[RideService]: horse copy {:X} was stuck in the mount animation; ended it", apMount->formID);
    return cEnded;
}

float DistanceSquared(const NiPoint3& acA, const NiPoint3& acB) noexcept
{
    const float cDx = acA.x - acB.x;
    const float cDy = acA.y - acB.y;
    const float cDz = acA.z - acB.z;
    return cDx * cDx + cDy * cDy + cDz * cDz;
}

// A point in the horse's own axes (forward, right, up) turned into the world.
NiPoint3 HorsePoint(const Actor* apMount, float aForward, float aRight, float aUp) noexcept
{
    const float cHeading = apMount->rotation.z;
    const float cSin = std::sin(cHeading);
    const float cCos = std::cos(cHeading);
    NiPoint3 point = apMount->position;
    // Heading 0 faces +y; forward is (sin, cos), right is (cos, -sin).
    point.x += aForward * cSin + aRight * cCos;
    point.y += aForward * cCos - aRight * cSin;
    point.z += aUp;
    return point;
}

bhkCharacterController* ControllerOf(Actor* apActor) noexcept
{
    return apActor && apActor->currentProcess ? apActor->currentProcess->GetCharController() : nullptr;
}

// Sets those flags on the actor's character controller; returns the ones that weren't set.
uint32_t AddControllerFlags(Actor* apActor, uint32_t aFlags) noexcept
{
    bhkCharacterController* pController = ControllerOf(apActor);
    if (!pController)
        return 0;
    const uint32_t cAdded = aFlags & ~pController->flags;
    pController->flags |= aFlags;
    return cAdded;
}

// The collision filter info (layer in the low 7 bits) of the body the actor's character controller collides with.
// Not verified in the binary; from CommonLibSSE's layouts (powerof3's fork for the rigid body one):
// - bhkCharProxyController (the player's; its bhkCharacterController base is at +0x10): bhkCharacterProxy at +0x340,
//   whose referencedObject (+0x10) is the hkpCharacterProxy; its shapePhantom is at +0x80.
// - bhkCharRigidBodyController (other actors'; base at +0): bhkCharacterRigidBody at +0x340, its bhkRigidBody at +0x20,
//   whose referencedObject (+0x10) is the hkpRigidBody.
// Both are hkpWorldObjects: collidable at +0x20, whose broad phase handle (+0x24) has the object type at +0x4 (1 entity,
// 2 phantom) and the filter info at +0x8.
// Null unless all of that checks out and the layer is the character controllers' (or the one we set, see below).
constexpr uint32_t kLayerMask = 0x7F;
constexpr uint32_t kCharControllerLayer = 30;
// A layer that collides with nothing: the seated passenger's body stops pushing the horse (it held them apart at about
// 80 units/s, standing or galloping, whatever the character controller flags said).
constexpr uint32_t kNonCollidableLayer = 15;

uint32_t* FilterInfoOfWorldObject(uint8_t* apObject, int8_t aType) noexcept
{
    if (!apObject || *reinterpret_cast<int8_t*>(apObject + 0x20 + 0x24 + 0x4) != aType)
        return nullptr;
    auto* pInfo = reinterpret_cast<uint32_t*>(apObject + 0x20 + 0x24 + 0x8);
    const uint32_t cLayer = *pInfo & kLayerMask;
    return cLayer == kCharControllerLayer || cLayer == kNonCollidableLayer ? pInfo : nullptr;
}

uint32_t* CollisionFilterInfoOf(Actor* apActor) noexcept
{
    bhkCharacterController* pController = ControllerOf(apActor);
    if (!pController)
        return nullptr;
    if (auto* pProxyController = reinterpret_cast<uint8_t*>(Cast<bhkCharProxyController>(pController)))
    {
        auto* pProxy = *reinterpret_cast<uint8_t**>(pProxyController + 0x340 + 0x10);
        return pProxy ? FilterInfoOfWorldObject(*reinterpret_cast<uint8_t**>(pProxy + 0x80), 2) : nullptr;
    }
    if (auto* pBodyController = reinterpret_cast<uint8_t*>(Cast<bhkCharRigidBodyController>(pController)))
    {
        auto* pRigidBody = *reinterpret_cast<uint8_t**>(pBodyController + 0x340 + 0x20);
        return pRigidBody ? FilterInfoOfWorldObject(*reinterpret_cast<uint8_t**>(pRigidBody + 0x10), 1) : nullptr;
    }
    return nullptr;
}

uint32_t CollisionFilterInfo(Actor* apActor) noexcept
{
    const uint32_t* cpInfo = CollisionFilterInfoOf(apActor);
    return cpInfo ? *cpInfo : 0xFFFFFFFFu;
}

uint32_t ControllerFlags(Actor* apActor) noexcept
{
    const bhkCharacterController* cpController = ControllerOf(apActor);
    return cpController ? cpController->flags : 0u;
}

void ClearControllerFlags(uint32_t aFormId, uint32_t aFlags) noexcept
{
    if (aFormId == 0 || aFlags == 0)
        return;
    if (bhkCharacterController* pController = ControllerOf(Cast<Actor>(TESForm::GetById(aFormId))))
        pController->flags &= ~aFlags;
}

NiPoint3 WorldTranslate(const NiAVObject* apNode) noexcept
{
    // NiAVObject::world.translate
    const float* cpWorld = reinterpret_cast<const float*>(reinterpret_cast<const uint8_t*>(apNode) + 0xA0);
    return NiPoint3(glm::vec3(cpWorld[0], cpWorld[1], cpWorld[2]));
}

// Where that bone of the actor's skeleton is in the world (as of the last frame drawn).
bool NodePosition(Actor* apActor, const char* acpName, NiPoint3& aOut) noexcept
{
    NiNode* pRoot = apActor ? apActor->GetNiNode() : nullptr;
    if (!pRoot)
        return false;
    BSFixedString name(acpName);
    NiAVObject* pNode = pRoot->GetByName(name);
    if (!pNode)
        return false;
    aOut = WorldTranslate(pNode);
    return true;
}

// Which way the actor's 3D faces (radians, like a heading), from its world rotation (NiAVObject::world.rotate, a
// row-major 3x3 at 0x7C); aAlt: the same read as the transposed matrix (which of the two is right isn't verified).
bool DrawnHeading(Actor* apActor, float& aOut, float& aAlt) noexcept
{
    NiNode* pRoot = apActor ? apActor->GetNiNode() : nullptr;
    if (!pRoot)
        return false;
    const float* cpM = reinterpret_cast<const float*>(reinterpret_cast<const uint8_t*>(pRoot) + 0x7C);
    aOut = std::atan2(cpM[1], cpM[4]);
    aAlt = std::atan2(cpM[3], cpM[4]);
    return true;
}

// Where the actor's 3D was drawn last frame (its feet).
bool RootPosition(Actor* apActor, NiPoint3& aOut) noexcept
{
    NiNode* pRoot = apActor ? apActor->GetNiNode() : nullptr;
    if (!pRoot)
        return false;
    aOut = WorldTranslate(pRoot);
    return true;
}

// A world offset in the axes of something facing aHeading (forward, right, up), and back.
NiPoint3 ToLocal(const NiPoint3& acWorld, float aHeading) noexcept
{
    const float cSin = std::sin(aHeading);
    const float cCos = std::cos(aHeading);
    // forward is (sin, cos), right is (cos, -sin)
    return NiPoint3(glm::vec3(acWorld.x * cSin + acWorld.y * cCos, acWorld.x * cCos - acWorld.y * cSin, acWorld.z));
}

NiPoint3 ToWorld(const NiPoint3& acLocal, float aHeading) noexcept
{
    const float cSin = std::sin(aHeading);
    const float cCos = std::cos(aHeading);
    return NiPoint3(glm::vec3(acLocal.x * cSin + acLocal.y * cCos, acLocal.x * cCos - acLocal.y * cSin, acLocal.z));
}

// The object as a node (NiObject's AsNode, vtable slot 3), null for geometry and other leaves.
NiNode* AsNode(NiAVObject* apObject) noexcept
{
    using TAsNode = NiNode* (*)(NiAVObject*);
    TAsNode* pVtable = *reinterpret_cast<TAsNode**>(apObject);
    return pVtable[3](apObject);
}

void CollectBones(NiAVObject* apObject, const NiPoint3& acRoot, float aHeading, TiltedPhoques::Vector<NiPoint3>& aOut, int aDepth) noexcept
{
    if (!apObject || aOut.size() >= kMaxPoseBones || aDepth > 32)
        return;
    aOut.push_back(ToLocal(WorldTranslate(apObject) - acRoot, aHeading));
    NiNode* pNode = AsNode(apObject);
    if (!pNode || !pNode->children.data)
        return;
    for (uint32_t i = 0; i < pNode->children.length && aOut.size() < kMaxPoseBones; ++i)
        CollectBones(pNode->children.data[i], acRoot, aHeading, aOut, aDepth + 1);
}

// Samples the actor's skeleton against its root; adds how far the bones moved since the last sample.
void SamplePose(Actor* apActor, TiltedPhoques::Vector<NiPoint3>& aBones, double& aMotionSum, double& aFrames) noexcept
{
    NiNode* pRoot = apActor ? apActor->GetNiNode() : nullptr;
    if (!pRoot)
        return;
    TiltedPhoques::Vector<NiPoint3> bones;
    bones.reserve(kMaxPoseBones);
    CollectBones(pRoot, WorldTranslate(pRoot), apActor->rotation.z, bones, 0);
    if (!bones.empty() && bones.size() == aBones.size())
    {
        double sum = 0.0;
        for (size_t i = 0; i < bones.size(); ++i)
            sum += std::sqrt(DistanceSquared(bones[i], aBones[i]));
        aMotionSum += sum / static_cast<double>(bones.size());
        aFrames += 1.0;
    }
    aBones = std::move(bones);
}

double TakePoseMotion(double& aMotionSum, double& aFrames) noexcept
{
    const double cMotion = aFrames > 0.0 ? aMotionSum / aFrames : 0.0;
    aMotionSum = 0.0;
    aFrames = 0.0;
    return cMotion;
}

float Smoothstep(float aValue) noexcept
{
    const float cT = std::clamp(aValue, 0.f, 1.f);
    return cT * cT * (3.f - 2.f * cT);
}

float WrapAngle(float aAngle) noexcept
{
    constexpr float cPi = 3.14159265f;
    while (aAngle > cPi)
        aAngle -= 2.f * cPi;
    while (aAngle < -cPi)
        aAngle += 2.f * cPi;
    return aAngle;
}

// Which way the body faces (radians, like an actor's heading), from the line between the thighs (last frame drawn).
bool BodyHeading(Actor* apActor, float& aOut) noexcept
{
    NiPoint3 left, right;
    if (!NodePosition(apActor, kLeftThighNode, left) || !NodePosition(apActor, kRightThighNode, right))
        return false;
    const float cDx = right.x - left.x;
    const float cDy = right.y - left.y;
    if (cDx * cDx + cDy * cDy < 1.f)
        return false;
    // The body's right is (cos h, -sin h).
    aOut = std::atan2(-cDy, cDx);
    return true;
}

float GetFloatVariable(Actor* apActor, const char* acpName, float aDefault = 0.f) noexcept
{
    BSFixedString name(acpName);
    float value = aDefault;
    if (!apActor->animationGraphHolder.GetVariableFloat(&name, &value))
        return aDefault;
    return value;
}

bool GetBoolVariable(Actor* apActor, const char* acpName) noexcept
{
    BSFixedString name(acpName);
    bool value = false;
    return apActor->animationGraphHolder.GetVariableBool(&name, &value) && value;
}

// Copies the driver's riding-state variables to the passenger.
void CopyRiderVariables(Actor* apDriver, Actor* apPassenger) noexcept
{
    for (const char* cpName : kRiderFloatVariables)
    {
        BSFixedString name(cpName);
        float value = 0.f;
        if (apDriver->animationGraphHolder.GetVariableFloat(&name, &value))
            apPassenger->animationGraphHolder.SetVariableFloat(&name, value);
    }
    for (const char* cpName : kRiderIntVariables)
    {
        BSFixedString name(cpName);
        uint32_t value = 0;
        if (apDriver->animationGraphHolder.GetVariableInt(&name, &value))
            apPassenger->animationGraphHolder.SetVariableInt(&name, static_cast<int32_t>(value));
    }
    for (const char* cpName : kRiderBoolVariables)
    {
        BSFixedString name(cpName);
        bool value = false;
        if (apDriver->animationGraphHolder.GetVariableBool(&name, &value))
            apPassenger->animationGraphHolder.SetVariableBool(&name, value);
    }
}

const char* RefusalText(RideReason aReason) noexcept
{
    switch (aReason)
    {
    case RideReason::NotAMount: return "You can't ride on that";
    case RideReason::NoDriver: return "Nobody is riding that horse";
    case RideReason::SeatTaken: return "Someone already sits behind the rider";
    case RideReason::TooFar: return "That horse is too far away";
    case RideReason::AlreadyRiding: return "You're already riding";
    default: return "You can't get on that horse";
    }
}
} // namespace

RideService::RideService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept
    : m_world(aWorld)
    , m_transport(aTransport)
{
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&RideService::OnUpdate>(this);
    m_disconnectedConnection = aDispatcher.sink<DisconnectedEvent>().connect<&RideService::OnDisconnected>(this);
    m_notifyConnection = aDispatcher.sink<NotifyRide>().connect<&RideService::OnNotifyRide>(this);
}

bool RideService::IsSeated(uint32_t aFormId) noexcept
{
    return aFormId != 0 && s_seatedFormIds.contains(aFormId);
}

bool RideService::IsMounting(uint32_t aFormId) noexcept
{
    auto itor = s_mountingUntil.find(aFormId);
    if (itor == s_mountingUntil.end())
        return false;
    if (std::chrono::steady_clock::now() < itor->second)
        return true;
    s_mountingUntil.erase(itor);
    return false;
}

void RideService::OnRemoteAction(uint32_t aFormId, const char* acpEventName) noexcept
{
    if (!acpEventName || (std::strcmp(acpEventName, "HorseEnter") != 0 && std::strcmp(acpEventName, "HorseExit") != 0))
        return;
    s_mountingUntil[aFormId] = std::chrono::steady_clock::now() + kRiderMountHold;
    spdlog::info("[RideService]: copy {:X} plays {}; its owner's position waits until it's done", aFormId, acpEventName);
}

bool RideService::HoldsInPlace(const Actor* apActor) noexcept
{
    return s_holdPlayer.load(std::memory_order_relaxed) && apActor && apActor == PlayerCharacter::Get();
}

bool RideService::IsLocalPassenger() const noexcept
{
    const Seat* cpSeat = LocalSeat();
    return cpSeat && cpSeat->Phase != SeatPhase::Leaving;
}

const RideService::Seat* RideService::LocalSeat() const noexcept
{
    if (!m_transport.IsOnline())
        return nullptr;
    auto itor = m_seats.find(m_transport.GetLocalPlayerId());
    return itor != m_seats.end() ? &itor->second : nullptr;
}

bool RideService::HandleActivate(TESObjectREFR* apTarget) noexcept
{
    if (!m_transport.IsOnline())
        return false;

    // Seated (or getting on/off), E only gets the passenger off (see OnUpdate); nothing else gets activated.
    if (LocalSeat())
        return true;

    Actor* pMount = Cast<Actor>(apTarget);
    if (!pMount || !pMount->IsMount())
        return false;
    if (!IsRiddenByRemotePlayer(pMount))
    {
        spdlog::debug("[RideService]: horse {:X} isn't ridden by another player here", pMount->formID);
        return false;
    }

    TryBoard(pMount);
    return true;
}

void RideService::OnUpdate(const UpdateEvent&) noexcept
{
    if (!m_transport.IsOnline())
        return;

    const bool cActivateDown = (GetAsyncKeyState(kActivateKey) & 0x8000) != 0;
    const bool cPressed = cActivateDown && !m_activateWasDown;
    m_activateWasDown = cActivateDown;

    if (cPressed && PlayerIsInGame())
    {
        if (IsLocalPassenger())
            SendLeave();
        else if (!LocalSeat())
            TryBoardNearby();
    }

    AnimateRemoteMounts();
    UpdateSeats();
    if (kTrace && std::chrono::steady_clock::now() < s_watchPlayerUntil)
        if (PlayerCharacter* pPlayer = PlayerCharacter::Get())
            spdlog::info("[RideTrace] player after getting off at ({:.0f}, {:.0f}, {:.0f})", pPlayer->position.x, pPlayer->position.y, pPlayer->position.z);
    if (IsLocalPassenger())
        WatchLocalSeat();
}

void RideService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    for (auto itor = m_seats.begin(); itor != m_seats.end(); ++itor)
        TakeOffHorse(itor->first, itor.value());
    m_seats.clear();
    m_mountAnimations.clear();
    s_seatedFormIds.clear();
    s_holdPlayer = false;
    s_mountingUntil.clear();
    m_leaveSent = false;
    m_horseLost = false;
}

void RideService::TryBoardNearby() noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || pPlayer->IsDead() || IsOnMount(pPlayer))
        return;

    if (Actor* pMount = RiddenHorseNearby())
        TryBoard(pMount);
}

void RideService::TryBoard(Actor* apMount) noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    if (cNow < m_nextBoardAllowed)
        return;
    m_nextBoardAllowed = cNow + kBoardCooldown;

    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || pPlayer->IsDead() || IsOnMount(pPlayer))
        return;

    if (DistanceSquared(pPlayer->position, apMount->position) > kBoardReach * kBoardReach)
    {
        Hud("Get closer to the horse to climb on");
        return;
    }

    const uint32_t cMountId = ServerIdOf(apMount);
    if (cMountId == 0)
        return;

    RideRequest request;
    request.Action = RideAction::Board;
    request.MountId = cMountId;
    m_transport.Send(request);
    spdlog::info("[RideService]: asking for the seat behind the rider of horse {:X}", cMountId);
}

void RideService::SendLeave() noexcept
{
    if (m_leaveSent)
        return;
    m_leaveSent = true;
    // The game activates on the key's release, after the ride ended: that E must not climb back on.
    m_nextBoardAllowed = std::chrono::steady_clock::now() + kBoardCooldown;

    RideRequest request;
    request.Action = RideAction::Leave;
    m_transport.Send(request);
}

void RideService::OnNotifyRide(const NotifyRide& acMessage) noexcept
{
    const uint32_t cLocalId = m_transport.GetLocalPlayerId();

    switch (acMessage.Event)
    {
    case RideEvent::Boarded:
    {
        // A passenger who sat somewhere else before (a message we missed) gets off that horse first.
        if (auto itor = m_seats.find(acMessage.PassengerId); itor != m_seats.end())
        {
            TakeOffHorse(itor->first, itor.value());
            m_seats.erase(itor);
        }

        Seat seat{};
        seat.MountId = acMessage.MountId;
        seat.DriverId = acMessage.DriverId;
        seat.ClimbPending = true;
        m_seats[acMessage.PassengerId] = seat;

        if (acMessage.PassengerId == cLocalId)
        {
            m_leaveSent = false;
            m_horseLost = false;
            Hud(fmt::format("You climb on behind {}. Press E to get off.", NameOf(acMessage.DriverId)));
        }
        else if (acMessage.DriverId == cLocalId)
            Hud(fmt::format("{} climbs on behind you", NameOf(acMessage.PassengerId)));
        break;
    }
    case RideEvent::Left:
    {
        auto itor = m_seats.find(acMessage.PassengerId);
        if (itor == m_seats.end())
            break;
        // They climb down beside the horse first when they sit on it here; the seat ends once they stand (UpdateSeats).
        const bool cLeaving = itor.value().Phase != SeatPhase::Leaving && StartLeave(itor->first, itor.value());
        if (!cLeaving)
        {
            TakeOffHorse(itor->first, itor.value());
            m_seats.erase(itor);
        }

        if (acMessage.PassengerId == cLocalId)
        {
            m_leaveSent = false;
            m_horseLost = false;
            m_nextBoardAllowed = std::max(m_nextBoardAllowed, std::chrono::steady_clock::now() + kBoardCooldown);
            if (acMessage.Reason == RideReason::PlayerLeft)
                Hud(fmt::format("{} left; you get off the horse", NameOf(acMessage.DriverId)));
            else
                Hud("You get off the horse");
        }
        else if (acMessage.DriverId == cLocalId)
            Hud(fmt::format("{} gets off your horse", NameOf(acMessage.PassengerId)));
        break;
    }
    case RideEvent::Refused:
        if (acMessage.PassengerId == cLocalId)
            Hud(RefusalText(acMessage.Reason));
        break;
    default: break;
    }
}

void RideService::UpdateSeats() noexcept
{
    const uint32_t cLocalId = m_transport.GetLocalPlayerId();
    const auto cNow = std::chrono::steady_clock::now();
    TiltedPhoques::Vector<uint32_t> finished;

    for (auto itor = m_seats.begin(); itor != m_seats.end(); ++itor)
    {
        const uint32_t passengerId = itor->first;
        Seat& seat = itor.value();
        Actor* pPassenger = ActorOf(passengerId);
        Actor* pMount = MountOf(seat.MountId);
        const bool cLocal = passengerId == cLocalId;

        const bool cCanSeat = pPassenger && pMount && pPassenger != pMount && !pMount->IsDead() && SameSpace(pPassenger, pMount);
        if (!cCanSeat && seat.Phase == SeatPhase::Leaving)
        {
            finished.push_back(passengerId);
            continue;
        }
        if (!cCanSeat)
        {
            // Unloaded or in another cell on this client: let go until both are back.
            if (seat.SeatedFormId != 0)
            {
                ReleaseCollisions(seat);
                s_seatedFormIds.erase(seat.SeatedFormId);
                seat.SeatedFormId = 0;
            }
            continue;
        }

        if (seat.SeatedFormId != pPassenger->formID || seat.SeatedMountFormId != pMount->formID)
        {
            if (seat.SeatedFormId != 0)
            {
                ReleaseCollisions(seat);
                s_seatedFormIds.erase(seat.SeatedFormId);
            }
            seat.SeatedFormId = pPassenger->formID;
            seat.SeatedMountFormId = pMount->formID;
            seat.HasHipOffset = false;
            seat.HasIdleYaw = false;
            seat.IdleYaw = 0.f;
            seat.HasDriverLocal = false;
            seat.HasHorseAtUpdate = false;
            seat.LateMove = NiPoint3{};
            seat.HasLastPlaced = false;
            seat.HasTrace = false;
            seat.LastStats = cNow;
            s_seatedFormIds.insert(pPassenger->formID);

            if (cLocal)
            {
                if (auto* pInputManager = BSInputEnableManager::Get())
                    pInputManager->EnableOtherEvent(kSeatedControls, false, true);
                m_controlsDisabled = true;
                // Getting on a horse puts the camera behind the player, as the game's own mount does: in first person the
                // camera would ride the head up onto the horse and snap around with it.
                PlayerCamera* pCamera = PlayerCamera::Get();
                if (!m_cameraWasFirstPerson && pCamera && pCamera->IsFirstPerson())
                {
                    pCamera->ForceThirdPerson();
                    m_cameraWasFirstPerson = true;
                }
            }
            const bhkCharacterController* cpPassengerController = ControllerOf(pPassenger);
            const bhkCharacterController* cpMountController = ControllerOf(pMount);
            spdlog::info("[RideService]: seating {:X} on horse {:X}; controller flags passenger {:X}, horse {:X}", pPassenger->formID, pMount->formID,
                         cpPassengerController ? cpPassengerController->flags : 0u, cpMountController ? cpMountController->flags : 0u);
            HoldCollisions(pPassenger, pMount, seat);
            SetVehicle(pPassenger, pMount);
            if (seat.ClimbPending)
            {
                StartClimb(pPassenger, pMount, seat);
                UpdateTransition(pPassenger, pMount, seat);
                continue;
            }
            seat.Phase = SeatPhase::Seated;
            Sit(pPassenger, seat);
            PlaceOnHorse(pPassenger, pMount, seat.DriverId, seat);
            continue;
        }

        HoldCollisions(pPassenger, pMount, seat);
        if (kTrace)
            TraceSeat(pPassenger, pMount, seat);
        if (seat.Phase != SeatPhase::Seated)
        {
            if (UpdateTransition(pPassenger, pMount, seat))
                continue;
            if (seat.Phase == SeatPhase::Leaving)
            {
                finished.push_back(passengerId);
                continue;
            }
        }
        KeepPose(pPassenger, pMount, seat.DriverId, seat);
        PlaceOnHorse(pPassenger, pMount, seat.DriverId, seat);
        LogSeatStats(pPassenger, pMount, seat.DriverId, seat);
    }

    for (const uint32_t cPassengerId : finished)
    {
        auto itor = m_seats.find(cPassengerId);
        if (itor == m_seats.end())
            continue;
        TakeOffHorse(itor->first, itor.value());
        m_seats.erase(itor);
    }

    // For the actor movement update (see HoldsInPlace).
    auto local = m_seats.find(cLocalId);
    s_holdPlayer = local != m_seats.end() && local->second.SeatedFormId != 0;
}

void RideService::StartClimb(Actor* apPassenger, Actor* apMount, Seat& aSeat) noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    aSeat.ClimbPending = false;
    aSeat.Phase = SeatPhase::Climbing;
    aSeat.ClimbFrom = apPassenger->position;
    aSeat.ClimbFromHeading = apPassenger->rotation.z;
    aSeat.ClimbSat = false;
    aSeat.ClimbAnimRefused = false;
    aSeat.ClimbStepLength = 0.f;
    aSeat.ClimbSwitchSent = false;
    aSeat.ClimbHipUp = kStandingPelvisHeight;
    aSeat.PhaseStart = cNow;
    aSeat.LastTransitionLog = {};
    aSeat.TransitionAnimated = false;
    aSeat.TraceUntil = cNow + kTraceClimb;
    spdlog::info("[RideService]: {:X} climbs onto horse {:X} from {:.0f} units away, turning {:.0f} deg", apPassenger->formID, apMount->formID,
                 std::sqrt(DistanceSquared(apPassenger->position, apMount->position)),
                 WrapAngle(apMount->rotation.z - apPassenger->rotation.z) * 57.2958f);
}

bool RideService::StartLeave(uint32_t aPassengerId, Seat& aSeat) noexcept
{
    if (aSeat.SeatedFormId == 0)
        return false;
    Actor* pPassenger = Cast<Actor>(TESForm::GetById(aSeat.SeatedFormId));
    Actor* pMount = Cast<Actor>(TESForm::GetById(aSeat.SeatedMountFormId));
    if (!pPassenger || !pMount || pMount->IsDead())
        return false;

    aSeat.Phase = SeatPhase::Leaving;
    aSeat.PhaseStart = std::chrono::steady_clock::now();
    aSeat.TraceUntil = aSeat.PhaseStart + kTraceWindow + 1s;
    aSeat.LastTransitionLog = {};
    aSeat.TransitionAnimated = aSeat.RiderPose && SendForcedAnimationEvent(pPassenger, kDismountEvent);
    spdlog::info("[RideService]: {:X} climbs down from horse {:X}: {} {}", pPassenger->formID, pMount->formID, kDismountEvent,
                 aSeat.TransitionAnimated ? "accepted" : "refused");
    return true;
}

bool RideService::UpdateTransition(Actor* apPassenger, Actor* apMount, Seat& aSeat) noexcept
{
    if (aSeat.Phase == SeatPhase::Climbing)
        return UpdateClimb(apPassenger, apMount, aSeat);

    const auto cNow = std::chrono::steady_clock::now();
    const float cLength = std::chrono::duration<float>(kLeaveLength).count();
    const float cT = std::chrono::duration<float>(cNow - aSeat.PhaseStart).count() / cLength;
    if (cT >= 1.f)
        return false;

    // Where the clip has the pelvis, from the feet (last frame drawn): about 70 up standing, about 0 in the riding state
    // (whose root is the saddle).
    NiPoint3 hips, root;
    const bool cHasHips = NodePosition(apPassenger, kHipNode, hips) && RootPosition(apPassenger, root);
    const NiPoint3 cHipOffset = cHasHips ? hips - root : NiPoint3{};
    const bool cRidingState = cHasHips && cHipOffset.z < kRidingPelvisHeight;

    float heading = 0.f;
    const NiPoint3 cSeat = SeatFeet(apPassenger, apMount, aSeat.DriverId, aSeat, heading);
    const NiPoint3 cGround = GroundBeside(apMount, aSeat);
    const float s = 1.f - Smoothstep((cT - kLeaveMoveStart) / (kLeaveMoveEnd - kLeaveMoveStart));

    // The pelvis goes from the seat to beside the horse; the clip itself lowers it to the ground.
    NiPoint3 feet;
    if (aSeat.TransitionAnimated)
    {
        feet = cGround + (cSeat - cGround) * s;
        feet.x -= cHipOffset.x;
        feet.y -= cHipOffset.y;
        feet.z = cRidingState ? cSeat.z : cGround.z;
    }
    else
        feet = cGround + (cSeat - cGround) * s;
    const float cHeading = apMount->rotation.z;

    PlacePassenger(apPassenger, feet, aSeat);
    apPassenger->SetRotation(0.f, 0.f, cHeading);
    aSeat.LastActorHeading = cHeading;
    aSeat.LastPlaced = feet;
    aSeat.HasLastPlaced = true;

    if (cNow - aSeat.LastTransitionLog >= kTransitionLogInterval)
    {
        aSeat.LastTransitionLog = cNow;
        float body = 0.f;
        const bool cHasBody = BodyHeading(apPassenger, body);
        const NiPoint3 cHipLocal = ToLocal(cHipOffset, apMount->rotation.z);
        spdlog::info("[RideService] dismount {:X}: t {:.2f}, carried {:.2f}, pelvis from feet fwd {:.0f} right {:.0f} up {:.0f}, feet {:.0f} above the horse's, "
                     "body faces {:.0f} deg from horse",
                     apPassenger->formID, cT, s, cHipLocal.x, cHipLocal.y, cHipLocal.z, feet.z - apMount->position.z,
                     cHasBody ? WrapAngle(body - apMount->rotation.z) * 57.2958f : 999.f);
    }
    return true;
}

bool RideService::UpdateClimb(Actor* apPassenger, Actor* apMount, Seat& aSeat) noexcept
{
    if (!aSeat.ClimbAnimRefused)
        return UpdateMountClimb(apPassenger, apMount, aSeat);

    const auto cNow = std::chrono::steady_clock::now();
    const float cElapsed = std::chrono::duration<float>(cNow - aSeat.PhaseStart).count();
    const float cStep = std::chrono::duration<float>(kClimbStepLength).count();
    const float cRise = std::chrono::duration<float>(kClimbRiseLength).count();
    const float cMountHeading = apMount->rotation.z;

    // Always: keeps the driver's place on the horse (DriverLocal) current, which the side of the horse depends on.
    float seatHeading = 0.f;
    const NiPoint3 cSeat = SeatFeet(apPassenger, apMount, aSeat.DriverId, aSeat, seatHeading);
    const NiPoint3 cBeside = GroundBeside(apMount, aSeat);

    NiPoint3 feet;
    float heading = cMountHeading;
    float u = 0.f;
    if (cElapsed < cStep)
    {
        // Standing: a step to the horse's left side, turning to face where the horse faces.
        u = Smoothstep(cElapsed / cStep);
        feet = aSeat.ClimbFrom + (cBeside - aSeat.ClimbFrom) * u;
        heading = WrapAngle(aSeat.ClimbFromHeading + WrapAngle(cMountHeading - aSeat.ClimbFromHeading) * u);
    }
    else
    {
        if (!aSeat.ClimbSat)
        {
            // The pelvis stays where it is when the riding pose (pelvis at the feet) starts: the feet go up that much.
            NiPoint3 hips, root;
            if (NodePosition(apPassenger, kHipNode, hips) && RootPosition(apPassenger, root) && hips.z - root.z > 40.f && hips.z - root.z < 110.f)
                aSeat.ClimbHipUp = hips.z - root.z;
            Sit(apPassenger, aSeat);
            aSeat.ClimbSat = true;
            spdlog::info("[RideService]: {:X} beside horse {:X}, pelvis {:.0f} up: lifted onto the seat in the riding pose", apPassenger->formID,
                         apMount->formID, aSeat.ClimbHipUp);
        }
        u = std::clamp((cElapsed - cStep) / cRise, 0.f, 1.f);
        if (u >= 1.f)
        {
            aSeat.Phase = SeatPhase::Seated;
            ResetSeatedPose(aSeat);
            spdlog::info("[RideService]: {:X} is up on horse {:X} (climb took {:.1f} s)", apPassenger->formID, apMount->formID, cElapsed);
            return false;
        }
        // In the horse's axes: up first, then over its back onto the seat, along a small arc.
        const NiPoint3 cFrom = ToLocal(cBeside + NiPoint3(glm::vec3(0.f, 0.f, aSeat.ClimbHipUp)) - apMount->position, cMountHeading);
        const NiPoint3 cTo = ToLocal(cSeat - apMount->position, cMountHeading);
        const float cUp = Smoothstep(u / 0.6f);
        const float cOver = Smoothstep((u - 0.25f) / 0.75f);
        NiPoint3 local;
        local.x = cFrom.x + (cTo.x - cFrom.x) * Smoothstep(u);
        local.y = cFrom.y + (cTo.y - cFrom.y) * cOver;
        local.z = cFrom.z + (cTo.z - cFrom.z) * cUp + std::sin(3.14159265f * u) * kClimbArc;
        feet = apMount->position + ToWorld(local, cMountHeading);
        heading = seatHeading;
    }

    PlacePassenger(apPassenger, feet, aSeat);
    apPassenger->SetRotation(0.f, 0.f, heading);
    aSeat.LastActorHeading = heading;
    aSeat.LastPlaced = feet;
    aSeat.HasLastPlaced = true;

    if (cNow - aSeat.LastTransitionLog >= kTransitionLogInterval)
    {
        aSeat.LastTransitionLog = cNow;
        const NiPoint3 cLocal = ToLocal(feet - apMount->position, cMountHeading);
        spdlog::info("[RideService] climb {:X}: {:.2f} s, {} {:.2f}, feet from horse fwd {:.0f} right {:.0f} up {:.0f}, facing {:.0f} deg from horse",
                     apPassenger->formID, cElapsed, aSeat.ClimbSat ? "lift" : "step", u, cLocal.x, cLocal.y, cLocal.z,
                     WrapAngle(heading - cMountHeading) * 57.2958f);
    }
    return true;
}

NiPoint3 RideService::RidingSeat(Actor* apMount, const Seat& acSeat) const noexcept
{
    // As SeatFeet places the riding pose (whose root is the pelvis, on the saddle): the driver's place, moved back.
    NiPoint3 local = acSeat.HasDriverLocal ? acSeat.DriverLocal : NiPoint3(glm::vec3(0.f, 0.f, kSeatHipHeight));
    local.x -= kSeatBack;
    local.z += kSeatUp;
    return apMount->position + ToWorld(local, apMount->rotation.z);
}

bool RideService::UpdateMountClimb(Actor* apPassenger, Actor* apMount, Seat& aSeat) noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    const float cElapsed = std::chrono::duration<float>(cNow - aSeat.PhaseStart).count();
    const float cMountHeading = apMount->rotation.z;

    // Keeps the driver's place on the horse (DriverLocal) current.
    float seatHeading = 0.f;
    SeatFeet(apPassenger, apMount, aSeat.DriverId, aSeat, seatHeading);
    const NiPoint3 cSeat = RidingSeat(apMount, aSeat);
    // Where the clip has to start for its last pose to sit on the seat: beside the horse's left flank, facing it.
    const float cClipHeading = WrapAngle(cMountHeading + kMountClipYaw);
    NiPoint3 clipRoot = cSeat - ToWorld(kMountClipPelvis, cClipHeading);
    // On the ground (the seat is a few units lower than the clip's last pose then; the difference goes once seated, see
    // SettleOffset).
    clipRoot.z = std::max(clipRoot.z, apMount->position.z);
    const NiPoint3 cClipRoot = clipRoot;

    if (aSeat.ClimbStepLength <= 0.f)
    {
        const float cDistance = std::sqrt(DistanceSquared(aSeat.ClimbFrom, cClipRoot));
        aSeat.ClimbStepLength = std::clamp(kMountStepMin + cDistance / kMountStepSpeed, kMountStepMin, kMountStepMax);
        spdlog::info("[RideService]: {:X} steps {:.0f} units to the horse's left flank in {:.2f} s, then plays {}", apPassenger->formID, cDistance,
                     aSeat.ClimbStepLength, kMountEvent);
    }

    NiPoint3 feet;
    float heading = cClipHeading;
    const char* cpStage = "step";
    float clip = -1.f;
    if (cElapsed < aSeat.ClimbStepLength)
    {
        // Standing: steps beside the horse's flank, turning to face it (where the clip starts).
        const float u = Smoothstep(cElapsed / aSeat.ClimbStepLength);
        const NiPoint3 cStepEnd = cClipRoot + NiPoint3(glm::vec3(0.f, 0.f, kMountStepDrop));
        feet = aSeat.ClimbFrom + (cStepEnd - aSeat.ClimbFrom) * u;
        heading = WrapAngle(aSeat.ClimbFromHeading + WrapAngle(cClipHeading - aSeat.ClimbFromHeading) * u);
    }
    else
    {
        if (!aSeat.ClimbSat)
        {
            aSeat.ClimbSat = true;
            aSeat.TransitionAnimated = SendForcedAnimationEvent(apPassenger, kMountEvent);
            aSeat.ClimbAnimStart = cNow;
            spdlog::info("[RideService]: {:X} beside horse {:X}: {} {}", apPassenger->formID, apMount->formID, kMountEvent,
                         aSeat.TransitionAnimated ? "accepted" : "refused, lifted in the riding pose instead");
            if (!aSeat.TransitionAnimated)
            {
                // The old way: the riding pose, lifted from beside the horse.
                aSeat.ClimbSat = false;
                aSeat.ClimbAnimRefused = true;
                aSeat.PhaseStart = cNow - kClimbStepLength;
                return true;
            }
        }
        clip = std::chrono::duration<float>(cNow - aSeat.ClimbAnimStart).count();
        if (aSeat.ClimbSwitchSent)
        {
            // The riding state took over from the clip in this frame's animation update: the actor goes onto the seat
            // now, so that both are drawn together (the riding state's root is the pelvis): the pelvis stays put.
            aSeat.Phase = SeatPhase::Seated;
            if (kTrace)
            {
                NiPoint3 hips;
                const NiPoint3 cHipHorse = NodePosition(apPassenger, kHipNode, hips) ? ToLocal(hips - apMount->position, cMountHeading) : NiPoint3{};
                spdlog::info("[RideTrace] climb {:X} switch: pelvis on horse fwd {:.0f} right {:.0f} up {:.0f}", apPassenger->formID, cHipHorse.x, cHipHorse.y,
                             cHipHorse.z);
            }
            float actorHeading = 0.f;
            aSeat.SettleOffset = ToLocal(cClipRoot + ToWorld(kMountClipPelvis, cClipHeading) - cSeat, cMountHeading);
            aSeat.SettleStart = cNow;
            const NiPoint3 cFeet = SeatFeet(apPassenger, apMount, aSeat.DriverId, aSeat, actorHeading) + ToWorld(aSeat.SettleOffset, cMountHeading);
            PlacePassenger(apPassenger, cFeet, aSeat);
            apPassenger->SetRotation(0.f, 0.f, actorHeading);
            aSeat.LastActorHeading = actorHeading;
            aSeat.LastPlaced = cFeet;
            aSeat.HasLastPlaced = true;
            aSeat.TraceUntil = cNow + 1s;
            spdlog::info("[RideService]: {:X} is up on horse {:X} (climb took {:.2f} s: step {:.2f} s, clip {:.2f} s), settling {:.1f} {:.1f} {:.1f} onto the seat",
                         apPassenger->formID, apMount->formID, cElapsed, aSeat.ClimbStepLength, clip, aSeat.SettleOffset.x, aSeat.SettleOffset.y,
                         aSeat.SettleOffset.z);
            return true;
        }
        // The clip's last pose sits on the seat, turned to face the horse's head, and holds there until the graph drops
        // into the riding state by itself (about 1.53 s in). We send the riding state just before; the graph takes it
        // in the next frame's animation update, which is when the actor moves onto the seat (above).
        if (clip >= std::chrono::duration<float>(kMountSwitch).count())
        {
            Sit(apPassenger, aSeat);
            aSeat.ClimbSwitchSent = true;
        }
        cpStage = "clip";
        feet = cClipRoot;
    }

    PlacePassenger(apPassenger, feet, aSeat);
    apPassenger->SetRotation(0.f, 0.f, heading);
    aSeat.LastActorHeading = heading;
    aSeat.LastPlaced = feet;
    aSeat.HasLastPlaced = true;

    if (kTrace)
    {
        // As drawn last frame: where the pelvis is on the horse (what the eye follows), and from the actor's root.
        NiPoint3 hips, root;
        const bool cHasHips = NodePosition(apPassenger, kHipNode, hips) && RootPosition(apPassenger, root);
        const NiPoint3 cHipHorse = cHasHips ? ToLocal(hips - apMount->position, cMountHeading) : NiPoint3{};
        const NiPoint3 cHipRoot = cHasHips ? ToLocal(hips - root, apPassenger->rotation.z) : NiPoint3{};
        const NiPoint3 cSeatLocal = ToLocal(cSeat - apMount->position, cMountHeading);
        spdlog::info("[RideTrace] climb {:X} {} {:.3f}s (clip {:.3f}s): pelvis on horse fwd {:.0f} right {:.0f} up {:.0f} (seat {:.0f} {:.0f} {:.0f}), "
                     "pelvis from root fwd {:.0f} right {:.0f} up {:.0f}, facing {:.0f} deg from horse",
                     apPassenger->formID, cpStage, cElapsed, clip, cHipHorse.x, cHipHorse.y, cHipHorse.z, cSeatLocal.x, cSeatLocal.y, cSeatLocal.z,
                     cHipRoot.x, cHipRoot.y, cHipRoot.z, WrapAngle(heading - cMountHeading) * 57.2958f);
    }
    return true;
}

NiPoint3 RideService::GroundBeside(Actor* apMount, const Seat& acSeat) const noexcept
{
    const float cForward = (acSeat.HasDriverLocal ? acSeat.DriverLocal.x : 0.f) - kSeatBack;
    return HorsePoint(apMount, cForward, -kDismountSide, 0.f);
}

void RideService::Sit(Actor* apPassenger, Seat& aSeat) noexcept
{
    aSeat.RiderPose = SendForcedAnimationEvent(apPassenger, kRiderSitEvent);
    const bool cCartAccepted = aSeat.RiderPose ? false : SendForcedAnimationEvent(apPassenger, kCartSitEvent);
    ResetSeatedPose(aSeat);
    spdlog::info("[RideService]: {:X} sits {}", apPassenger->formID,
                 aSeat.RiderPose ? "astride (riding pose)" : (cCartAccepted ? "on the cart idle (riding pose refused)" : "nowhere: both sitting poses refused"));
}

void RideService::ResetSeatedPose(Seat& aSeat) noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    aSeat.LastSitEvent = cNow;
    aSeat.SeatedSince = cNow;
    aSeat.HasIdleYaw = false;
    aSeat.IdleYaw = 0.f;
    aSeat.HasSeatedHipHeight = false;
    aSeat.PoseLost = false;
    // The riding state starts standing still; KeepPose sends what the horse does now.
    aSeat.Moving = false;
    aSeat.Sprinting = SteadyFlag{};
}

void RideService::KeepPose(Actor* apPassenger, Actor* apMount, uint32_t aDriverId, Seat& aSeat) noexcept
{
    const auto cNow = std::chrono::steady_clock::now();

    if (aSeat.RiderPose)
    {
        // Same animation as the driver: their riding-state variables, and the horse's moves as events (the riding
        // state switches between standing, walking/trotting/galloping and sprinting on those).
        Actor* pDriver = ActorOf(aDriverId);
        if (pDriver && pDriver != apPassenger)
            CopyRiderVariables(pDriver, apPassenger);

        const float cSpeed = GetFloatVariable(apMount, "Speed");
        const bool cSprinting = GetBoolVariable(apMount, "IsSprinting");
        if (!aSeat.Moving && cSpeed > kMoveStartSpeed)
        {
            aSeat.Moving = true;
            SendForcedAnimationEvent(apPassenger, "moveStart");
        }
        else if (aSeat.Moving && cSpeed < kMoveStopSpeed)
        {
            aSeat.Moving = false;
            SendForcedAnimationEvent(apPassenger, "moveStop");
        }
        if (aSeat.Sprinting.Update(cSprinting, cNow, kSprintHold))
            SendForcedAnimationEvent(apPassenger, aSeat.Sprinting.Value ? "SprintStart" : "SprintStop");
    }

    // Sit again only if the pose dropped out of the seat: sending the sit event while seated restarts the pose.
    NiPoint3 hips, root;
    if (!NodePosition(apPassenger, kHipNode, hips) || !RootPosition(apPassenger, root))
        return;
    const float cHipHeight = hips.z - root.z;
    if (!aSeat.HasSeatedHipHeight)
    {
        if (cNow - aSeat.SeatedSince > kPoseSettle)
        {
            aSeat.SeatedHipHeight = cHipHeight;
            aSeat.HasSeatedHipHeight = true;
            spdlog::info("[RideService]: {:X} seated, pelvis {:.0f} above the feet", apPassenger->formID, cHipHeight);
        }
        return;
    }
    if (std::abs(cHipHeight - aSeat.SeatedHipHeight) < kPoseLostHeight)
    {
        aSeat.PoseLost = false;
        return;
    }
    if (!aSeat.PoseLost)
    {
        aSeat.PoseLost = true;
        aSeat.PoseLostSince = cNow;
        return;
    }
    if (cNow - aSeat.PoseLostSince > kPoseLostGrace)
    {
        spdlog::info("[RideService]: {:X} dropped out of the seat (pelvis {:.0f} above the feet, seated {:.0f}); sitting again", apPassenger->formID, cHipHeight,
                     aSeat.SeatedHipHeight);
        Sit(apPassenger, aSeat);
    }
}

void RideService::LogSeatStats(Actor* apPassenger, Actor* apMount, uint32_t aDriverId, Seat& aSeat) noexcept
{
    // Where the passenger was drawn last frame, relative to the driver, in the horse's axes: steady when they move as one.
    Actor* pDriver = ActorOf(aDriverId);
    NiPoint3 passengerRoot, driverRoot;
    if (pDriver && pDriver != apPassenger && RootPosition(apPassenger, passengerRoot) && RootPosition(pDriver, driverRoot))
    {
        const NiPoint3 cLocal = ToLocal(passengerRoot - driverRoot, apMount->rotation.z);
        const float cValues[3] = {cLocal.x, cLocal.y, cLocal.z};
        for (int i = 0; i < 3; ++i)
        {
            aSeat.StatSum[i] += cValues[i];
            aSeat.StatSumSq[i] += static_cast<double>(cValues[i]) * cValues[i];
        }
        aSeat.StatCount += 1.0;
        SamplePose(apPassenger, aSeat.Pose.Bones, aSeat.Pose.MotionSum, aSeat.Pose.Frames);
        aSeat.StatLateMoveSum += std::sqrt(aSeat.LateMove.x * aSeat.LateMove.x + aSeat.LateMove.y * aSeat.LateMove.y);
    }

    const auto cNow = std::chrono::steady_clock::now();
    if (cNow - aSeat.LastStats < kStatsInterval || aSeat.StatCount < 1.0)
        return;

    double mean[3], deviation[3];
    for (int i = 0; i < 3; ++i)
    {
        mean[i] = aSeat.StatSum[i] / aSeat.StatCount;
        deviation[i] = std::sqrt(std::max(0.0, aSeat.StatSumSq[i] / aSeat.StatCount - mean[i] * mean[i]));
    }
    float bodyHeading = 0.f;
    const bool cHasBody = BodyHeading(apPassenger, bodyHeading);
    float driverHeading = 0.f;
    const bool cHasDriverBody = pDriver && BodyHeading(pDriver, driverHeading);
    constexpr float cDegrees = 57.2958f;
    spdlog::info("[RideService] stats {:X} on {:X}: speed {:.0f}, behind driver fwd {:.1f}+-{:.1f} right {:.1f}+-{:.1f} up {:.1f}+-{:.1f} over {} frames, "
                 "placed vs drawn max {:.1f}, horse late move {:.1f}/frame, body faces {:.0f} deg from horse (driver {:.0f}), idle yaw {:.0f} deg, pose {}, "
                 "actor heading {:.0f} deg from horse, bones move {:.2f}/frame",
                 apPassenger->formID, apMount->formID, GetFloatVariable(apMount, "Speed"), mean[0], deviation[0], mean[1], deviation[1], mean[2], deviation[2],
                 static_cast<int>(aSeat.StatCount), aSeat.StatPlaceErrorMax, aSeat.StatLateMoveSum / aSeat.StatCount,
                 cHasBody ? WrapAngle(bodyHeading - apMount->rotation.z) * cDegrees : 999.f,
                 cHasDriverBody ? WrapAngle(driverHeading - apMount->rotation.z) * cDegrees : 999.f, aSeat.IdleYaw * cDegrees,
                 aSeat.RiderPose ? "riding" : "cart", WrapAngle(apPassenger->rotation.z - apMount->rotation.z) * cDegrees,
                 TakePoseMotion(aSeat.Pose.MotionSum, aSeat.Pose.Frames));

    aSeat.LastStats = cNow;
    aSeat.StatCount = 0.0;
    for (int i = 0; i < 3; ++i)
        aSeat.StatSum[i] = aSeat.StatSumSq[i] = 0.0;
    aSeat.StatPlaceErrorMax = 0.0;
    aSeat.StatLateMoveSum = 0.0;
}

void RideService::TraceSeat(Actor* apPassenger, Actor* apMount, Seat& aSeat) noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    const float cSpeed = GetFloatVariable(apMount, "Speed");
    const bool cMoving = cSpeed > kMoveStartSpeed;
    if (cMoving != aSeat.TraceMoving)
    {
        aSeat.TraceMoving = cMoving;
        aSeat.TraceUntil = std::max(aSeat.TraceUntil, cNow + kTraceWindow);
    }
    if (cNow >= aSeat.NextTraceWindow)
    {
        aSeat.NextTraceWindow = cNow + kTraceEvery;
        aSeat.TraceUntil = std::max(aSeat.TraceUntil, cNow + kTraceWindow);
    }

    const NiPoint3 cHorse = apMount->position;
    const float cHeading = apMount->rotation.z;
    if (aSeat.HasTrace && cNow < aSeat.TraceUntil)
    {
        constexpr float cDegrees = 57.2958f;
        // Everything as drawn last frame: the horse's and the riders' 3D, relative to the horse's.
        NiPoint3 horseRoot, passengerRoot, driverRoot, hips;
        float drawn = 0.f, drawnAlt = 0.f;
        const bool cHasHorse = RootPosition(apMount, horseRoot) && DrawnHeading(apMount, drawn, drawnAlt);
        const bool cHasPassenger = cHasHorse && RootPosition(apPassenger, passengerRoot);
        Actor* pDriver = ActorOf(aSeat.DriverId);
        const bool cHasDriver = cHasHorse && pDriver && pDriver != apPassenger && RootPosition(pDriver, driverRoot);
        const NiPoint3 cPassengerLocal = cHasPassenger ? ToLocal(passengerRoot - horseRoot, cHeading) : NiPoint3{};
        const NiPoint3 cDriverLocal = cHasDriver ? ToLocal(driverRoot - horseRoot, cHeading) : NiPoint3{};
        const NiPoint3 cMoved = ToLocal(cHorse - aSeat.TraceHorse, aSeat.TraceHeading);
        float body = 0.f;
        const bool cHasBody = BodyHeading(apPassenger, body);
        const float cPelvis = NodePosition(apPassenger, kHipNode, hips) && cHasPassenger ? hips.z - passengerRoot.z : 999.f;
        const char* cpPhase = aSeat.Phase == SeatPhase::Climbing ? "climb" : (aSeat.Phase == SeatPhase::Leaving ? "leave" : "seated");
        spdlog::info("[RideTrace] {:X} {} {:.2f}s: horse {:X} heading {:.1f} drawn {:.1f}/{:.1f}, moved fwd {:.1f} right {:.1f} up {:.1f} turn {:.2f}, drawn-pos {:.1f}, "
                     "speed {:.0f} | passenger from horse fwd {:.1f} right {:.1f} up {:.1f}, actor {:.1f} body {:.1f}, pelvis {:.0f} | driver fwd {:.1f} right {:.1f} up {:.1f} "
                     "| late {:.1f} {:.1f} | flags passenger {:X} horse {:X} driver {:X} | hold {} | filter passenger {:X} horse {:X}",
                     apPassenger->formID, cpPhase, std::chrono::duration<float>(cNow - aSeat.PhaseStart).count(), apMount->formID, cHeading * cDegrees,
                     drawn * cDegrees, drawnAlt * cDegrees, cMoved.x, cMoved.y, cMoved.z, WrapAngle(cHeading - aSeat.TraceHeading) * cDegrees,
                     cHasHorse ? std::sqrt(DistanceSquared(horseRoot, cHorse)) : -1.f, cSpeed, cPassengerLocal.x, cPassengerLocal.y, cPassengerLocal.z,
                     WrapAngle(apPassenger->rotation.z - cHeading) * cDegrees, cHasBody ? WrapAngle(body - cHeading) * cDegrees : 999.f, cPelvis,
                     cDriverLocal.x, cDriverLocal.y, cDriverLocal.z, aSeat.LateMove.x, aSeat.LateMove.y, ControllerFlags(apPassenger), ControllerFlags(apMount),
                     ControllerFlags(pDriver), s_holdPlayer.load(), CollisionFilterInfo(apPassenger), CollisionFilterInfo(apMount));
    }
    aSeat.TraceHorse = cHorse;
    aSeat.TraceHeading = cHeading;
    aSeat.HasTrace = true;
}

void RideService::AnimateRemoteMounts() noexcept
{
    // The horse's owner (its rider's client) sends its walk/run actions and its Speed... variables, and the copies play
    // them. But a copy whose rider got on through the mount animation stays stuck in it (see EndMountAnimation) and
    // refuses them all, sliding along standing. Get it out of there, and send the walk/run/sprint events again from the
    // synced variables, in case an action was refused meanwhile.
    const auto cNow = std::chrono::steady_clock::now();
    auto view = m_world.view<FormIdComponent, RemoteComponent>();
    for (auto entity : view)
    {
        auto* pMount = Cast<Actor>(TESForm::GetById(view.get<FormIdComponent>(entity).Id));
        if (!pMount || !pMount->IsMount() || pMount->IsDead() || !pMount->GetNiNode())
            continue;

        auto itor = m_mountAnimations.find(pMount->formID);
        const bool cRidden = IsRiddenByRemotePlayer(pMount);
        if (!cRidden)
        {
            // Not ridden by a player any more: its owner's AI sends actions again.
            if (itor != m_mountAnimations.end())
            {
                if (itor->second.Moving)
                    SendForcedAnimationEvent(pMount, "moveStop");
                m_mountAnimations.erase(itor);
            }
            continue;
        }
        if (itor == m_mountAnimations.end())
            itor = m_mountAnimations.insert({pMount->formID, MountAnimation{}}).first;

        MountAnimation& animation = itor.value();
        SamplePose(pMount, animation.Pose.Bones, animation.Pose.MotionSum, animation.Pose.Frames);
        const float cSpeed = GetFloatVariable(pMount, "Speed");
        const bool cSprinting = GetBoolVariable(pMount, "IsSprinting");
        if (!animation.Seen)
        {
            animation.Seen = true;
            animation.SeenSince = cNow;
            animation.LastStats = cNow;
            spdlog::info("[RideService]: watching horse copy {:X} (ridden by another player)", pMount->formID);
        }
        // Once the mount animation is over on the owner's side, make sure the copy left it too.
        if (!animation.PairEnded && cNow - animation.SeenSince > kMountAnimationLength)
        {
            animation.PairEnded = true;
            if (EndMountAnimation(pMount))
                ++animation.EventsSent;
        }
        if (!animation.Moving && cSpeed > kMoveStartSpeed)
        {
            animation.Moving = true;
            bool accepted = SendForcedAnimationEvent(pMount, "moveStart");
            if (!accepted && EndMountAnimation(pMount))
                accepted = SendForcedAnimationEvent(pMount, "moveStart");
            ++animation.EventsSent;
            spdlog::info("[RideService]: horse copy {:X} starts moving (speed {:.0f}): moveStart {}", pMount->formID, cSpeed, accepted ? "accepted" : "refused");
        }
        else if (animation.Moving && cSpeed < kMoveStopSpeed)
        {
            animation.Moving = false;
            const bool cAccepted = SendForcedAnimationEvent(pMount, "moveStop");
            ++animation.EventsSent;
            spdlog::info("[RideService]: horse copy {:X} stops (speed {:.0f}): moveStop {}", pMount->formID, cSpeed, cAccepted ? "accepted" : "refused");
        }
        if (animation.Sprinting.Update(cSprinting, cNow, kSprintHold))
        {
            const bool cStarts = animation.Sprinting.Value;
            const bool cAccepted = SendForcedAnimationEvent(pMount, cStarts ? "SprintStart" : "SprintStop");
            ++animation.EventsSent;
            spdlog::info("[RideService]: horse copy {:X} {} sprinting: {}", pMount->formID, cStarts ? "starts" : "stops", cAccepted ? "accepted" : "refused");
        }
        if (cNow - animation.LastStats > kStatsInterval)
        {
            animation.LastStats = cNow;
            spdlog::info("[RideService] horse copy {:X}: speed {:.0f}, sprinting {}, moving {}, events sent {}, bones move {:.2f}/frame", pMount->formID,
                         cSpeed, cSprinting, animation.Moving, animation.EventsSent, TakePoseMotion(animation.Pose.MotionSum, animation.Pose.Frames));
        }
    }
}

void RideService::HoldCollisions(Actor* apPassenger, Actor* apMount, Seat& aSeat) noexcept
{
    // Every frame: the game may reset them (a new controller after a load, its own state changes).
    aSeat.PassengerFlagsAdded |= AddControllerFlags(apPassenger, kPassengerFlags);
    aSeat.MountFlagsAdded |= AddControllerFlags(apMount, kMountFlags);

    // The passenger's body goes on a layer that collides with nothing (see kNonCollidableLayer); restored when they part.
    uint32_t* pInfo = CollisionFilterInfoOf(apPassenger);
    if (!pInfo)
        return;
    const uint32_t cLayer = *pInfo & kLayerMask;
    if (cLayer == kCharControllerLayer)
    {
        if (!aSeat.HasSavedFilterInfo)
            spdlog::info("[RideService]: {:X}'s body stops colliding while seated (filter info {:X})", apPassenger->formID, *pInfo);
        aSeat.SavedFilterInfo = *pInfo;
        aSeat.HasSavedFilterInfo = true;
        *pInfo = (*pInfo & ~kLayerMask) | kNonCollidableLayer;
        // Contacts the body already has (it stood beside the horse) were made under the old layer: out of everyone's
        // reach for a frame, they're dropped, and new ones are checked against the new layer. Only another player's copy
        // (a rigid body the horse bumps into); our own player's camera would jump with them.
        aSeat.KickPending = apPassenger != PlayerCharacter::Get();
    }
}

void RideService::ReleaseCollisions(Seat& aSeat) noexcept
{
    if (aSeat.HasSavedFilterInfo)
    {
        if (uint32_t* pInfo = CollisionFilterInfoOf(Cast<Actor>(TESForm::GetById(aSeat.SeatedFormId))); pInfo && (*pInfo & kLayerMask) == kNonCollidableLayer)
            *pInfo = (*pInfo & ~kLayerMask) | (aSeat.SavedFilterInfo & kLayerMask);
        spdlog::info("[RideService]: {:X}'s body collides again", aSeat.SeatedFormId);
        aSeat.HasSavedFilterInfo = false;
    }
    ClearControllerFlags(aSeat.SeatedFormId, aSeat.PassengerFlagsAdded);
    ClearControllerFlags(aSeat.SeatedMountFormId, aSeat.MountFlagsAdded);
    aSeat.PassengerFlagsAdded = 0;
    aSeat.MountFlagsAdded = 0;
}

void RideService::PlacePassenger(Actor* apPassenger, const NiPoint3& acFeet, Seat& aSeat) noexcept
{
    if (aSeat.KickPending)
    {
        aSeat.KickPending = false;
        apPassenger->ForcePosition(acFeet + NiPoint3(glm::vec3(0.f, 0.f, 20000.f)));
        return;
    }
    apPassenger->ForcePosition(acFeet);
}

void RideService::PlaceOnHorse(Actor* apPassenger, Actor* apMount, uint32_t aDriverId, Seat& aSeat) noexcept
{
    float actorHeading = 0.f;
    NiPoint3 feet = SeatFeet(apPassenger, apMount, aDriverId, aSeat, actorHeading);
    // Just up from the mount clip: from where its last pose had the pelvis onto the seat (a few units).
    const float cSettle = std::chrono::duration<float>(std::chrono::steady_clock::now() - aSeat.SettleStart).count() /
                          std::chrono::duration<float>(kMountSettle).count();
    if (cSettle < 1.f)
        feet = feet + ToWorld(aSeat.SettleOffset * (1.f - Smoothstep(cSettle)), apMount->rotation.z);
    const NiPoint3 cFeet = feet;
    PlacePassenger(apPassenger, cFeet, aSeat);
    if (kTrace && cSettle < 1.5f)
    {
        NiPoint3 hips;
        const NiPoint3 cHipHorse = NodePosition(apPassenger, kHipNode, hips) ? ToLocal(hips - apMount->position, apMount->rotation.z) : NiPoint3{};
        spdlog::info("[RideTrace] climb {:X} seated {:.3f}: pelvis on horse fwd {:.0f} right {:.0f} up {:.0f}", apPassenger->formID, cSettle, cHipHorse.x,
                     cHipHorse.y, cHipHorse.z);
    }
    apPassenger->SetRotation(0.f, 0.f, actorHeading);
    aSeat.LastActorHeading = actorHeading;
    aSeat.LastPlaced = cFeet;
    aSeat.HasLastPlaced = true;
}

NiPoint3 RideService::SeatFeet(Actor* apPassenger, Actor* apMount, uint32_t aDriverId, Seat& aSeat, float& aHeading) noexcept
{
    const float cHeading = apMount->rotation.z;
    Actor* pDriver = ActorOf(aDriverId);
    if (pDriver == apPassenger)
        pDriver = nullptr;

    NiPoint3 passengerRoot;
    const bool cHasPassengerRoot = RootPosition(apPassenger, passengerRoot);
    if (cHasPassengerRoot && aSeat.HasLastPlaced)
        aSeat.StatPlaceErrorMax = std::max(aSeat.StatPlaceErrorMax, static_cast<double>(std::sqrt(DistanceSquared(passengerRoot, aSeat.LastPlaced))));

    // Everything read from the skeletons is from the last frame drawn; the horse's position may be newer (a remote copy
    // is moved before us this frame) or not (the game moves a horse its client owns after us). So the seat is taken
    // relative to the horse as drawn, then put on the horse where it will be drawn this frame: where it is now, plus
    // what it moved after our update last frame (LateMove).
    NiPoint3 horseRoot;
    const bool cHasHorseRoot = RootPosition(apMount, horseRoot);
    if (cHasHorseRoot && aSeat.HasHorseAtUpdate)
    {
        NiPoint3 late = ToLocal(horseRoot - aSeat.HorseAtUpdate, aSeat.HeadingAtUpdate);
        if (late.x * late.x + late.y * late.y + late.z * late.z > kMaxLateMove * kMaxLateMove)
            late = NiPoint3{};
        // Only the horse's own gait is predicted: forward, while it walks or runs. Anything else it moved by (a nudge
        // from the passenger's body, a slope) fed back into where the passenger went next frame, so that nudge grew
        // frame after frame: the horse slid sideways, standing or walking, at about 80 units/s.
        late.y = 0.f;
        late.z = 0.f;
        if (GetFloatVariable(apMount, "Speed") < kMoveStopSpeed)
            late.x = 0.f;
        aSeat.LateMove.x += (late.x - aSeat.LateMove.x) * kLateMoveSmoothing;
        aSeat.LateMove.y += (late.y - aSeat.LateMove.y) * kLateMoveSmoothing;
        aSeat.LateMove.z += (late.z - aSeat.LateMove.z) * kLateMoveSmoothing;
    }
    aSeat.HorseAtUpdate = apMount->position;
    aSeat.HeadingAtUpdate = cHeading;
    aSeat.HasHorseAtUpdate = true;
    const NiPoint3 cHorse = apMount->position + ToWorld(aSeat.LateMove, cHeading);
    const NiPoint3 cDrawnHorse = cHasHorseRoot ? horseRoot : apMount->position;

    // Where the driver sits on the horse, smoothed: the passenger is held to the horse, not to every wobble of the
    // driver's copy (which is moved on its own).
    NiPoint3 driverRoot;
    const bool cHasDriverRoot = pDriver && RootPosition(pDriver, driverRoot) && DistanceSquared(driverRoot, cDrawnHorse) < kMaxHipOffset * kMaxHipOffset;
    if (cHasDriverRoot)
    {
        const NiPoint3 cDriverLocal = ToLocal(driverRoot - cDrawnHorse, cHeading);
        if (!aSeat.HasDriverLocal)
            aSeat.DriverLocal = cDriverLocal;
        else
            aSeat.DriverLocal = aSeat.DriverLocal + (cDriverLocal - aSeat.DriverLocal) * kDriverLocalSmoothing;
        aSeat.HasDriverLocal = true;
    }

    // Turn the actor so that the body faces the horse's head: the pose may sit at an angle to the actor's heading.
    float bodyHeading = 0.f;
    if (BodyHeading(apPassenger, bodyHeading))
    {
        const float cYaw = WrapAngle(bodyHeading - aSeat.LastActorHeading);
        if (!aSeat.HasIdleYaw)
        {
            aSeat.IdleYaw = cYaw;
            aSeat.HasIdleYaw = true;
        }
        else
            aSeat.IdleYaw = WrapAngle(aSeat.IdleYaw + WrapAngle(cYaw - aSeat.IdleYaw) * kIdleYawSmoothing);
    }
    // The riding pose faces the actor's heading; only the cart idle sits at an angle to it.
    const float cActorHeading = WrapAngle(cHeading - (!aSeat.RiderPose && aSeat.HasIdleYaw ? aSeat.IdleYaw : 0.f));

    NiPoint3 feet;
    if (aSeat.RiderPose && aSeat.HasDriverLocal)
    {
        // Riding pose: same pose as the driver, so the passenger's feet (the actor's root) go where the driver's are,
        // moved back along the horse. The riding animation then moves the body with the gait, as it does the driver's.
        NiPoint3 local = aSeat.DriverLocal;
        local.x -= kSeatBack;
        local.z += kSeatUp;
        feet = cHorse + ToWorld(local, cHeading);
    }
    else
    {
        // Cart idle (or no driver skeleton): the hips go behind the driver's, the feet wherever the idle needs them.
        NiPoint3 seat;
        NiPoint3 driverHips;
        if (pDriver && NodePosition(pDriver, kHipNode, driverHips) && DistanceSquared(driverHips, cDrawnHorse) < kMaxHipOffset * kMaxHipOffset)
        {
            NiPoint3 local = ToLocal(driverHips - cDrawnHorse, cHeading);
            local.x -= kSeatBack;
            local.z += kSeatUp;
            seat = cHorse + ToWorld(local, cHeading);
        }
        else
            seat = cHorse + ToWorld(NiPoint3(glm::vec3(-kSeatBack, 0.f, kSeatHipHeight + kSeatUp)), cHeading);

        // Where the idle puts the hips from the feet, in the passenger's own axes.
        NiPoint3 hips;
        if (cHasPassengerRoot && NodePosition(apPassenger, kHipNode, hips) && DistanceSquared(hips, passengerRoot) < kMaxHipOffset * kMaxHipOffset)
        {
            const NiPoint3 cLocal = ToLocal(hips - passengerRoot, aSeat.LastActorHeading);
            if (!aSeat.HasHipOffset)
            {
                aSeat.HipOffset = cLocal;
                aSeat.HasHipOffset = true;
            }
            else
            {
                aSeat.HipOffset.x += (cLocal.x - aSeat.HipOffset.x) * kHipOffsetSmoothing;
                aSeat.HipOffset.y += (cLocal.y - aSeat.HipOffset.y) * kHipOffsetSmoothing;
                aSeat.HipOffset.z += (cLocal.z - aSeat.HipOffset.z) * kHipOffsetSmoothing;
            }
        }
        const NiPoint3 cHipOffset = aSeat.HasHipOffset ? aSeat.HipOffset : NiPoint3(glm::vec3(0.f, 0.f, kDefaultHipUp));
        feet = seat - ToWorld(cHipOffset, cActorHeading);
    }

    aHeading = cActorHeading;
    return feet;
}

void RideService::TakeOffHorse(uint32_t aPassengerId, Seat& aSeat) noexcept
{
    const bool cLocal = aPassengerId == m_transport.GetLocalPlayerId();

    if (aSeat.SeatedFormId != 0)
    {
        ReleaseCollisions(aSeat);
        s_seatedFormIds.erase(aSeat.SeatedFormId);
        if (Actor* pPassenger = Cast<Actor>(TESForm::GetById(aSeat.SeatedFormId)))
        {
            SetVehicle(pPassenger, nullptr);
            const bool cLeftRiding = aSeat.RiderPose && SendForcedAnimationEvent(pPassenger, kRiderStandEvent);
            const bool cStood = SendForcedAnimationEvent(pPassenger, kStandEvent);
            spdlog::info("[RideService]: {:X} gets off: {} {}, {} {}", pPassenger->formID, kRiderStandEvent, cLeftRiding ? "accepted" : "not sent/refused",
                         kStandEvent, cStood ? "accepted" : "refused");
            // Our own player lands beside the horse; other players' copies go back to following their owners.
            if (cLocal)
            {
                if (Actor* pMount = MountOf(aSeat.MountId))
                    pPassenger->ForcePosition(HorsePoint(pMount, 0.f, -kDismountSide, 0.f));
                s_watchPlayerUntil = std::chrono::steady_clock::now() + 1500ms;
            }
        }
        aSeat.SeatedFormId = 0;
    }

    if (cLocal && m_controlsDisabled)
    {
        if (auto* pInputManager = BSInputEnableManager::Get())
            pInputManager->EnableOtherEvent(kSeatedControls, true, true);
        m_controlsDisabled = false;
    }
    if (cLocal && m_cameraWasFirstPerson)
    {
        if (PlayerCamera* pCamera = PlayerCamera::Get())
            pCamera->ForceFirstPerson();
        m_cameraWasFirstPerson = false;
    }
}

void RideService::WatchLocalSeat() noexcept
{
    auto itor = m_seats.find(m_transport.GetLocalPlayerId());
    if (itor == m_seats.end() || itor->second.Phase == SeatPhase::Leaving)
        return;

    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || pPlayer->IsDead())
    {
        SendLeave();
        return;
    }

    // The ride is over when the driver got off, or the horse died or is gone from our world.
    Actor* pMount = MountOf(itor->second.MountId);
    const bool cHorseOk = pMount && !pMount->IsDead() && IsRiddenByRemotePlayer(pMount);
    const auto cNow = std::chrono::steady_clock::now();
    if (cHorseOk)
    {
        m_horseLost = false;
        return;
    }
    if (!m_horseLost)
    {
        m_horseLost = true;
        m_horseLostSince = cNow;
        return;
    }
    if (cNow - m_horseLostSince > kHorseLostGrace)
        SendLeave();
}

bool RideService::IsRiddenByRemotePlayer(Actor* apMount) const noexcept
{
    // The rider's client owns the horse they ride, so ours is a remote copy.
    if (!apMount || apMount->IsDead() || !apMount->GetExtension()->IsRemote())
        return false;

    // Ridden by another player, not by an NPC.
    auto view = m_world.view<FormIdComponent, PlayerComponent>();
    for (auto entity : view)
    {
        auto* pRider = Cast<Actor>(TESForm::GetById(view.get<FormIdComponent>(entity).Id));
        if (!pRider || pRider == apMount || pRider == PlayerCharacter::Get() || !SameSpace(pRider, apMount))
            continue;
        if (SitsOn(pRider, apMount))
            return true;
    }
    return false;
}

Actor* RideService::RiddenHorseNearby() const noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer)
        return nullptr;

    Actor* pBest = nullptr;
    float bestDistance = kBoardReach * kBoardReach;

    auto view = m_world.view<FormIdComponent, RemoteComponent>();
    for (auto entity : view)
    {
        auto* pActor = Cast<Actor>(TESForm::GetById(view.get<FormIdComponent>(entity).Id));
        if (!pActor || !pActor->IsMount() || !SameSpace(pActor, pPlayer))
            continue;
        const float cDistance = DistanceSquared(pActor->position, pPlayer->position);
        if (cDistance > bestDistance || !IsRiddenByRemotePlayer(pActor))
            continue;
        pBest = pActor;
        bestDistance = cDistance;
    }
    return pBest;
}

Actor* RideService::ActorOf(uint32_t aPlayerId) const noexcept
{
    if (aPlayerId == m_transport.GetLocalPlayerId())
        return PlayerCharacter::Get();

    auto view = m_world.view<FormIdComponent, PlayerComponent>();
    for (auto entity : view)
    {
        if (view.get<PlayerComponent>(entity).Id == aPlayerId)
            return Cast<Actor>(TESForm::GetById(view.get<FormIdComponent>(entity).Id));
    }
    return nullptr;
}

Actor* RideService::MountOf(uint32_t aServerId) const noexcept
{
    auto view = m_world.view<FormIdComponent>();
    for (auto entity : view)
    {
        uint32_t id = 0;
        if (const auto* pRemote = m_world.try_get<RemoteComponent>(entity))
            id = pRemote->Id;
        else if (const auto* pLocal = m_world.try_get<LocalComponent>(entity))
            id = pLocal->Id;
        else
            continue;

        if (id == aServerId)
            return Cast<Actor>(TESForm::GetById(view.get<FormIdComponent>(entity).Id));
    }
    return nullptr;
}

uint32_t RideService::ServerIdOf(const Actor* apActor) const noexcept
{
    auto view = m_world.view<FormIdComponent>();
    for (auto entity : view)
    {
        if (view.get<FormIdComponent>(entity).Id != apActor->formID)
            continue;
        if (const auto* pRemote = m_world.try_get<RemoteComponent>(entity))
            return pRemote->Id;
        if (const auto* pLocal = m_world.try_get<LocalComponent>(entity))
            return pLocal->Id;
        return 0;
    }
    return 0;
}

String RideService::NameOf(uint32_t aPlayerId) const noexcept
{
    const auto& players = m_world.GetPartyService().GetPlayers();
    if (auto itor = players.find(aPlayerId); itor != players.end())
        return itor->second;
    return "Another player";
}
