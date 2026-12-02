#pragma once

#include "Message.h"

#include <Structs/RideTypes.h>

struct NotifyRide final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyRide;

    NotifyRide()
        : ServerMessage(Opcode)
    {
    }

    virtual ~NotifyRide() = default;

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const NotifyRide& acRhs) const noexcept
    {
        return GetOpcode() == acRhs.GetOpcode() && Event == acRhs.Event && PassengerId == acRhs.PassengerId && DriverId == acRhs.DriverId && MountId == acRhs.MountId && Reason == acRhs.Reason;
    }

    RideEvent Event{};
    uint32_t PassengerId{}; // player id
    uint32_t DriverId{};    // player id
    uint32_t MountId{};     // server id of the horse
    RideReason Reason{};
};
