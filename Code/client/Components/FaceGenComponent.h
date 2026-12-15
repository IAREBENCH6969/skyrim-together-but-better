#pragma once

#ifndef TP_INTERNAL_COMPONENTS_GUARD
#error Include Components.h instead
#endif

#include <Structs/Tints.h>

struct FaceGenComponent
{
    FaceGenComponent() noexcept {}

    bool Generated{false};
    // The head geometry the tints were put on: when the head is rebuilt (RaceMenu presets, 3D reloads) it's new
    // geometry that needs them again.
    const void* FaceGeometry{nullptr};
    Tints FaceTints{};
};
