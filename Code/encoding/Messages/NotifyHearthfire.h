#pragma once

#include "Message.h"
#include <Structs/HearthfireTypes.h>

// To clients: a Hearthfire house as its owner built it, or that nobody owns it any more.
struct NotifyHearthfire final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyHearthfire;

    NotifyHearthfire()
        : ServerMessage(Opcode)
    {
    }

    virtual ~NotifyHearthfire() = default;

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const NotifyHearthfire& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && Payload == acRhs.Payload; }

    HearthfirePayload Payload{};
};
