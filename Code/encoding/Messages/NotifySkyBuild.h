#pragma once

#include "Message.h"
#include <Structs/SkyBuildTypes.h>

// To clients: SkyBuild changes from another player, or the world's shared state after a Hello.
struct NotifySkyBuild final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifySkyBuild;

    NotifySkyBuild()
        : ServerMessage(Opcode)
    {
    }

    virtual ~NotifySkyBuild() = default;

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const NotifySkyBuild& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && Payload == acRhs.Payload; }

    SkyBuildPayload Payload{};
};
