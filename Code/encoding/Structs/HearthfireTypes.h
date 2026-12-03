#pragma once

#include <TiltedCore/Buffer.hpp>
#include <TiltedCore/Stl.hpp>

using TiltedPhoques::String;
using TiltedPhoques::Vector;

// Hearthfire co-op: players see the homesteads (Lakeview Manor, Windstad Manor, Heljarchen Hall) other players built.
// A house is the set of pieces its quest switched on while it was built; HearthfirePayload carries which ones are on.

enum class HearthfireKind : uint8_t
{
    Hello,    // client: send me the houses you know
    State,    // client: my house and the pieces I built. server: the house as its owner built it (Owner)
    NotOwned, // client: I don't own this house (any more)
    Clear,    // server: nobody owns this house any more, show it as the game has it
    Count
};

struct HearthfirePayload
{
    bool operator==(const HearthfirePayload& acRhs) const noexcept = default;

    void Serialize(TiltedPhoques::Buffer::Writer& aWriter) const noexcept;
    void Deserialize(TiltedPhoques::Buffer::Reader& aReader) noexcept;

    HearthfireKind Kind{HearthfireKind::Hello};
    uint8_t House{};         // 0 Lakeview Manor, 1 Windstad Manor, 2 Heljarchen Hall
    String Owner{};          // server: the owner's name
    Vector<uint32_t> Built{}; // HearthFires.esm base ids of the house's references that are switched on, sorted
};
