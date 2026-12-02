#include <Messages/RideRequest.h>
#include <TiltedCore/Serialization.hpp>

void RideRequest::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    aWriter.WriteBits(static_cast<uint8_t>(Action), 8);
    Serialization::WriteVarInt(aWriter, MountId);
}

void RideRequest::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ClientMessage::DeserializeRaw(aReader);

    uint64_t value = 0;
    aReader.ReadBits(value, 8);
    Action = static_cast<RideAction>(value);
    MountId = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
}
