#include <Messages/HearthfireRequest.h>

void HearthfireRequest::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Payload.Serialize(aWriter);
}

void HearthfireRequest::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ClientMessage::DeserializeRaw(aReader);

    Payload.Deserialize(aReader);
}
