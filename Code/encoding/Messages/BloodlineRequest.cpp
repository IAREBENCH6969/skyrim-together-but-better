#include <Messages/BloodlineRequest.h>
#include <TiltedCore/Serialization.hpp>

void BloodlineRequest::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    aWriter.WriteBits(static_cast<uint8_t>(Action), 8);
    Serialization::WriteVarInt(aWriter, PlayerId);
    aWriter.WriteBits(static_cast<uint8_t>(Gift), 8);
    aWriter.WriteBits(static_cast<uint8_t>(State), 8);
    aWriter.WriteBits(static_cast<uint8_t>(Reason), 8);
    aWriter.WriteBits(static_cast<uint8_t>(Form), 8);
}

void BloodlineRequest::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ClientMessage::DeserializeRaw(aReader);

    uint64_t value = 0;
    aReader.ReadBits(value, 8);
    Action = static_cast<BloodlineAction>(value);
    PlayerId = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    value = 0;
    aReader.ReadBits(value, 8);
    Gift = static_cast<BloodGift>(value);
    value = 0;
    aReader.ReadBits(value, 8);
    State = static_cast<Bloodline>(value);
    value = 0;
    aReader.ReadBits(value, 8);
    Reason = static_cast<BloodlineCloseReason>(value);
    value = 0;
    aReader.ReadBits(value, 8);
    Form = static_cast<BloodForm>(value);
}
