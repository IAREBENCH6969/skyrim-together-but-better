#pragma once

#include <Games/Primitives.h>
#include <Havok/hkStepInfo.h>

struct bhkCharacterController : NiRefObject
{
    // Some of the CHARACTER_FLAGS (CommonLibSSE names; not verified in the binary).
    enum Flags : uint32_t
    {
        kQuadruped = 1u << 0,
        kNotPushable = 1u << 14,
        kNoCharacterCollisions = 1u << 27,
        kNotPushablePermanent = 1u << 28,
    };

    bool UpdateStepTiming(float aMovementDeltaTime = 0.f) noexcept;

    uint8_t pad10[0x80 - 0x10];
    hkStepInfo stepInfo;
    uint8_t pad90[0x218 - 0x90];
    uint32_t flags;
};

static_assert(offsetof(bhkCharacterController, stepInfo) == 0x80);
static_assert(offsetof(bhkCharacterController, stepInfo) + offsetof(hkStepInfo, deltaTime) == 0x88);
static_assert(offsetof(bhkCharacterController, stepInfo) + offsetof(hkStepInfo, invDeltaTime) == 0x8C);
static_assert(offsetof(bhkCharacterController, flags) == 0x218);
