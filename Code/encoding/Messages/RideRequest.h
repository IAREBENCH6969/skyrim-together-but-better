#pragma once

#include "Message.h"

#include <Structs/RideTypes.h>

struct RideRequest final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kRideRequest;

    RideRequest()
        : ClientMessage(Opcode)
    {
    }

    virtual ~RideRequest() = default;

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const RideRequest& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && Action == acRhs.Action && MountId == acRhs.MountId; }

    RideAction Action{};
    uint32_t MountId{}; // Board only: the server id of the horse
};
