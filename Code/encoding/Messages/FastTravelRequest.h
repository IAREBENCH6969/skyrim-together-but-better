#pragma once

#include "Message.h"
#include <Structs/Vector3_NetQuantize.h>

using TiltedPhoques::String;

// Sent by a player's client when that player finished a fast travel from the map. The server tells the rest of their
// party, who can join them (see NotifyFastTravel).
struct FastTravelRequest final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kFastTravelRequest;

    FastTravelRequest()
        : ClientMessage(Opcode)
    {
    }

    virtual ~FastTravelRequest() = default;

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const FastTravelRequest& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && Destination == acRhs.Destination && Position == acRhs.Position; }

    // Where they arrived, as their game names it (location, else cell or worldspace).
    String Destination{};
    // Where they arrived. The server holds the news until their position stream shows them there, so a party
    // member who joins right away goes to the new place and not the old one.
    Vector3_NetQuantize Position{};
};
