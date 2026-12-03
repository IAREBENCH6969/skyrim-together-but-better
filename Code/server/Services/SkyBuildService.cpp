#include <Services/SkyBuildService.h>

#include <GameServer.h>
#include <World.h>

#include <Events/PlayerLeaveEvent.h>
#include <Events/UpdateEvent.h>

#include <Messages/SkyBuildRequest.h>

#include <TiltedCore/Serialization.hpp>

#include <filesystem>
#include <fstream>
#include <random>

using TiltedPhoques::Serialization;

namespace
{
constexpr char kStateFile[] = "skybuild_world.bin";
constexpr uint32_t kStateMagic = 0x31424B53; // "SKB1"
// Changes are written this long after the last one, so a held brush doesn't rewrite the file all the time.
constexpr uint64_t kSaveDelayMs = 3000;
// Terrain goes to clients in parts this big (the client's own uploads are smaller).
constexpr size_t kPartSize = 200 * 1024;
// Limits on what a client may send.
constexpr uint32_t kMaxParts = 2048;
constexpr uint32_t kMaxRawSize = 256u * 1024 * 1024;
constexpr size_t kMaxObjects = 200000;
constexpr size_t kMaxTerrainCells = 4096;
constexpr uint64_t kIncomingTimeoutMs = 120000;
} // namespace

SkyBuildService::SkyBuildService(World& aWorld, entt::dispatcher& aDispatcher) noexcept
    : m_world(aWorld)
    , m_updateConnection(aDispatcher.sink<UpdateEvent>().connect<&SkyBuildService::OnUpdate>(this))
    , m_playerLeaveConnection(aDispatcher.sink<PlayerLeaveEvent>().connect<&SkyBuildService::OnPlayerLeave>(this))
    , m_requestConnection(aDispatcher.sink<PacketEvent<SkyBuildRequest>>().connect<&SkyBuildService::OnRequest>(this))
{
    Load();
    if (!m_group)
    {
        std::random_device random;
        while (!m_group)
            m_group = (static_cast<uint64_t>(random()) << 32) | random();
        m_dirty = true;
        Save();
    }
    spdlog::info("[SkyBuildService]: world {:016X} with {} object(s) and {} terrain cell(s)", m_group, m_objects.size(), m_terrain.size());
}

SkyBuildService::~SkyBuildService() noexcept
{
    Save();
}

void SkyBuildService::OnUpdate(const UpdateEvent&) noexcept
{
    const uint64_t cTick = GameServer::Get()->GetTick();
    if (m_dirty && cTick >= m_dirtyTick + kSaveDelayMs)
        Save();

    for (auto itor = m_incoming.begin(); itor != m_incoming.end();)
    {
        if (cTick > itor->second.StartTick + kIncomingTimeoutMs)
            itor = m_incoming.erase(itor);
        else
            ++itor;
    }
}

void SkyBuildService::OnPlayerLeave(const PlayerLeaveEvent& acEvent) noexcept
{
    const uint32_t cId = acEvent.pPlayer->GetId();
    m_players.erase(cId);
    for (auto itor = m_incoming.begin(); itor != m_incoming.end();)
    {
        if (static_cast<uint32_t>(itor->first >> 32) == cId)
            itor = m_incoming.erase(itor);
        else
            ++itor;
    }
}

