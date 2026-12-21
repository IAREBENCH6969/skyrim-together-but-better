#pragma once

#include "Message.h"

using TiltedPhoques::String;

// A player started or stopped an emote (see EmoteRequest): play it on our copy of them.
struct NotifyEmote final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyEmote;

    NotifyEmote()
        : ServerMessage(Opcode)
    {
    }

    virtual ~NotifyEmote() = default;

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const NotifyEmote& acRhs) const noexcept
    {
        return GetOpcode() == acRhs.GetOpcode() && PlayerId == acRhs.PlayerId && Event == acRhs.Event && Looping == acRhs.Looping;
    }

    uint32_t PlayerId{}; // the player who emotes
    String Event{};      // empty: they stopped
    bool Looping{};
};
