#include <Structs/RaceMenuTypes.h>
#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

void RaceMenuPayload::Serialize(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    aWriter.WriteBits(static_cast<uint8_t>(Kind), 8);
    if (Kind != RaceMenuKind::Look)
        return;
    Serialization::WriteVarInt(aWriter, PlayerId);
    aWriter.WriteBits(Version, 32);
    Serialization::WriteVarInt(aWriter, RawSize);
    Serialization::WriteVarInt(aWriter, Part);
    Serialization::WriteVarInt(aWriter, Parts);
    Serialization::WriteString(aWriter, Data);
}

void RaceMenuPayload::Deserialize(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    uint64_t value = 0;
    aReader.ReadBits(value, 8);
    Kind = value < static_cast<uint64_t>(RaceMenuKind::Count) ? static_cast<RaceMenuKind>(value) : RaceMenuKind::Count;
    if (Kind != RaceMenuKind::Look)
        return;
    PlayerId = static_cast<uint32_t>(Serialization::ReadVarInt(aReader));
    value = 0;
    aReader.ReadBits(value, 32);
    Version = static_cast<uint32_t>(value);
    RawSize = static_cast<uint32_t>(Serialization::ReadVarInt(aReader));
    Part = static_cast<uint16_t>(Serialization::ReadVarInt(aReader));
    Parts = static_cast<uint16_t>(Serialization::ReadVarInt(aReader));
    Data = Serialization::ReadString(aReader);

    // A broken or hostile message: drop it.
    if (!Parts || Parts > kMaxParts || Part >= Parts || !RawSize || RawSize > kMaxRawSize || Data.size() > kPartSize)
        Kind = RaceMenuKind::Count;
}
