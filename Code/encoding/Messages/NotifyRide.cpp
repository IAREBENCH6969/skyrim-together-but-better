#include <Messages/NotifyRide.h>
#include <TiltedCore/Serialization.hpp>

void NotifyRide::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    aWriter.WriteBits(static_cast<uint8_t>(Event), 8);
    Serialization::WriteVarInt(aWriter, PassengerId);
    Serialization::WriteVarInt(aWriter, DriverId);
    Serialization::WriteVarInt(aWriter, MountId);
    aWriter.WriteBits(static_cast<uint8_t>(Reason), 8);
}

void NotifyRide::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ServerMessage::DeserializeRaw(aReader);

    uint64_t value = 0;
    aReader.ReadBits(value, 8);
    Event = static_cast<RideEvent>(value);
    PassengerId = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    DriverId = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    MountId = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    value = 0;
    aReader.ReadBits(value, 8);
    Reason = static_cast<RideReason>(value);
}
