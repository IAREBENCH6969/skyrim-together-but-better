#include <Messages/NotifySkyBuild.h>

void NotifySkyBuild::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Payload.Serialize(aWriter);
}

void NotifySkyBuild::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ServerMessage::DeserializeRaw(aReader);

    Payload.Deserialize(aReader);
}
