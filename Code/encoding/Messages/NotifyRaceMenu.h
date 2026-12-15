#pragma once

#include "Message.h"
#include <Structs/RaceMenuTypes.h>

// To clients: a part of another player's RaceMenu look.
struct NotifyRaceMenu final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyRaceMenu;

    NotifyRaceMenu()
        : ServerMessage(Opcode)
    {
    }

    virtual ~NotifyRaceMenu() = default;

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const NotifyRaceMenu& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && Payload == acRhs.Payload; }

    RaceMenuPayload Payload{};
};
