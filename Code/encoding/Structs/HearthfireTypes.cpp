#include <Structs/HearthfireTypes.h>
#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

namespace
{
// A house has under a thousand pieces; more is a broken or hostile message.
constexpr uint64_t kMaxBuilt = 4096;
} // namespace

void HearthfirePayload::Serialize(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    aWriter.WriteBits(static_cast<uint8_t>(Kind), 8);
    aWriter.WriteBits(House, 8);
    Serialization::WriteString(aWriter, Owner);
    Serialization::WriteVarInt(aWriter, Built.size());
    // Sorted ids: each one as its distance from the previous keeps them to a byte or two.
    uint32_t previous = 0;
    for (uint32_t id : Built)
    {
        Serialization::WriteVarInt(aWriter, id - previous);
        previous = id;
    }
}

void HearthfirePayload::Deserialize(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    uint64_t value = 0;
    aReader.ReadBits(value, 8);
    Kind = value < static_cast<uint64_t>(HearthfireKind::Count) ? static_cast<HearthfireKind>(value) : HearthfireKind::Count;
    value = 0;
    aReader.ReadBits(value, 8);
    House = static_cast<uint8_t>(value);
    Owner = Serialization::ReadString(aReader);
    const uint64_t cCount = Serialization::ReadVarInt(aReader);
    Built.clear();
    if (cCount > kMaxBuilt)
    {
        Kind = HearthfireKind::Count;
        return;
    }
    Built.reserve(static_cast<size_t>(cCount));
    uint32_t previous = 0;
    for (uint64_t i = 0; i < cCount; ++i)
    {
        previous += static_cast<uint32_t>(Serialization::ReadVarInt(aReader));
        Built.push_back(previous);
    }
}
