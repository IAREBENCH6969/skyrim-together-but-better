#include <TiltedOnlinePCH.h>

#include <Services/SkyBuildService.h>

#include <Services/TransportService.h>
#include <World.h>

#include <Events/ConnectedEvent.h>
#include <Events/DisconnectedEvent.h>
#include <Events/UpdateEvent.h>
#include <Messages/NotifySkyBuild.h>
#include <Messages/SkyBuildRequest.h>

#include <Utils.h>

#include <zlib.h>

#include <cstring>

namespace
{
// The client's send buffer is 64 KB; terrain goes up in parts that fit.
constexpr size_t kUploadPartSize = 48 * 1024;
constexpr uint32_t kMaxEventsPerUpdate = 64;
constexpr uint32_t kMaxRawSize = 256u * 1024 * 1024;
constexpr auto kLookupInterval = std::chrono::seconds(5);
} // namespace

SkyBuildService::SkyBuildService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept
    : m_world(aWorld)
    , m_transport(aTransport)
{
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&SkyBuildService::OnUpdate>(this);
    m_connectedConnection = aDispatcher.sink<ConnectedEvent>().connect<&SkyBuildService::OnConnected>(this);
    m_disconnectedConnection = aDispatcher.sink<DisconnectedEvent>().connect<&SkyBuildService::OnDisconnected>(this);
    m_notifyConnection = aDispatcher.sink<NotifySkyBuild>().connect<&SkyBuildService::OnNotify>(this);
}

bool SkyBuildService::FindBridge() noexcept
{
    if (m_pApi)
        return true;
    const auto cNow = std::chrono::steady_clock::now();
    if (cNow < m_nextLookup)
        return false;
    m_nextLookup = cNow + kLookupInterval;

    HMODULE hSkyBuild = GetModuleHandleW(L"SkyBuild.dll");
    if (!hSkyBuild)
        return false;

    const auto getApi = reinterpret_cast<SkyBuildCoop_GetAPI_t>(GetProcAddress(hSkyBuild, "SkyBuildCoop_GetAPI"));
    m_pApi = getApi ? getApi(SKYBUILD_COOP_API_VERSION) : nullptr;
    if (m_pApi)
    {
        spdlog::info("[SkyBuildService]: found SkyBuild's co-op bridge (version {})", m_pApi->version);
        return true;
    }

    if (!m_warnedNoBridge)
    {
        m_warnedNoBridge = true;
        spdlog::warn("[SkyBuildService]: SkyBuild.dll is loaded but has no co-op bridge; buildings won't be shared");
        Utils::ShowHudMessage("SkyBuild needs its co-op patch for other players to see your buildings.");
    }
    return false;
}

void SkyBuildService::OnUpdate(const UpdateEvent&) noexcept
{
    if (!m_transport.IsOnline())
        return;
    if (!FindBridge())
        return;
    if (!m_helloSent)
        SendHello();
    if (m_group)
        SendLocalChanges();
}

void SkyBuildService::OnConnected(const ConnectedEvent&) noexcept
{
    m_helloSent = false;
    m_group = 0;
    if (FindBridge())
        SendHello();
}

void SkyBuildService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    if (m_pApi)
        m_pApi->SetGroup(0);
    m_group = 0;
    m_helloSent = false;
    m_receivingSnapshot = false;
    m_snapshotTags.clear();
    m_incoming.clear();
}

void SkyBuildService::SendHello() noexcept
{
    SkyBuildRequest request;
    request.Payload.Kind = SkyBuildKind::Hello;
    m_helloSent = m_transport.Send(request);
    if (m_helloSent)
        spdlog::info("[SkyBuildService]: asked the server for its SkyBuild world");
}

void SkyBuildService::SendLocalChanges() noexcept
{
    SkyBuildCoopEvent events[kMaxEventsPerUpdate];
    const uint32_t cCount = m_pApi->PollEvents(events, kMaxEventsPerUpdate);
    for (uint32_t i = 0; i < cCount; ++i)
    {
        const SkyBuildCoopEvent& cEvent = events[i];
        SkyBuildRequest request;
        switch (cEvent.type)
        {
        case kSkyBuildCoopObjectChanged:
            request.Payload.Kind = SkyBuildKind::Object;
            if (!ToServer(cEvent.object, request.Payload.Object))
            {
                spdlog::warn("[SkyBuildService]: object {:X} uses forms the server doesn't know, not shared", cEvent.object.baseForm);
                continue;
            }
            m_transport.Send(request);
            break;
        case kSkyBuildCoopObjectRemoved:
            request.Payload.Kind = SkyBuildKind::Remove;
            request.Payload.Object.TagGroup = cEvent.object.tag.group;
            request.Payload.Object.TagId = cEvent.object.tag.id;
            m_transport.Send(request);
            break;
        case kSkyBuildCoopTerrainChanged: SendTerrain(cEvent.cellForm); break;
        case kSkyBuildCoopTerrainRestored:
            request.Payload.Kind = SkyBuildKind::TerrainRestore;
            if (!m_world.GetModSystem().GetServerModId(cEvent.cellForm, request.Payload.Cell))
                continue;
            m_transport.Send(request);
            break;
        default: break;
        }
    }
}

