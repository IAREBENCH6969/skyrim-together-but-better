#pragma once

#include "Message.h"

using TiltedPhoques::String;

// The local player started an emote from the emote wheel, or stopped it. The server passes it on to everyone else
// (see NotifyEmote), whose clients play it on their copy of the player.
struct EmoteRequest final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kEmoteRequest;

    EmoteRequest()
        : ClientMessage(Opcode)
    {
    }

    virtual ~EmoteRequest() = default;

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const EmoteRequest& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && Event == acRhs.Event && Looping == acRhs.Looping; }

    // The animation event the emote sends to the character's behavior graph; empty to stop the current emote.
    String Event{};
    // The emote holds a pose until stopped (sitting, playing the lute...), rather than playing once.
    bool Looping{};
};
