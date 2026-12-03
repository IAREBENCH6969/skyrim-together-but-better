#include <Structs/SkyBuildTypes.h>
#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

namespace
{
void WriteFloats(TiltedPhoques::Buffer::Writer& aWriter, const float* acpValues, size_t aCount) noexcept
{
    for (size_t i = 0; i < aCount; ++i)
        Serialization::WriteFloat(aWriter, acpValues[i]);
}

void ReadFloats(TiltedPhoques::Buffer::Reader& aReader, float* apValues, size_t aCount) noexcept
{
    for (size_t i = 0; i < aCount; ++i)
        apValues[i] = Serialization::ReadFloat(aReader);
}

// Grid positions can be negative; zigzag keeps them short as var ints.
uint64_t Zigzag(int32_t aValue) noexcept
{
    return (static_cast<uint64_t>(static_cast<uint32_t>(aValue)) << 1) ^ static_cast<uint64_t>(static_cast<int64_t>(aValue) >> 63);
}

int32_t Unzigzag(uint64_t aValue) noexcept
{
    return static_cast<int32_t>(static_cast<uint32_t>(aValue >> 1) ^ (0u - static_cast<uint32_t>(aValue & 1)));
}
} // namespace

void SkyBuildObjectData::Serialize(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, TagGroup);
    Serialization::WriteVarInt(aWriter, TagId);
    Serialization::WriteVarInt(aWriter, BuildingGroup);
    Serialization::WriteVarInt(aWriter, BuildingId);
    Base.Serialize(aWriter);
    Cell.Serialize(aWriter);
    World.Serialize(aWriter);
    WriteFloats(aWriter, Position, 3);
    WriteFloats(aWriter, Rotation, 3);
    Serialization::WriteFloat(aWriter, Scale);
    WriteFloats(aWriter, BuildingOrigin, 3);
    Serialization::WriteFloat(aWriter, BuildingYaw);
    for (int32_t value : Grid)
        Serialization::WriteVarInt(aWriter, Zigzag(value));
    Serialization::WriteBool(aWriter, SideY);
    Serialization::WriteString(aWriter, Identity);
}

void SkyBuildObjectData::Deserialize(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    TagGroup = Serialization::ReadVarInt(aReader);
    TagId = Serialization::ReadVarInt(aReader);
    BuildingGroup = Serialization::ReadVarInt(aReader);
    BuildingId = Serialization::ReadVarInt(aReader);
    Base.Deserialize(aReader);
    Cell.Deserialize(aReader);
    World.Deserialize(aReader);
    ReadFloats(aReader, Position, 3);
    ReadFloats(aReader, Rotation, 3);
    Scale = Serialization::ReadFloat(aReader);
    ReadFloats(aReader, BuildingOrigin, 3);
    BuildingYaw = Serialization::ReadFloat(aReader);
    for (int32_t& value : Grid)
        value = Unzigzag(Serialization::ReadVarInt(aReader));
    SideY = Serialization::ReadBool(aReader);
    Identity = Serialization::ReadString(aReader);
}

void SkyBuildPayload::Serialize(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, static_cast<uint8_t>(Kind));
    switch (Kind)
    {
    case SkyBuildKind::Hello: Serialization::WriteVarInt(aWriter, Group); break;
    case SkyBuildKind::Object:
    case SkyBuildKind::Remove: Object.Serialize(aWriter); break;
    case SkyBuildKind::TerrainPart:
        Cell.Serialize(aWriter);
        World.Serialize(aWriter);
        Serialization::WriteVarInt(aWriter, Transfer);
        Serialization::WriteVarInt(aWriter, Part);
        Serialization::WriteVarInt(aWriter, Parts);
        Serialization::WriteVarInt(aWriter, RawSize);
        Serialization::WriteString(aWriter, Data);
        break;
    case SkyBuildKind::TerrainRestore:
        Cell.Serialize(aWriter);
        World.Serialize(aWriter);
        break;
    default: break;
    }
}

void SkyBuildPayload::Deserialize(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    const auto cKind = Serialization::ReadVarInt(aReader);
    Kind = cKind < static_cast<uint64_t>(SkyBuildKind::Count) ? static_cast<SkyBuildKind>(cKind) : SkyBuildKind::Count;
    switch (Kind)
    {
    case SkyBuildKind::Hello: Group = Serialization::ReadVarInt(aReader); break;
    case SkyBuildKind::Object:
    case SkyBuildKind::Remove: Object.Deserialize(aReader); break;
    case SkyBuildKind::TerrainPart:
        Cell.Deserialize(aReader);
        World.Deserialize(aReader);
        Transfer = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
        Part = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
        Parts = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
        RawSize = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
        Data = Serialization::ReadString(aReader);
        break;
    case SkyBuildKind::TerrainRestore:
        Cell.Deserialize(aReader);
        World.Deserialize(aReader);
        break;
    default: break;
    }
}
