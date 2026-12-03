#pragma once

#include <Structs/GameId.h>

using TiltedPhoques::String;

// SkyBuild (Nexus 196275) co-op sync. SkyBuild lets players build houses and sculpt terrain; with its co-op bridge
// (SkyBuildCoop_GetAPI, exported by a patched SkyBuild.dll) the client reports what the local player builds and
// applies what others build. The server keeps the shared state of its world and hands it to players who join.

// What a SkyBuildRequest / NotifySkyBuild carries.
enum class SkyBuildKind : uint8_t
{
    Hello,          // client: I have SkyBuild, send me the world. server: the world's group id (Group).
    Object,         // a shared object was placed or moved (Object)
    Remove,         // a shared object was removed (Object.TagGroup / TagId)
    TerrainPart,    // one part of a cell's edited terrain (Cell, World, Transfer, Part, Parts, RawSize, Data)
    TerrainRestore, // a cell went back to the original landscape (Cell)
    SnapshotDone,   // server: everything the world had was sent (after a Hello)
    Count
};

// One shared SkyBuild object, with form ids as server ids.
struct SkyBuildObjectData
{
    bool operator==(const SkyBuildObjectData& acRhs) const noexcept = default;

    void Serialize(TiltedPhoques::Buffer::Writer& aWriter) const noexcept;
    void Deserialize(TiltedPhoques::Buffer::Reader& aReader) noexcept;

    uint64_t TagGroup{};
    uint64_t TagId{};
    uint64_t BuildingGroup{};
    uint64_t BuildingId{};
    GameId Base{};
    GameId Cell{};
    GameId World{}; // empty in interiors
    float Position[3]{};
    float Rotation[3]{};
    float Scale{1.f};
    float BuildingOrigin[3]{};
    float BuildingYaw{};
    int32_t Grid[3]{};
    bool SideY{};
    String Identity{}; // 32 bytes: pack id then item id
};

// Everything a SkyBuild message can carry; which fields count depends on Kind.
struct SkyBuildPayload
{
    bool operator==(const SkyBuildPayload& acRhs) const noexcept = default;

    void Serialize(TiltedPhoques::Buffer::Writer& aWriter) const noexcept;
    void Deserialize(TiltedPhoques::Buffer::Reader& aReader) noexcept;

    SkyBuildKind Kind{SkyBuildKind::Hello};
    uint64_t Group{};
    SkyBuildObjectData Object{};
    GameId Cell{};
    GameId World{};
    uint32_t Transfer{};
    uint32_t Part{};
    uint32_t Parts{};
    uint32_t RawSize{}; // size of the whole cell's terrain before compression
    String Data{};      // this part of the zlib-compressed terrain
};
