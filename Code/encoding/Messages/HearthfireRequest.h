#pragma once

#include "Message.h"
#include <Structs/HearthfireTypes.h>

// Sent by a client: its Hearthfire houses (or Hello when it connects).
struct HearthfireRequest final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kHearthfireRequest;

    HearthfireRequest()
        : ClientMessage(Opcode)
    {
    }

    virtual ~HearthfireRequest() = default;

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const HearthfireRequest& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && Payload == acRhs.Payload; }

    HearthfirePayload Payload{};
};
