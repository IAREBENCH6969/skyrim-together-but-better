#pragma once

#include <Events/PacketEvent.h>

struct World;
struct PlayerLeaveEvent;
struct RaceMenuRequest;
struct Player;

/**
 * @brief RaceMenu co-op: everyone sees the RaceMenu character of everyone else.
 *
 * Each player's client sends its look (RaceMenu's preset of the player, compressed, in parts) when it connects and
 * whenever it changes. We put the parts together, keep the latest whole look of every player, and pass it on to
 * every other player, also to players who join later. A look goes when its player leaves.
 */
struct RaceMenuService
{
    RaceMenuService(World& aWorld, entt::dispatcher& aDispatcher) noexcept;
    ~RaceMenuService() noexcept = default;

    TP_NOCOPYMOVE(RaceMenuService);

private:
    struct Look
    {
        uint32_t Version{};
        uint32_t RawSize{};
        Vector<String> Parts{};
        uint16_t Received{}; // parts we have so far, while it comes in
    };

    void OnPlayerLeave(const PlayerLeaveEvent& acEvent) noexcept;
    void OnRequest(const PacketEvent<RaceMenuRequest>& acPacket) noexcept;

    void SendLook(const Player* apTo, uint32_t aOwner, const Look& acLook) const noexcept;

    World& m_world;
    Map<uint32_t, Look> m_looks;    // player id -> their latest whole look
    Map<uint32_t, Look> m_incoming; // player id -> the look coming in
    TiltedPhoques::Set<uint32_t> m_players; // players who said Hello

    entt::scoped_connection m_playerLeaveConnection;
    entt::scoped_connection m_requestConnection;
};
