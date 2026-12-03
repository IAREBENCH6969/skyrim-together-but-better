#pragma once

#include <Events/PacketEvent.h>
#include <Messages/NotifySkyBuild.h>

struct World;
struct UpdateEvent;
struct PlayerLeaveEvent;
struct SkyBuildRequest;

/**
 * @brief SkyBuild co-op: everyone sees the houses other players build and the terrain they sculpt.
 *
 * Clients with SkyBuild (and its co-op bridge) say Hello when they join; the server answers with its world's group id
 * and everything built in this world so far, then relays every change between them. The server keeps that shared
 * state: placed objects by their tag, and each edited cell's terrain (zlib-compressed, as the builder's game saved it).
 * It survives restarts in skybuild_world.bin, next to the server.
 */
struct SkyBuildService
{
    SkyBuildService(World& aWorld, entt::dispatcher& aDispatcher) noexcept;
    ~SkyBuildService() noexcept;

    TP_NOCOPYMOVE(SkyBuildService);

private:
    struct TerrainCell
    {
        GameId World{};
        uint32_t RawSize{};
        String Data{};
    };

    struct Incoming
    {
        GameId Cell{};
        GameId World{};
        uint32_t RawSize{};
        uint32_t Parts{};
        uint32_t Received{};
        Vector<String> Data{};
        uint64_t StartTick{};
    };

    void OnUpdate(const UpdateEvent&) noexcept;
    void OnPlayerLeave(const PlayerLeaveEvent& acEvent) noexcept;
    void OnRequest(const PacketEvent<SkyBuildRequest>& acPacket) noexcept;

    void SendWorld(Player* apPlayer) noexcept;
    void SendTerrain(Player* apPlayer, const GameId& acCell, const TerrainCell& acTerrain) noexcept;
    void Relay(const NotifySkyBuild& acNotify, uint32_t aFromId) const noexcept;
    void RelayTerrain(const GameId& acCell, const TerrainCell& acTerrain, uint32_t aFromId) noexcept;

    void Load() noexcept;
    void Save() noexcept;

    World& m_world;
    uint64_t m_group{};
    Map<uint64_t, SkyBuildObjectData> m_objects; // tag id -> object
    Map<GameId, TerrainCell> m_terrain;          // cell -> its edited terrain
    Map<uint64_t, Incoming> m_incoming;          // (player id << 32 | transfer) -> terrain still arriving
    TiltedPhoques::Set<uint32_t> m_players;                     // players who said Hello
    uint32_t m_nextTransfer{1};
    bool m_dirty{};
    uint64_t m_dirtyTick{};

    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_playerLeaveConnection;
    entt::scoped_connection m_requestConnection;
};
