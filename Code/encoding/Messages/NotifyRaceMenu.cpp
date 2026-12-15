#include <Messages/NotifyRaceMenu.h>

void NotifyRaceMenu::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Payload.Serialize(aWriter);
}

void NotifyRaceMenu::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ServerMessage::DeserializeRaw(aReader);

    Payload.Deserialize(aReader);
}
