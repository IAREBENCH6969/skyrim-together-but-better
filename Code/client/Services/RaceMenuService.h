#pragma once

#include <Structs/RaceMenuTypes.h>

struct World;
struct TransportService;
struct UpdateEvent;
struct ConnectedEvent;
struct DisconnectedEvent;
struct NotifyRaceMenu;
struct Actor;

/**
 * @brief RaceMenu co-op: other players see your RaceMenu character, and you see theirs.
 *
 * Skyrim Together already sends the game's own appearance (race, head parts, the vanilla face sliders, face tints).
 * RaceMenu keeps much more outside of that: its extra face sliders, sculpting, overlays (tattoos, warpaint, body
 * paint), body morphs (BodySlide/CBBE/3BA sliders) and bone scales. Those never reached the other players, so they
 * saw a different face and body.
 *
 * RaceMenu (skee64.dll) has no interface for other programs that can read or write a whole character, but it has
 * two Papyrus natives that do exactly that: CharGen.SaveCharacterPreset writes an actor's whole look as a .jslot
 * preset, and CharGen.LoadCharacterPresetEx puts a preset on any actor. We call those natives directly.
 *
 * Every few seconds (and right after RaceMenu closes) we save our player's preset; when it changed, it goes to the
 * server, which passes it to everyone. A look from another player is written as a preset file and loaded onto
 * their character whenever it appears (a new cell gives the remote player a new reference). Without RaceMenu
 * installed this does nothing.
 */
struct RaceMenuService
{
    RaceMenuService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept;
    ~RaceMenuService() noexcept = default;

    TP_NOCOPYMOVE(RaceMenuService);

private:
    struct RemoteLook
    {
        // Coming in
        uint32_t Version{};
        uint32_t RawSize{};
        Vector<String> Parts{};
        uint16_t Received{};
        // Whole
        uint32_t ReadyVersion{};
        String Json{};
        // What it was last put on, so it's put on again when the character is made anew.
        uint32_t AppliedVersion{};
        uint32_t AppliedFormId{};
        const void* AppliedNpc{};
        std::chrono::steady_clock::time_point SeenSince{};
        uint32_t SeenFormId{};
    };

    void OnUpdate(const UpdateEvent&) noexcept;
    void OnConnected(const ConnectedEvent&) noexcept;
    void OnDisconnected(const DisconnectedEvent&) noexcept;
    void OnNotify(const NotifyRaceMenu& acMessage) noexcept;

    [[nodiscard]] bool Resolve() noexcept;
    void SendLocalLook() noexcept;
    void ApplyRemoteLooks() noexcept;
    [[nodiscard]] Actor* RemoteActorOf(uint32_t aPlayerId) const noexcept;
    void ForgetRemoteLooks() noexcept;

    World& m_world;
    TransportService& m_transport;

    const void* m_pSavePreset{}; // CharGen.SaveCharacterPreset
    const void* m_pLoadPreset{}; // CharGen.LoadCharacterPresetEx
    bool m_missing{};
    std::chrono::steady_clock::time_point m_resolveDeadline{};

    bool m_helloSent{};
    bool m_raceMenuOpen{};
    uint32_t m_sentVersion{};
    std::chrono::steady_clock::time_point m_nextLocalCheck{};
    std::chrono::steady_clock::time_point m_nextApply{};
    Map<uint32_t, RemoteLook> m_remote; // player id -> their look

    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_connectedConnection;
    entt::scoped_connection m_disconnectedConnection;
    entt::scoped_connection m_notifyConnection;
};