void SkyBuildService::OnRequest(const PacketEvent<SkyBuildRequest>& acPacket) noexcept
{
    Player* pPlayer = acPacket.pPlayer;
    const uint32_t cId = pPlayer->GetId();
    const SkyBuildPayload& cPayload = acPacket.Packet.Payload;

    if (cPayload.Kind == SkyBuildKind::Hello)
    {
        m_players.insert(cId);
        SendWorld(pPlayer);
        return;
    }
    if (!m_players.contains(cId))
    {
        spdlog::warn("[SkyBuildService]: player {} sent SkyBuild changes without a Hello", cId);
        return;
    }

    NotifySkyBuild notify;
    notify.Payload = cPayload;

    switch (cPayload.Kind)
    {
    case SkyBuildKind::Object:
    {
        const auto& cObject = cPayload.Object;
        if (cObject.TagGroup != m_group || !cObject.TagId || !cObject.Base || !cObject.Cell)
        {
            spdlog::warn("[SkyBuildService]: player {} sent an object of another world or without forms", cId);
            return;
        }
        if (!m_objects.contains(cObject.TagId) && m_objects.size() >= kMaxObjects)
            return;
        m_objects[cObject.TagId] = cObject;
        spdlog::debug("[SkyBuildService]: player {} placed or moved object {:016X}", cId, cObject.TagId);
        break;
    }
    case SkyBuildKind::Remove:
        if (cPayload.Object.TagGroup != m_group || !m_objects.erase(cPayload.Object.TagId))
            return;
        spdlog::debug("[SkyBuildService]: player {} removed object {:016X}", cId, cPayload.Object.TagId);
        break;
    case SkyBuildKind::TerrainRestore:
        m_terrain.erase(cPayload.Cell);
        spdlog::info("[SkyBuildService]: player {} restored terrain cell {:X}", cId, cPayload.Cell.LogFormat());
        break;
    case SkyBuildKind::TerrainPart:
    {
        if (!cPayload.Cell || !cPayload.Parts || cPayload.Parts > kMaxParts || cPayload.Part >= cPayload.Parts || !cPayload.RawSize || cPayload.RawSize > kMaxRawSize)
            return;
        const uint64_t cKey = (static_cast<uint64_t>(cId) << 32) | cPayload.Transfer;
        auto& incoming = m_incoming[cKey];
        if (incoming.Parts == 0)
        {
            incoming.Cell = cPayload.Cell;
            incoming.World = cPayload.World;
            incoming.RawSize = cPayload.RawSize;
            incoming.Parts = cPayload.Parts;
            incoming.Data.resize(cPayload.Parts);
            incoming.StartTick = GameServer::Get()->GetTick();
        }
        if (incoming.Parts != cPayload.Parts || incoming.Cell != cPayload.Cell || !incoming.Data[cPayload.Part].empty())
            return;
        incoming.Data[cPayload.Part] = cPayload.Data;
        if (++incoming.Received < incoming.Parts)
            return;

        TerrainCell terrain;
        terrain.World = incoming.World;
        terrain.RawSize = incoming.RawSize;
        for (const auto& part : incoming.Data)
            terrain.Data += part;
        const GameId cCell = incoming.Cell;
        m_incoming.erase(cKey);
        if (!m_terrain.contains(cCell) && m_terrain.size() >= kMaxTerrainCells)
            return;
        spdlog::info("[SkyBuildService]: player {} sculpted terrain cell {:X} ({} bytes compressed)", cId, cCell.LogFormat(), terrain.Data.size());
        m_terrain[cCell] = terrain;
        RelayTerrain(cCell, terrain, cId);
        m_dirty = true;
        m_dirtyTick = GameServer::Get()->GetTick();
        return;
    }
    default: return;
    }

    m_dirty = true;
    m_dirtyTick = GameServer::Get()->GetTick();
    Relay(notify, cId);
}

void SkyBuildService::SendWorld(Player* apPlayer) noexcept
{
    NotifySkyBuild hello;
    hello.Payload.Kind = SkyBuildKind::Hello;
    hello.Payload.Group = m_group;
    apPlayer->Send(hello);

    for (const auto& [id, object] : m_objects)
    {
        NotifySkyBuild notify;
        notify.Payload.Kind = SkyBuildKind::Object;
        notify.Payload.Object = object;
        apPlayer->Send(notify);
    }
    for (const auto& [cell, terrain] : m_terrain)
        SendTerrain(apPlayer, cell, terrain);

    NotifySkyBuild done;
    done.Payload.Kind = SkyBuildKind::SnapshotDone;
    done.Payload.Group = m_group;
    apPlayer->Send(done);

    spdlog::info("[SkyBuildService]: sent player {} the world ({} object(s), {} terrain cell(s))", apPlayer->GetId(), m_objects.size(), m_terrain.size());
}

void SkyBuildService::SendTerrain(Player* apPlayer, const GameId& acCell, const TerrainCell& acTerrain) noexcept
{
    const size_t cSize = acTerrain.Data.size();
    const uint32_t cParts = static_cast<uint32_t>(std::max<size_t>(1, (cSize + kPartSize - 1) / kPartSize));
    const uint32_t cTransfer = m_nextTransfer++;
    for (uint32_t part = 0; part < cParts; ++part)
    {
        NotifySkyBuild notify;
        notify.Payload.Kind = SkyBuildKind::TerrainPart;
        notify.Payload.Cell = acCell;
        notify.Payload.World = acTerrain.World;
        notify.Payload.Transfer = cTransfer;
        notify.Payload.Part = part;
        notify.Payload.Parts = cParts;
        notify.Payload.RawSize = acTerrain.RawSize;
        notify.Payload.Data = acTerrain.Data.substr(part * kPartSize, kPartSize);
        apPlayer->Send(notify);
    }
}