void SkyBuildService::SendTerrain(uint32_t aCellId) noexcept
{
    GameId cell;
    if (!m_world.GetModSystem().GetServerModId(aCellId, cell))
    {
        spdlog::warn("[SkyBuildService]: terrain cell {:X} isn't known to the server, not shared", aCellId);
        return;
    }

    const uint32_t cSize = m_pApi->GetTerrainCell(aCellId, nullptr, 0);
    if (cSize == 0 || cSize > kMaxRawSize)
        return;
    Vector<uint8_t> raw(cSize);
    if (m_pApi->GetTerrainCell(aCellId, raw.data(), cSize) != cSize)
        return;

    uLongf compressedSize = compressBound(cSize);
    Vector<uint8_t> compressed(compressedSize);
    if (compress2(compressed.data(), &compressedSize, raw.data(), cSize, Z_BEST_SPEED) != Z_OK)
    {
        spdlog::error("[SkyBuildService]: couldn't compress terrain cell {:X}", aCellId);
        return;
    }

    const uint32_t cParts = static_cast<uint32_t>((compressedSize + kUploadPartSize - 1) / kUploadPartSize);
    const uint32_t cTransfer = m_nextTransfer++;
    for (uint32_t part = 0; part < cParts; ++part)
    {
        const size_t cOffset = part * kUploadPartSize;
        const size_t cLength = std::min<size_t>(kUploadPartSize, compressedSize - cOffset);

        SkyBuildRequest request;
        request.Payload.Kind = SkyBuildKind::TerrainPart;
        request.Payload.Cell = cell;
        request.Payload.Transfer = cTransfer;
        request.Payload.Part = part;
        request.Payload.Parts = cParts;
        request.Payload.RawSize = cSize;
        request.Payload.Data.assign(reinterpret_cast<const char*>(compressed.data() + cOffset), cLength);
        m_transport.Send(request);
    }
    spdlog::info("[SkyBuildService]: shared terrain cell {:X} ({} bytes, {} compressed, {} part(s))", aCellId, cSize, compressedSize, cParts);
}

void SkyBuildService::OnNotify(const NotifySkyBuild& acMessage) noexcept
{
    if (!m_pApi)
        return;
    const SkyBuildPayload& cPayload = acMessage.Payload;

    switch (cPayload.Kind)
    {
    case SkyBuildKind::Hello:
        m_group = cPayload.Group;
        m_receivingSnapshot = true;
        m_snapshotTags.clear();
        m_pApi->SetGroup(m_group);
        spdlog::info("[SkyBuildService]: joined SkyBuild world {:016X}", m_group);
        break;
    case SkyBuildKind::Object:
    {
        SkyBuildCoopObject object;
        if (!ToGame(cPayload.Object, object))
        {
            spdlog::warn("[SkyBuildService]: object {:016X} uses forms this game doesn't have", cPayload.Object.TagId);
            break;
        }
        if (m_receivingSnapshot)
            m_snapshotTags.insert(cPayload.Object.TagId);
        m_pApi->ApplyObject(&object);
        break;
    }
    case SkyBuildKind::Remove: m_pApi->RemoveObject({cPayload.Object.TagGroup, cPayload.Object.TagId}); break;
    case SkyBuildKind::TerrainPart: ApplyTerrainPart(cPayload); break;
    case SkyBuildKind::TerrainRestore:
        if (const uint32_t cCellId = m_world.GetModSystem().GetGameId(cPayload.Cell))
            m_pApi->ApplyTerrainCell(cCellId, nullptr, 0);
        break;
    case SkyBuildKind::SnapshotDone: FinishSnapshot(); break;
    default: break;
    }
}

