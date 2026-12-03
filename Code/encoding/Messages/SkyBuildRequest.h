#pragma once

#include "Message.h"
#include <Structs/SkyBuildTypes.h>

// Sent by a client: something the local player built, moved, removed or sculpted with SkyBuild (or Hello when it connects).
struct SkyBuildRequest final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kSkyBuildRequest;

    SkyBuildRequest()
        : ClientMessage(Opcode)
    {
    }

    virtual ~SkyBuildRequest() = default;

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const SkyBuildRequest& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && Payload == acRhs.Payload; }

    SkyBuildPayload Payload{};
};
