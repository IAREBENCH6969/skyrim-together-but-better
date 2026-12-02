#include <Messages/FastTravelRequest.h>
#include <TiltedCore/Serialization.hpp>

void FastTravelRequest::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteString(aWriter, Destination);
    Position.Serialize(aWriter);
}

void FastTravelRequest::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ClientMessage::DeserializeRaw(aReader);

    Destination = Serialization::ReadString(aReader);
    Position.Deserialize(aReader);
}
