#pragma once

#include "Message.h"

#include <Structs/BloodlineTypes.h>

struct BloodlineRequest final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kBloodlineRequest;

    BloodlineRequest()
        : ClientMessage(Opcode)
    {
    }

    virtual ~BloodlineRequest() = default;

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const BloodlineRequest& acRhs) const noexcept
    {
        return GetOpcode() == acRhs.GetOpcode() && Action == acRhs.Action && PlayerId == acRhs.PlayerId && Gift == acRhs.Gift && State == acRhs.State && Reason == acRhs.Reason && Form == acRhs.Form;
    }

    BloodlineAction Action{};
    uint32_t PlayerId{};
    BloodGift Gift{};
    Bloodline State{};
    BloodlineCloseReason Reason{};
    BloodForm Form{};
};
