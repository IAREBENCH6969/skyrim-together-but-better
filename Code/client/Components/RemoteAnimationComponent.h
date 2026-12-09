#pragma once

#ifndef TP_INTERNAL_COMPONENTS_GUARD
#error Include Components.h instead
#endif

struct RemoteAnimationComponent
{
    List<ActionEvent> TimePoints;
    ActionEvent LastRanAction;
    ActionEvent LastProcessedAction;
    uint32_t ReplayCount;
    bool ResetAnimationGraphForReplay{false};
    // Frames a refused mount (HorseEnter) has been tried again, see AnimationSystem::Update.
    uint32_t MountRetries{0};
};
