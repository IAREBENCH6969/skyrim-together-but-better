#pragma once

struct World;
struct TransportService;
struct UpdateEvent;
struct DisconnectedEvent;
struct NotifyEmote;
struct Actor;

/**
 * @brief Emote wheel: hold G (or tap it) to pick one of the game's idle animations, and everyone sees you play it.
 *
 * The wheel is drawn by the overlay. Holding G opens it with the cursor; letting go over an emote plays it, a short
 * tap leaves it open for clicking. The emote is an animation event sent to the player's behavior graph (the same
 * events the game's own idles use), sent to the server and played on every other client's copy of the player.
 * Emotes that hold a pose (sitting, lying down, playing music...) last until the player moves, jumps, picks Stop in
 * the wheel's center or starts another emote; the server keeps them for players who join later.
 */
struct EmoteService
{
    EmoteService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept;
    ~EmoteService() noexcept = default;

    TP_NOCOPYMOVE(EmoteService);

    // From the overlay, on the game thread.
    void Play(const String& acEvent) noexcept;
    void Stop() noexcept;
    void CloseWheel() noexcept;

private:
    struct Emote
    {
        const char* Event;
        const char* Label;
        uint8_t Category;
        bool Looping;
    };

    struct RemoteEmote
    {
        String Event{};
        bool Looping{};
        uint32_t PlayedOn{}; // form id of the copy it was played on, 0 while it waits
        bool Stopped{};      // the copy refused it once (still in the last emote) and was sent back to standing
        std::chrono::steady_clock::time_point Received{};
    };

    void OnUpdate(const UpdateEvent&) noexcept;
    void OnDisconnected(const DisconnectedEvent&) noexcept;
    void OnNotifyEmote(const NotifyEmote& acMessage) noexcept;

    void OpenWheel() noexcept;
    void PlayPendingEmote() noexcept;
    void Started(const Emote* acpEmote) noexcept;
    void UpdateLocalEmote() noexcept;
    void PlayRemoteEmotes() noexcept;
    [[nodiscard]] Actor* CopyOf(uint32_t aPlayerId, bool& aBusy) const noexcept;
    [[nodiscard]] static const Emote* Find(const String& acEvent) noexcept;

    World& m_world;
    TransportService& m_transport;

    bool m_wheelOpen{};
    bool m_wheelKeyWasDown{};
    std::chrono::steady_clock::time_point m_wheelOpened{};
    bool m_releaseSent{};

    // The local player's emote that holds a pose, if any.
    const Emote* m_pPose{};
    std::chrono::steady_clock::time_point m_poseStart{};
    bool m_moveKeyWasDown{};

    // An emote the graph refused while the last one still played: tried again for a few frames.
    const Emote* m_pPending{};
    uint32_t m_pendingTries{};

    Map<uint32_t, RemoteEmote> m_remote; // player id -> what they play

    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_disconnectedConnection;
    entt::scoped_connection m_notifyConnection;

    static const Emote s_emotes[];
    static const char* const s_categories[];
};
