#include <Services/FastTravelService.h>

#include <Components.h>
#include <GameServer.h>
#include <World.h>

#include <Events/PlayerLeaveEvent.h>
#include <Events/UpdateEvent.h>

#include <Messages/FastTravelRequest.h>

namespace
{
// A second trip this soon after the last one isn't relayed (a client reporting twice, or someone hopping around).
constexpr uint64_t kRepeatIntervalMs = 5000;
// Place names are short; anything longer is cut.
constexpr size_t kMaxDestinationLength = 64;
// The traveler counts as arrived once their streamed position is this close to where they said they arrived.
constexpr float kArrivedDistance = 1500.f;
// A slow loading screen can hold the position stream back; past this, the party is told anyway.
constexpr uint64_t kMaxWaitMs = 30000;
} // namespace

FastTravelService::FastTravelService(World& aWorld, entt::dispatcher& aDispatcher) noexcept
    : m_world(aWorld)
    , m_updateConnection(aDispatcher.sink<UpdateEvent>().connect<&FastTravelService::OnUpdate>(this))
    , m_playerLeaveConnection(aDispatcher.sink<PlayerLeaveEvent>().connect<&FastTravelService::OnPlayerLeave>(this))
    , m_requestConnection(aDispatcher.sink<PacketEvent<FastTravelRequest>>().connect<&FastTravelService::OnFastTravelRequest>(this))
{
}

void FastTravelService::OnUpdate(const UpdateEvent&) noexcept
{
    if (m_pending.empty())
        return;

    const uint64_t cTick = GameServer::Get()->GetTick();
    for (auto itor = m_pending.begin(); itor != m_pending.end();)
    {
        const uint32_t cId = itor->first;
        const PendingTrip& trip = itor->second;

        glm::vec3 position{};
        const bool cKnown = ServerPosition(cId, position);
        const float cDistance = cKnown ? glm::distance(position, trip.Arrival) : -1.f;
        const bool cArrived = cKnown && cDistance <= kArrivedDistance;
        if (!cArrived && cTick < trip.StartTick + kMaxWaitMs)
        {
            ++itor;
            continue;
        }

        spdlog::info("[FastTravelService]: player {} {} after {} ms ({:.0f} units from the arrival point), telling the party", cId, cArrived ? "arrived" : "still not seen at the arrival point",
                     cTick - trip.StartTick, cDistance);
        Relay(cId, trip.Notify);
        itor = m_pending.erase(itor);
    }
}

void FastTravelService::OnPlayerLeave(const PlayerLeaveEvent& acEvent) noexcept
{
    m_lastTravelTick.erase(acEvent.pPlayer->GetId());
    m_pending.erase(acEvent.pPlayer->GetId());
}

void FastTravelService::OnFastTravelRequest(const PacketEvent<FastTravelRequest>& acPacket) noexcept
{
    Player* pTraveler = acPacket.pPlayer;
    const uint32_t cId = pTraveler->GetId();

    if (!pTraveler->GetParty().JoinedPartyId.has_value())
    {
        spdlog::debug("[FastTravelService]: player {} fast traveled but isn't in a party", cId);
        return;
    }

    const uint64_t cTick = GameServer::Get()->GetTick();
    if (auto itor = m_lastTravelTick.find(cId); itor != m_lastTravelTick.end() && cTick < itor->second + kRepeatIntervalMs)
    {
        spdlog::info("[FastTravelService]: player {} fast traveled again after {} ms (< {} ms), not relayed", cId, cTick - itor->second, kRepeatIntervalMs);
        return;
    }
    m_lastTravelTick[cId] = cTick;

    PendingTrip trip;
    trip.Notify.PlayerId = cId;
    trip.Notify.Username = pTraveler->GetUsername();
    trip.Notify.Destination = acPacket.Packet.Destination.substr(0, kMaxDestinationLength);
    trip.Arrival = acPacket.Packet.Position;
    trip.StartTick = cTick;

    spdlog::info("[FastTravelService]: player {} ({}) fast traveled to '{}' ({:.0f}, {:.0f}, {:.0f}), waiting for their position", cId, trip.Notify.Username.c_str(), trip.Notify.Destination.c_str(),
                 trip.Arrival.x, trip.Arrival.y, trip.Arrival.z);
    // A newer trip replaces one still waiting.
    m_pending[cId] = std::move(trip);
}

void FastTravelService::Relay(uint32_t aTravelerId, const NotifyFastTravel& acNotify) const noexcept
{
    Player* pTraveler = m_world.GetPlayerManager().GetById(aTravelerId);
    if (!pTraveler || !pTraveler->GetParty().JoinedPartyId.has_value())
        return;
    GameServer::Get()->SendToParty(acNotify, pTraveler->GetParty(), pTraveler);
}

bool FastTravelService::ServerPosition(uint32_t aPlayerId, glm::vec3& aPosition) const noexcept
{
    Player* pPlayer = m_world.GetPlayerManager().GetById(aPlayerId);
    if (!pPlayer)
        return false;
    auto character = pPlayer->GetCharacter();
    if (!character)
        return false;
    const auto* pMovement = m_world.try_get<MovementComponent>(*character);
    if (!pMovement)
        return false;
    aPosition = pMovement->Position;
    return true;
}
