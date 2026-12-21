#include <Messages/NotifyEmote.h>
#include <TiltedCore/Serialization.hpp>

void NotifyEmote::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, PlayerId);
    Serialization::WriteString(aWriter, Event);
    Serialization::WriteBool(aWriter, Looping);
}

void NotifyEmote::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ServerMessage::DeserializeRaw(aReader);

    PlayerId = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    Event = Serialization::ReadString(aReader);
    Looping = Serialization::ReadBool(aReader);
}
