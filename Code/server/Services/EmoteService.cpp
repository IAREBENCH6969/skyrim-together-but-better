#include <Services/EmoteService.h>

#include <GameServer.h>
#include <World.h>

#include <Events/PlayerEnterWorldEvent.h>
#include <Events/PlayerLeaveEvent.h>

#include <Messages/EmoteRequest.h>
#include <Messages/NotifyEmote.h>

namespace
{
// Animation event names are short; anything longer isn't one.
constexpr size_t kMaxEventLength = 64;
// Emotes closer together than this are dropped (a stuck key or a spamming client). Stopping always goes through.
constexpr uint64_t kMinIntervalMs = 250;
} // namespace

EmoteService::EmoteService(World& aWorld, entt::dispatcher& aDispatcher) noexcept
    : m_world(aWorld)
    , m_requestConnection(aDispatcher.sink<PacketEvent<EmoteRequest>>().connect<&EmoteService::OnRequest>(this))
    , m_playerEnterWorldConnection(aDispatcher.sink<PlayerEnterWorldEvent>().connect<&EmoteService::OnPlayerEnterWorld>(this))
    , m_playerLeaveConnection(aDispatcher.sink<PlayerLeaveEvent>().connect<&EmoteService::OnPlayerLeave>(this))
{
}

void EmoteService::OnRequest(const PacketEvent<EmoteRequest>& acPacket) noexcept
{
    Player* pPlayer = acPacket.pPlayer;
    const EmoteRequest& cRequest = acPacket.Packet;
    const uint32_t cId = pPlayer->GetId();

    if (cRequest.Event.size() > kMaxEventLength)
        return;

    const bool cStop = cRequest.Event.empty();
    const uint64_t cTick = GameServer::Get()->GetTick();
    if (!cStop)
    {
        if (auto itor = m_lastEmoteTick.find(cId); itor != m_lastEmoteTick.end() && cTick < itor->second + kMinIntervalMs)
            return;
        m_lastEmoteTick[cId] = cTick;
    }

    if (!cStop && cRequest.Looping)
        m_poses[cId] = cRequest.Event;
    else
        m_poses.erase(cId);

    spdlog::debug("[EmoteService]: {} {}{}", pPlayer->GetUsername().c_str(), cStop ? "stops emoting" : "plays ", cRequest.Event.c_str());

    NotifyEmote notify;
    notify.PlayerId = cId;
    notify.Event = cRequest.Event;
    notify.Looping = cRequest.Looping;
    GameServer::Get()->SendToPlayers(notify, pPlayer);
}

void EmoteService::OnPlayerEnterWorld(const PlayerEnterWorldEvent& acEvent) noexcept
{
    // Someone who just joined sees who is sitting, lying down or playing music.
    Player* pPlayer = m_world.GetPlayerManager().GetById(acEvent.pPlayer->GetId());
    if (!pPlayer)
        return;

    for (const auto& [playerId, pose] : m_poses)
    {
        if (playerId == pPlayer->GetId())
            continue;
        NotifyEmote notify;
        notify.PlayerId = playerId;
        notify.Event = pose;
        notify.Looping = true;
        pPlayer->Send(notify);
    }
}

void EmoteService::OnPlayerLeave(const PlayerLeaveEvent& acEvent) noexcept
{
    m_poses.erase(acEvent.pPlayer->GetId());
    m_lastEmoteTick.erase(acEvent.pPlayer->GetId());
}
