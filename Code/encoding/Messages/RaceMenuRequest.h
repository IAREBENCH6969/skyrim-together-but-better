#pragma once

#include "Message.h"
#include <Structs/RaceMenuTypes.h>

// Sent by a client: a part of its RaceMenu look (or Hello when it connects).
struct RaceMenuRequest final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kRaceMenuRequest;

    RaceMenuRequest()
        : ClientMessage(Opcode)
    {
    }

    virtual ~RaceMenuRequest() = default;

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const RaceMenuRequest& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && Payload == acRhs.Payload; }

    RaceMenuPayload Payload{};
};
