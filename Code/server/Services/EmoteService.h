#pragma once

#include <Events/PacketEvent.h>

struct World;
struct PlayerEnterWorldEvent;
struct PlayerLeaveEvent;
struct EmoteRequest;

/**
 * @brief Emote wheel: a player's emote is played on their character on everyone's screen.
 *
 * Passes each player's emote (or its end) on to everyone else. Emotes that hold a pose (sitting, playing the lute...)
 * are kept until they end, so players who join later see them too.
 */
struct EmoteService
{
    EmoteService(World& aWorld, entt::dispatcher& aDispatcher) noexcept;
    ~EmoteService() noexcept = default;

    TP_NOCOPYMOVE(EmoteService);

private:
    void OnRequest(const PacketEvent<EmoteRequest>& acPacket) noexcept;
    void OnPlayerEnterWorld(const PlayerEnterWorldEvent& acEvent) noexcept;
    void OnPlayerLeave(const PlayerLeaveEvent& acEvent) noexcept;

    World& m_world;
    Map<uint32_t, String> m_poses;          // player id -> the pose they hold
    Map<uint32_t, uint64_t> m_lastEmoteTick; // player id -> when their last emote was passed on

    entt::scoped_connection m_requestConnection;
    entt::scoped_connection m_playerEnterWorldConnection;
    entt::scoped_connection m_playerLeaveConnection;
};