void SkyBuildService::ApplyTerrainPart(const SkyBuildPayload& acPayload) noexcept
{
    if (!acPayload.Parts || acPayload.Part >= acPayload.Parts || !acPayload.RawSize || acPayload.RawSize > kMaxRawSize)
        return;

    auto& incoming = m_incoming[acPayload.Transfer];
    if (incoming.Parts == 0)
    {
        incoming.Cell = acPayload.Cell;
        incoming.RawSize = acPayload.RawSize;
        incoming.Parts = acPayload.Parts;
        incoming.Data.resize(acPayload.Parts);
    }
    if (incoming.Parts != acPayload.Parts || !incoming.Data[acPayload.Part].empty())
        return;
    incoming.Data[acPayload.Part] = acPayload.Data;
    if (++incoming.Received < incoming.Parts)
        return;

    String compressed;
    for (const auto& part : incoming.Data)
        compressed += part;
    const GameId cCell = incoming.Cell;
    const uint32_t cRawSize = incoming.RawSize;
    m_incoming.erase(acPayload.Transfer);

    const uint32_t cCellId = m_world.GetModSystem().GetGameId(cCell);
    if (!cCellId)
    {
        spdlog::warn("[SkyBuildService]: terrain for a cell this game doesn't have ({:X})", cCell.LogFormat());
        return;
    }

    Vector<uint8_t> raw(cRawSize);
    uLongf rawSize = cRawSize;
    if (uncompress(raw.data(), &rawSize, reinterpret_cast<const Bytef*>(compressed.data()), static_cast<uLong>(compressed.size())) != Z_OK || rawSize != cRawSize)
    {
        spdlog::error("[SkyBuildService]: terrain for cell {:X} arrived damaged", cCellId);
        return;
    }
    m_pApi->ApplyTerrainCell(cCellId, raw.data(), cRawSize);
    spdlog::info("[SkyBuildService]: applying another player's terrain to cell {:X}", cCellId);
}

void SkyBuildService::FinishSnapshot() noexcept
{
    m_receivingSnapshot = false;

    // Shared objects of this world that the server no longer has were removed while we were away.
    const uint32_t cCount = m_pApi->ListObjects(m_group, nullptr, 0);
    Vector<SkyBuildCoopObject> local(cCount);
    const uint32_t cListed = std::min(cCount, m_pApi->ListObjects(m_group, local.data(), cCount));
    uint32_t removed = 0;
    for (uint32_t i = 0; i < cListed; ++i)
    {
        if (m_snapshotTags.contains(local[i].tag.id))
            continue;
        m_pApi->RemoveObject(local[i].tag);
        ++removed;
    }
    spdlog::info("[SkyBuildService]: world received ({} object(s)), {} stale object(s) removed", m_snapshotTags.size(), removed);
    m_snapshotTags.clear();
}

bool SkyBuildService::ToServer(const SkyBuildCoopObject& acObject, SkyBuildObjectData& aData) noexcept
{
    auto& mods = m_world.GetModSystem();
    if (!mods.GetServerModId(acObject.baseForm, aData.Base) || !mods.GetServerModId(acObject.cellForm, aData.Cell))
        return false;
    if (acObject.worldForm)
        mods.GetServerModId(acObject.worldForm, aData.World);

    aData.TagGroup = acObject.tag.group;
    aData.TagId = acObject.tag.id;
    aData.BuildingGroup = acObject.building.group;
    aData.BuildingId = acObject.building.id;
    std::memcpy(aData.Position, acObject.position, sizeof(aData.Position));
    std::memcpy(aData.Rotation, acObject.rotation, sizeof(aData.Rotation));
    aData.Scale = acObject.scale;
    std::memcpy(aData.BuildingOrigin, acObject.buildingOrigin, sizeof(aData.BuildingOrigin));
    aData.BuildingYaw = acObject.buildingYaw;
    std::memcpy(aData.Grid, acObject.grid, sizeof(aData.Grid));
    aData.SideY = acObject.sideY != 0;
    aData.Identity.assign(reinterpret_cast<const char*>(acObject.packId), 16);
    aData.Identity.append(reinterpret_cast<const char*>(acObject.itemId), 16);
    return true;
}

bool SkyBuildService::ToGame(const SkyBuildObjectData& acData, SkyBuildCoopObject& aObject) noexcept
{
    auto& mods = m_world.GetModSystem();
    aObject = {};
    aObject.baseForm = mods.GetGameId(acData.Base);
    aObject.cellForm = mods.GetGameId(acData.Cell);
    aObject.worldForm = acData.World ? mods.GetGameId(acData.World) : 0;
    if (!aObject.baseForm || !aObject.cellForm || acData.Identity.size() != 32)
        return false;

    aObject.tag = {acData.TagGroup, acData.TagId};
    aObject.building = {acData.BuildingGroup, acData.BuildingId};
    std::memcpy(aObject.position, acData.Position, sizeof(aObject.position));
    std::memcpy(aObject.rotation, acData.Rotation, sizeof(aObject.rotation));
    aObject.scale = acData.Scale;
    std::memcpy(aObject.buildingOrigin, acData.BuildingOrigin, sizeof(aObject.buildingOrigin));
    aObject.buildingYaw = acData.BuildingYaw;
    std::memcpy(aObject.grid, acData.Grid, sizeof(aObject.grid));
    aObject.sideY = acData.SideY ? 1 : 0;
    std::memcpy(aObject.packId, acData.Identity.data(), 16);
    std::memcpy(aObject.itemId, acData.Identity.data() + 16, 16);
    return true;
}
