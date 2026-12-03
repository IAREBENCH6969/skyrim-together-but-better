#include <Messages/NotifyHearthfire.h>

void NotifyHearthfire::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Payload.Serialize(aWriter);
}

void NotifyHearthfire::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ServerMessage::DeserializeRaw(aReader);

    Payload.Deserialize(aReader);
}
