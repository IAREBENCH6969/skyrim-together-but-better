#pragma once

#include <Events/PacketEvent.h>
#include <Structs/RideTypes.h>

struct World;
struct PlayerLeaveEvent;
struct PlayerEnterWorldEvent;
struct CharacterRemoveEvent;
struct RideRequest;

/**
 * @brief Two players on one horse: the player who got on first drives, a second player sits behind them.
 *
 * The driver mounts the usual way (MountRequest), which makes their client the owner of the horse. A second player
 * asks to board that horse; the server checks the horse is a mount, its owner is another player and the seat behind
 * them is free, then tells every client, so each one seats its own copy of the passenger behind the driver. The
 * passenger's client says when they get off; the server ends the ride itself when either player leaves the game or
 * the horse leaves the world. See RideTypes.h.
 */
struct RideService
{
    RideService(World& aWorld, entt::dispatcher& aDispatcher) noexcept;
    ~RideService() noexcept = default;

    TP_NOCOPYMOVE(RideService);

private:
    struct Seat
    {
        uint32_t MountId{};
        uint32_t DriverId{};
    };

    void OnRideRequest(const PacketEvent<RideRequest>& acPacket) noexcept;
    void OnPlayerLeave(const PlayerLeaveEvent& acEvent) noexcept;
    void OnPlayerEnterWorld(const PlayerEnterWorldEvent& acEvent) noexcept;
    void OnCharacterRemove(const CharacterRemoveEvent& acEvent) noexcept;

    void Board(Player* apPassenger, uint32_t aMountId) noexcept;
    void Leave(uint32_t aPassengerId, RideReason aReason) noexcept;
    void Refuse(Player* apPassenger, uint32_t aMountId, RideReason aReason) const noexcept;
    void Broadcast(RideEvent aEvent, uint32_t aPassengerId, const Seat& acSeat, RideReason aReason) noexcept;

    World& m_world;
    Map<uint32_t, Seat> m_seats; // passenger player id -> the horse they sit on

    entt::scoped_connection m_requestConnection;
    entt::scoped_connection m_playerLeaveConnection;
    entt::scoped_connection m_playerEnterWorldConnection;
    entt::scoped_connection m_characterRemoveConnection;
};
