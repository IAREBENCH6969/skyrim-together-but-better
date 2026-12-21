#include <Messages/EmoteRequest.h>
#include <TiltedCore/Serialization.hpp>

void EmoteRequest::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteString(aWriter, Event);
    Serialization::WriteBool(aWriter, Looping);
}

void EmoteRequest::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ClientMessage::DeserializeRaw(aReader);

    Event = Serialization::ReadString(aReader);
    Looping = Serialization::ReadBool(aReader);
}
