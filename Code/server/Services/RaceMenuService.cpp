#include <Services/RaceMenuService.h>

#include <GameServer.h>
#include <World.h>

#include <Events/PlayerLeaveEvent.h>

#include <Messages/RaceMenuRequest.h>
#include <Messages/NotifyRaceMenu.h>

RaceMenuService::RaceMenuService(World& aWorld, entt::dispatcher& aDispatcher) noexcept
    : m_world(aWorld)
    , m_playerLeaveConnection(aDispatcher.sink<PlayerLeaveEvent>().connect<&RaceMenuService::OnPlayerLeave>(this))
    , m_requestConnection(aDispatcher.sink<PacketEvent<RaceMenuRequest>>().connect<&RaceMenuService::OnRequest>(this))
{
}

void RaceMenuService::OnPlayerLeave(const PlayerLeaveEvent& acEvent) noexcept
{
    const uint32_t cId = acEvent.pPlayer->GetId();
    m_players.erase(cId);
    m_looks.erase(cId);
    m_incoming.erase(cId);
}

void RaceMenuService::OnRequest(const PacketEvent<RaceMenuRequest>& acPacket) noexcept
{
    Player* pPlayer = acPacket.pPlayer;
    const RaceMenuPayload& cPayload = acPacket.Packet.Payload;
    const uint32_t cId = pPlayer->GetId();

    if (cPayload.Kind == RaceMenuKind::Hello)
    {
        m_players.insert(cId);
        for (const auto& [owner, look] : m_looks)
        {
            if (owner != cId)
                SendLook(pPlayer, owner, look);
        }
        return;
    }
    if (cPayload.Kind != RaceMenuKind::Look || !m_players.contains(cId))
        return;

    // A new look starts over; parts of an older one that still arrive are dropped.
    Look& incoming = m_incoming[cId];
    if (incoming.Version != cPayload.Version || incoming.RawSize != cPayload.RawSize || incoming.Parts.size() != cPayload.Parts)
    {
        incoming = Look{cPayload.Version, cPayload.RawSize, Vector<String>(cPayload.Parts), 0};
    }
    String& part = incoming.Parts[cPayload.Part];
    if (part.empty() && !cPayload.Data.empty())
    {
        part = cPayload.Data;
        ++incoming.Received;
    }
    if (incoming.Received < incoming.Parts.size())
        return;

    Look look = std::move(incoming);
    m_incoming.erase(cId);

    size_t compressed = 0;
    for (const auto& cPart : look.Parts)
        compressed += cPart.size();
    spdlog::info("[RaceMenuService]: {} has a new RaceMenu look ({} KB, {} KB compressed)", pPlayer->GetUsername(), look.RawSize / 1024, compressed / 1024);

    for (uint32_t id : m_players)
    {
        if (id == cId)
            continue;
        if (Player* pOther = m_world.GetPlayerManager().GetById(id))
            SendLook(pOther, cId, look);
    }
    m_looks[cId] = std::move(look);
}

void RaceMenuService::SendLook(const Player* apTo, uint32_t aOwner, const Look& acLook) const noexcept
{
    NotifyRaceMenu notify;
    notify.Payload.Kind = RaceMenuKind::Look;
    notify.Payload.PlayerId = aOwner;
    notify.Payload.Version = acLook.Version;
    notify.Payload.RawSize = acLook.RawSize;
    notify.Payload.Parts = static_cast<uint16_t>(acLook.Parts.size());
    for (uint16_t i = 0; i < acLook.Parts.size(); ++i)
    {
        notify.Payload.Part = i;
        notify.Payload.Data = acLook.Parts[i];
        apTo->Send(notify);
    }
}
