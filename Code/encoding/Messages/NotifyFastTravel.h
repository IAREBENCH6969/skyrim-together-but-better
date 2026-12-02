#pragma once

#include "Message.h"

using TiltedPhoques::String;

// To the other members of a party: one of them fast traveled. Their client offers to join them there.
struct NotifyFastTravel final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyFastTravel;

    NotifyFastTravel()
        : ServerMessage(Opcode)
    {
    }

    virtual ~NotifyFastTravel() = default;

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const NotifyFastTravel& acRhs) const noexcept
    {
        return GetOpcode() == acRhs.GetOpcode() && PlayerId == acRhs.PlayerId && Username == acRhs.Username && Destination == acRhs.Destination;
    }

    uint32_t PlayerId{}; // the player who traveled
    String Username{};
    String Destination{};
};
