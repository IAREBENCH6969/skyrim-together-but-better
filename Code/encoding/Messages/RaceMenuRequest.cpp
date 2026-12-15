#include <Messages/RaceMenuRequest.h>

void RaceMenuRequest::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Payload.Serialize(aWriter);
}

void RaceMenuRequest::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ClientMessage::DeserializeRaw(aReader);

    Payload.Deserialize(aReader);
}
