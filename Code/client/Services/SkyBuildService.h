#pragma once

#include <Services/SkyBuildCoopAPI.h>
#include <Structs/SkyBuildTypes.h>

struct World;
struct TransportService;
struct UpdateEvent;
struct ConnectedEvent;
struct DisconnectedEvent;
struct NotifySkyBuild;

/**
 * @brief SkyBuild co-op: everyone sees the houses other players build and the terrain they sculpt.
 *
 * Works with SkyBuild (Nexus 196275) when its DLL exports the co-op bridge (SkyBuildCoop_GetAPI, see
 * SkyBuildCoopAPI.h). On connecting we say Hello; the server answers with its world's group id and everything built
 * there so far. From then on SkyBuild tags what the local player builds with that group, we send each change (placed,
 * moved, removed objects; a cell's edited terrain once a brush stroke ends, zlib-compressed and sent in parts) and
 * apply what others send. Things built while not connected stay local. Without SkyBuild this does nothing.
 */
struct SkyBuildService
{
    SkyBuildService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept;
    ~SkyBuildService() noexcept = default;

    TP_NOCOPYMOVE(SkyBuildService);

    // True once SkyBuild's co-op bridge was found.
    [[nodiscard]] bool IsAvailable() const noexcept { return m_pApi != nullptr; }

private:
    struct Incoming
    {
        GameId Cell{};
        uint32_t RawSize{};
        uint32_t Parts{};
        uint32_t Received{};
        Vector<String> Data{};
    };

    void OnUpdate(const UpdateEvent&) noexcept;
    void OnConnected(const ConnectedEvent&) noexcept;
    void OnDisconnected(const DisconnectedEvent&) noexcept;
    void OnNotify(const NotifySkyBuild& acMessage) noexcept;

    // Looks for SkyBuild.dll and its bridge (again every few seconds until found).
    bool FindBridge() noexcept;
    void SendHello() noexcept;
    void SendLocalChanges() noexcept;
    void SendTerrain(uint32_t aCellId) noexcept;
    void ApplyTerrainPart(const SkyBuildPayload& acPayload) noexcept;
    void FinishSnapshot() noexcept;

    [[nodiscard]] bool ToServer(const SkyBuildCoopObject& acObject, SkyBuildObjectData& aData) noexcept;
    [[nodiscard]] bool ToGame(const SkyBuildObjectData& acData, SkyBuildCoopObject& aObject) noexcept;

    World& m_world;
    TransportService& m_transport;

    const SkyBuildCoopAPI* m_pApi{};
    bool m_warnedNoBridge{};
    std::chrono::steady_clock::time_point m_nextLookup{};

    uint64_t m_group{};          // the server's world, 0 until it answered our Hello
    bool m_helloSent{};
    bool m_receivingSnapshot{};
    TiltedPhoques::Set<uint64_t> m_snapshotTags; // objects the server listed in its snapshot
    Map<uint32_t, Incoming> m_incoming; // transfer -> terrain still arriving
    uint32_t m_nextTransfer{1};

    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_connectedConnection;
    entt::scoped_connection m_disconnectedConnection;
    entt::scoped_connection m_notifyConnection;
};