void SkyBuildService::Relay(const NotifySkyBuild& acNotify, uint32_t aFromId) const noexcept
{
    for (uint32_t id : m_players)
    {
        if (id == aFromId)
            continue;
        if (Player* pPlayer = m_world.GetPlayerManager().GetById(id))
            pPlayer->Send(acNotify);
    }
}

void SkyBuildService::RelayTerrain(const GameId& acCell, const TerrainCell& acTerrain, uint32_t aFromId) noexcept
{
    for (uint32_t id : m_players)
    {
        if (id == aFromId)
            continue;
        if (Player* pPlayer = m_world.GetPlayerManager().GetById(id))
            SendTerrain(pPlayer, acCell, acTerrain);
    }
}

void SkyBuildService::Load() noexcept
{
    std::error_code error;
    const auto cSize = std::filesystem::file_size(kStateFile, error);
    if (error || cSize < 16)
        return;

    std::ifstream file(kStateFile, std::ios::binary);
    TiltedPhoques::Vector<uint8_t> bytes(cSize);
    if (!file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(cSize)))
        return;

    TiltedPhoques::ViewBuffer view(bytes.data(), bytes.size());
    TiltedPhoques::Buffer::Reader reader(&view);
    uint64_t magic{};
    reader.ReadBits(magic, 32);
    if (magic != kStateMagic)
    {
        spdlog::error("[SkyBuildService]: {} isn't a SkyBuild world file, starting a new world", kStateFile);
        return;
    }
    m_group = Serialization::ReadVarInt(reader);
    const uint64_t cObjects = Serialization::ReadVarInt(reader);
    for (uint64_t i = 0; i < cObjects && i < kMaxObjects; ++i)
    {
        SkyBuildObjectData object;
        object.Deserialize(reader);
        if (object.TagId)
            m_objects[object.TagId] = object;
    }
    const uint64_t cCells = Serialization::ReadVarInt(reader);
    for (uint64_t i = 0; i < cCells && i < kMaxTerrainCells; ++i)
    {
        GameId cell;
        TerrainCell terrain;
        cell.Deserialize(reader);
        terrain.World.Deserialize(reader);
        terrain.RawSize = Serialization::ReadVarInt(reader) & 0xFFFFFFFF;
        terrain.Data = Serialization::ReadString(reader);
        if (cell && !terrain.Data.empty())
            m_terrain[cell] = std::move(terrain);
    }
}

void SkyBuildService::Save() noexcept
{
    if (!m_dirty)
        return;
    m_dirty = false;

    size_t size = 64 + m_objects.size() * 256;
    for (const auto& [cell, terrain] : m_terrain)
        size += 64 + terrain.Data.size();

    TiltedPhoques::Buffer buffer(size);
    TiltedPhoques::Buffer::Writer writer(&buffer);
    writer.WriteBits(kStateMagic, 32);
    Serialization::WriteVarInt(writer, m_group);
    Serialization::WriteVarInt(writer, m_objects.size());
    for (const auto& [id, object] : m_objects)
        object.Serialize(writer);
    Serialization::WriteVarInt(writer, m_terrain.size());
    for (const auto& [cell, terrain] : m_terrain)
    {
        cell.Serialize(writer);
        terrain.World.Serialize(writer);
        Serialization::WriteVarInt(writer, terrain.RawSize);
        Serialization::WriteString(writer, terrain.Data);
    }

    const std::string cTemp = std::string(kStateFile) + ".tmp";
    {
        std::ofstream file(cTemp, std::ios::binary | std::ios::trunc);
        file.write(reinterpret_cast<const char*>(buffer.GetWriteData()), static_cast<std::streamsize>(writer.Size()));
        if (!file)
        {
            spdlog::error("[SkyBuildService]: couldn't write {}", cTemp);
            return;
        }
    }
    std::error_code error;
    std::filesystem::rename(cTemp, kStateFile, error);
    if (error)
        spdlog::error("[SkyBuildService]: couldn't replace {}: {}", kStateFile, error.message());
}
