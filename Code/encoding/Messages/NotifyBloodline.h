#pragma once

#include "Message.h"

#include <Structs/BloodlineTypes.h>

struct NotifyBloodline final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyBloodline;

    NotifyBloodline()
        : ServerMessage(Opcode)
    {
    }

    virtual ~NotifyBloodline() = default;

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const NotifyBloodline& acRhs) const noexcept
    {
        return GetOpcode() == acRhs.GetOpcode() && Event == acRhs.Event && PlayerId == acRhs.PlayerId && TargetId == acRhs.TargetId && Gift == acRhs.Gift && State == acRhs.State && Reason == acRhs.Reason && Form == acRhs.Form;
    }

    BloodlineEvent Event{};
    uint32_t PlayerId{};
    uint32_t TargetId{}; // Feed only: the player who receives Gift
    BloodGift Gift{};
    Bloodline State{};
    BloodlineCloseReason Reason{};
    BloodForm Form{};
};
