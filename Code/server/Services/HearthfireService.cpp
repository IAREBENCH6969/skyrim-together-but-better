#include <Services/HearthfireService.h>

#include <GameServer.h>
#include <World.h>

#include <Events/PlayerLeaveEvent.h>

#include <Messages/HearthfireRequest.h>

#include <TiltedCore/Serialization.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>

using TiltedPhoques::Serialization;

namespace
{
constexpr char kStateFile[] = "hearthfire_houses.bin";
constexpr uint32_t kStateMagic = 0x31464848; // "HHF1"
constexpr size_t kMaxOwners = 64;

const char* HouseName(uint8_t aHouse) noexcept
{
    switch (aHouse)
    {
    case 0: return "Lakeview Manor";
    case 1: return "Windstad Manor";
    case 2: return "Heljarchen Hall";
    default: return "?";
    }
}
} // namespace

HearthfireService::HearthfireService(World& aWorld, entt::dispatcher& aDispatcher) noexcept
    : m_world(aWorld)
    , m_playerLeaveConnection(aDispatcher.sink<PlayerLeaveEvent>().connect<&HearthfireService::OnPlayerLeave>(this))
    , m_requestConnection(aDispatcher.sink<PacketEvent<HearthfireRequest>>().connect<&HearthfireService::OnRequest>(this))
{
    Load();
    for (uint8_t house = 0; house < kHouseCount; ++house)
    {
        if (!m_houses[house].empty())
            spdlog::info("[HearthfireService]: {} is {}'s ({} piece(s) built)", HouseName(house), m_houses[house].front().Name, m_houses[house].front().Built.size());
    }
}

void HearthfireService::OnPlayerLeave(const PlayerLeaveEvent& acEvent) noexcept
{
    // Their houses stay: the others keep seeing them.
    m_players.erase(acEvent.pPlayer->GetId());
}

void HearthfireService::OnRequest(const PacketEvent<HearthfireRequest>& acPacket) noexcept
{
    Player* pPlayer = acPacket.pPlayer;
    const HearthfirePayload& cPayload = acPacket.Packet.Payload;

    if (cPayload.Kind == HearthfireKind::Hello)
    {
        m_players.insert(pPlayer->GetId());
        for (uint8_t house = 0; house < kHouseCount; ++house)
        {
            if (!m_houses[house].empty())
                pPlayer->Send(ShownHouse(house));
        }
        return;
    }
    if (!m_players.contains(pPlayer->GetId()) || cPayload.House >= kHouseCount)
        return;

    const String& cName = pPlayer->GetUsername();
    auto& owners = m_houses[cPayload.House];
    auto itor = std::find_if(owners.begin(), owners.end(), [&cName](const Owner& acOwner) { return acOwner.Name == cName; });
    const bool cWasShown = itor == owners.begin() && itor != owners.end();

    if (cPayload.Kind == HearthfireKind::State)
    {
        if (itor == owners.end())
        {
            if (owners.size() >= kMaxOwners)
                return;
            owners.push_back(Owner{cName, {}});
            itor = owners.end() - 1;
            spdlog::info("[HearthfireService]: {} owns {}", cName, HouseName(cPayload.House));
        }
        else if (itor->Built == cPayload.Built)
            return;
        itor->Built = cPayload.Built;
        spdlog::info("[HearthfireService]: {}'s {} has {} piece(s) built", cName, HouseName(cPayload.House), itor->Built.size());
        Save();
        if (itor == owners.begin())
            Broadcast(ShownHouse(cPayload.House));
        return;
    }

    if (cPayload.Kind == HearthfireKind::NotOwned && itor != owners.end())
    {
        spdlog::info("[HearthfireService]: {} no longer owns {}", cName, HouseName(cPayload.House));
        owners.erase(itor);
        Save();
        if (cWasShown)
            Broadcast(ShownHouse(cPayload.House));
    }
}

NotifyHearthfire HearthfireService::ShownHouse(uint8_t aHouse) const noexcept
{
    NotifyHearthfire notify;
    notify.Payload.House = aHouse;
    if (m_houses[aHouse].empty())
    {
        notify.Payload.Kind = HearthfireKind::Clear;
        return notify;
    }
    const Owner& cOwner = m_houses[aHouse].front();
    notify.Payload.Kind = HearthfireKind::State;
    notify.Payload.Owner = cOwner.Name;
    notify.Payload.Built = cOwner.Built;
    return notify;
}

void HearthfireService::Broadcast(const NotifyHearthfire& acNotify) const noexcept
{
    // The owner gets it too: their game ignores a house it owns itself.
    for (uint32_t id : m_players)
    {
        if (Player* pPlayer = m_world.GetPlayerManager().GetById(id))
            pPlayer->Send(acNotify);
    }
}

void HearthfireService::Load() noexcept
{
    std::error_code error;
    const auto cSize = std::filesystem::file_size(kStateFile, error);
    if (error || cSize < 8)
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
        spdlog::error("[HearthfireService]: {} isn't a Hearthfire houses file, starting without houses", kStateFile);
        return;
    }
    for (auto& owners : m_houses)
    {
        const uint64_t cOwners = Serialization::ReadVarInt(reader);
        for (uint64_t i = 0; i < cOwners && i < kMaxOwners; ++i)
        {
            HearthfirePayload payload;
            payload.Deserialize(reader);
            if (payload.Kind != HearthfireKind::State || payload.Owner.empty())
                return;
            owners.push_back(Owner{payload.Owner, std::move(payload.Built)});
        }
    }
}

void HearthfireService::Save() const noexcept
{
    size_t size = 64;
    for (const auto& owners : m_houses)
        for (const auto& cOwner : owners)
            size += 64 + cOwner.Name.size() + cOwner.Built.size() * 5;

    TiltedPhoques::Buffer buffer(size);
    TiltedPhoques::Buffer::Writer writer(&buffer);
    writer.WriteBits(kStateMagic, 32);
    for (uint8_t house = 0; house < kHouseCount; ++house)
    {
        Serialization::WriteVarInt(writer, m_houses[house].size());
        for (const auto& cOwner : m_houses[house])
        {
            HearthfirePayload payload;
            payload.Kind = HearthfireKind::State;
            payload.House = house;
            payload.Owner = cOwner.Name;
            payload.Built = cOwner.Built;
            payload.Serialize(writer);
        }
    }

    const std::string cTemp = std::string(kStateFile) + ".tmp";
    {
        std::ofstream file(cTemp, std::ios::binary | std::ios::trunc);
        file.write(reinterpret_cast<const char*>(buffer.GetWriteData()), static_cast<std::streamsize>(writer.Size()));
        if (!file)
        {
            spdlog::error("[HearthfireService]: couldn't write {}", cTemp);
            return;
        }
    }
    std::error_code error;
    std::filesystem::rename(cTemp, kStateFile, error);
    if (error)
        spdlog::error("[HearthfireService]: couldn't replace {}: {}", kStateFile, error.message());
}
