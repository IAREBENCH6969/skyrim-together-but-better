#pragma once

#include <Events/PacketEvent.h>
#include <Messages/NotifyFastTravel.h>

struct World;
struct UpdateEvent;
struct PlayerLeaveEvent;
struct FastTravelRequest;

/**
 * @brief Group fast travel: when a player fast travels from the map, the rest of their party is asked whether they
 * want to join them there.
 *
 * The traveler's client reports the end of the trip with the name of the place and where they arrived. This waits
 * until the traveler's own position updates show them there (joining is a teleport to their position as the server
 * knows it, so asking sooner could send someone to where they left from), then tells the traveler's party members
 * (not the traveler, and nobody outside the party). Joining is the overlay's usual "teleport to player" request, made
 * by the client that accepts.
 */
struct FastTravelService
{
    FastTravelService(World& aWorld, entt::dispatcher& aDispatcher) noexcept;
    ~FastTravelService() noexcept = default;

    TP_NOCOPYMOVE(FastTravelService);

private:
    struct PendingTrip
    {
        NotifyFastTravel Notify{};
        glm::vec3 Arrival{};
        uint64_t StartTick{};
    };

    void OnUpdate(const UpdateEvent&) noexcept;
    void OnPlayerLeave(const PlayerLeaveEvent& acEvent) noexcept;
    void OnFastTravelRequest(const PacketEvent<FastTravelRequest>& acPacket) noexcept;

    // Tells the traveler's party, if they're still in one.
    void Relay(uint32_t aTravelerId, const NotifyFastTravel& acNotify) const noexcept;
    // The traveler's position as their position stream last reported it.
    [[nodiscard]] bool ServerPosition(uint32_t aPlayerId, glm::vec3& aPosition) const noexcept;

    World& m_world;
    Map<uint32_t, uint64_t> m_lastTravelTick; // player id -> server tick of their last reported trip
    Map<uint32_t, PendingTrip> m_pending;     // traveler id -> trip waiting for their position to catch up

    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_playerLeaveConnection;
    entt::scoped_connection m_requestConnection;
};
