#include <TiltedOnlinePCH.h>

#include <Services/EmoteService.h>

#include <Services/InputService.h>
#include <Services/OverlayService.h>
#include <Services/PapyrusService.h>
#include <Services/RideService.h>
#include <Services/TransportService.h>
#include <World.h>

#include <Components.h>
#include <Events/DisconnectedEvent.h>
#include <Events/UpdateEvent.h>
#include <Messages/EmoteRequest.h>
#include <Messages/NotifyEmote.h>

#include <Interface/UI.h>
#include <Misc/BSFixedString.h>
#include <PlayerCharacter.h>

#include <OverlayApp.hpp>

extern thread_local bool g_forceAnimation;

namespace
{
// G isn't bound in the base game.
constexpr int kWheelKey = 'G';
// Held at least this long, letting go of G picks the emote under the cursor; a shorter tap leaves the wheel open.
constexpr auto kHoldToPick = 300ms;
// A pose isn't broken by the key press that started it.
constexpr auto kPoseGrace = 500ms;
// Keys that end a pose: walking and jumping.
constexpr int kMoveKeys[] = {'W', 'A', 'S', 'D', VK_SPACE};
// A copy of a player plays their emote once its queued movement has played out (so a late "stop walking" doesn't cut
// the emote short), or after this long at most.
constexpr auto kRemoteWaitMax = 1s;
// Frames an emote the graph refused is tried again after standing up (about a quarter of a second).
constexpr uint32_t kPendingTries = 15;

// Back to standing, and drop anything an offset idle put in the hands (crossed arms, bound hands).
constexpr const char* kStopEvents[] = {"OffsetStop", "IdleForceDefaultState"};

// g_forceAnimation lets the event play on a remote copy, and keeps Skyrim Together's animation hook from sending it on:
// every client plays emotes itself.
bool SendEvent(Actor* apActor, const char* acpEvent) noexcept
{
    if (!apActor || !acpEvent || !*acpEvent)
        return false;
    BSFixedString event(acpEvent);
    g_forceAnimation = true;
    const bool cAccepted = apActor->SendAnimationEvent(&event);
    g_forceAnimation = false;
    return cAccepted;
}

void StopEmote(Actor* apActor) noexcept
{
    for (const char* cpEvent : kStopEvents)
        SendEvent(apActor, cpEvent);
}

void Execute(const char* acpEvent, CefRefPtr<CefListValue> apArguments = nullptr) noexcept
{
    if (auto* pApp = World::Get().GetOverlayService().GetOverlayApp())
        pApp->ExecuteAsync(acpEvent, apArguments ? apArguments : CefListValue::Create());
}

// The game window has focus and nothing is open on top of the game (overlay, console, menus).
bool PlayerIsInGame() noexcept
{
    DWORD processId = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &processId);
    if (processId != GetCurrentProcessId())
        return false;
    if (World::Get().GetOverlayService().GetActive())
        return false;
    UI* pUI = UI::Get();
    return pUI && pUI->numPausesGame == 0 && !pUI->modal && !pUI->GetMenuOpen("Console") && !pUI->IsUnpausedMenuOpen();
}

bool KeyDown(int aKey) noexcept
{
    return (GetAsyncKeyState(aKey) & 0x8000) != 0;
}

bool IsOnMount(const Actor* apActor) noexcept
{
    const void* cpFunction = apActor ? World::Get().ctx().at<PapyrusService>().Get("Actor", "IsOnMount") : nullptr;
    if (!cpFunction)
        return false;
    PapyrusFunction<bool, Actor> isOnMount(cpFunction);
    return isOnMount(apActor);
}
} // namespace

// The wheel's pages, in order.
const char* const EmoteService::s_categories[] = {
    "Greetings",
    "Gestures",
    "Emotions",
    "Music & dance",
    "Sit & rest",
    "Faith & magic",
    "Chores",
    "Soldier",
};

// Animation events of the game's own idles (IDLE records of Skyrim.esm and the DLCs) that a standing player can play.
// Looping ones hold a pose until stopped.
const EmoteService::Emote EmoteService::s_emotes[] = {
    {"IdleWave", "Wave", 0, false},
    {"IdleSalute", "Salute", 0, false},
    {"IdleSilentBow", "Bow", 0, false},
    {"IdleCO2Ceremony1Welcome", "Thank", 0, false},
    {"IdleDialogueWelcomeHandGesture", "Welcome", 0, false},
    {"IdleGetAttention", "Get attention", 0, false},
    {"IdleComeThisWay", "Come this way", 0, false},
    {"LooseDialogueResponsePositive", "Nod yes", 0, false},
    {"LooseDialogueResponseNegative", "Shake head", 0, false},
    {"IdleCiceroHappy", "Eager nod", 0, false},
    {"IdleSurrender", "Surrender", 0, true},
    {"IdlePointClose", "Point", 1, false},
    {"IdlePointFar_01", "Point far", 1, false},
    {"IdlePointFar_02", "Point ahead", 1, false},
    {"IdleLookFar", "Look far", 1, false},
    {"IdleExamine", "Examine", 1, false},
    {"OffsetArmsCrossedStart", "Cross arms", 1, true},
    {"IdleDialogueHandOnChinGesture", "Hmm...", 1, false},
    {"IdleStudy", "Ponder", 1, false},
    {"IdleWipeBrow", "Wipe brow", 1, false},
    {"IdleDialogueMovingTalkA", "Talk", 1, false},
    {"IdleDialogueMovingTalkB", "Show", 1, false},
    {"IdleDialogueMovingTalkC", "Explain", 1, false},
    {"IdleDialogueMovingTalkD", "Argue", 1, false},
    {"IdleWarmArms", "Chilly", 1, false},
    {"IdleLaugh", "Laugh", 2, false},
    {"IdleChildTaunt1", "Taunt", 2, false},
    {"IdleCiceroAgitated", "Agitated", 2, false},
    {"IdleNervous", "Nervous", 2, false},
    {"IdleCowering", "Cower", 2, true},
    {"IdleChildCryingStart", "Cry", 2, true},
    {"IdleUncontrollableCough", "Cough", 2, false},
    {"IdleGrave_01", "Mourn", 2, false},
    {"IdleChildApologize", "Sorry", 2, false},
    {"IdleChildWhineStompFeet", "Stomp feet", 2, false},
    {"IdleRitualSkull3", "Complain", 2, false},
    {"IdleApplaud2", "Clap", 3, false},
    {"IdleApplaud4", "Cheer and clap", 3, false},
    {"IdleApplaudSarcastic", "Slow clap", 3, false},
    {"IdleCiceroDance1", "Dance", 3, false},
    {"IdleCiceroDance2", "Jester dance", 3, false},
    {"IdleCiceroDance3", "Jig", 3, false},
    {"IdleCivilWarCheer", "Cheer", 3, false},
    {"SpectatorCheer", "Hooray", 3, false},
    {"IdleMQ201ToastStart", "Toast", 3, true},
    {"IdleDrink", "Drink", 3, false},
    {"IdleLuteStart", "Play lute", 3, true},
    {"IdleDrumStart", "Play drum", 3, true},
    {"IdleFluteStart", "Play flute", 3, true},
    {"IdleBlowHornImperial", "Blow horn", 3, false},
    {"IdleSitCrossLeggedEnter", "Sit cross-legged", 4, true},
    {"IdleSitLedgeEnter", "Sit on ledge", 4, true},
    {"IdleChildSitOnKnees", "Kneel", 4, true},
    {"IdleLayDownEnter", "Lie down", 4, true},
    {"IdleChildLayOnFloor", "Lie on stomach", 4, true},
    {"IdleWallLeanStart", "Lean on wall", 4, true},
    {"IdleRailLeanEnter", "Lean on rail", 4, true},
    {"IdleWarmHandsCrouched", "Warm by fire", 4, true},
    {"IdleSleepNod", "Doze off", 4, false},
    {"IdleGreybeardMeditateEnter", "Meditate", 4, true},
    {"idleFreaSorrowLoopEnter", "Kneel in sorrow", 4, true},
    {"IdlePray", "Pray", 5, false},
    {"IdlePrayCrouchedEnter", "Kneel and pray", 5, true},
    {"IdleRitualStart", "Ritual", 5, true},
    {"IdleCO2Ceremony2Blessing", "Bless", 5, false},
    {"IdleCO2Ceremony3Chest", "Swear an oath", 5, false},
    {"IdleGrave_02", "Pay respects", 5, false},
    {"IdleMagic_01", "Conjure", 5, false},
    {"IdleHandCut", "Blood oath", 5, false},
    {"IdleBloodPortalActivate", "Bite hand", 5, false},
    {"idleLooseSweepingStart", "Sweep", 6, true},
    {"IdleHoe", "Hoe", 6, false},
    {"IdleKneelingEnter", "Inspect ground", 6, true},
    {"IdleSearchingChest", "Rummage", 6, false},
    {"IdlePickup_Ground", "Pick up", 6, false},
    {"IdleGive", "Give", 6, false},
    {"IdleTake", "Take", 6, false},
    {"IdleLockPick", "Pick lock", 6, false},
    {"IdleCleanSword", "Clean sword", 6, false},
    {"IdleBook_Read", "Read book", 6, false},
    {"IdleNoteRead", "Read note", 6, false},
    {"IdleWriteLedgerEnter", "Write", 6, true},
    {"IdleSell", "Show potion", 6, false},
    {"IdleDrinkPotion", "Drink potion", 6, false},
    {"idleEatingStandingStart", "Eat", 6, true},
    {"IdleHandsBehindBack", "At ease", 7, true},
    {"IdleSnapToAttention", "Attention!", 7, false},
    {"IdleInjured", "Injured", 7, true},
    {"IdleWounded_01", "Wounded", 7, true},
    {"IdleWounded_02", "Badly hurt", 7, true},
    {"IdlePrisonerBeat", "Punch", 7, false},
    {"OffsetBoundStandingStart", "Hands bound", 7, true},
    {"IdleBoundKneesStart", "Kneel bound", 7, true},
    {"IdleExecutioneeIdle", "Await fate", 7, true},
};

EmoteService::EmoteService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept
    : m_world(aWorld)
    , m_transport(aTransport)
{
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&EmoteService::OnUpdate>(this);
    m_disconnectedConnection = aDispatcher.sink<DisconnectedEvent>().connect<&EmoteService::OnDisconnected>(this);
    m_notifyConnection = aDispatcher.sink<NotifyEmote>().connect<&EmoteService::OnNotifyEmote>(this);
}

const EmoteService::Emote* EmoteService::Find(const String& acEvent) noexcept
{
    for (const Emote& cEmote : s_emotes)
    {
        if (acEvent == cEmote.Event)
            return &cEmote;
    }
    return nullptr;
}

void EmoteService::OnUpdate(const UpdateEvent&) noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    const bool cKeyDown = KeyDown(kWheelKey);
    const bool cPressed = cKeyDown && !m_wheelKeyWasDown;
    const bool cReleased = !cKeyDown && m_wheelKeyWasDown;
    m_wheelKeyWasDown = cKeyDown;

    // F2 or Escape closed the overlay under the wheel.
    if (m_wheelOpen && !m_world.GetOverlayService().GetActive())
    {
        m_wheelOpen = false;
        Execute("emoteWheelClose");
    }

    if (m_wheelOpen)
    {
        if (cReleased && !m_releaseSent && cNow - m_wheelOpened >= kHoldToPick)
        {
            // The overlay answers with emotePlay (cursor over an emote), emoteStop (over the center) or
            // emoteWheelClose (nothing).
            m_releaseSent = true;
            Execute("emoteWheelRelease");
        }
        else if (cPressed)
            CloseWheel();
    }
    else if (cPressed && PlayerIsInGame())
        OpenWheel();

    PlayPendingEmote();
    UpdateLocalEmote();
    PlayRemoteEmotes();
}

void EmoteService::OpenWheel() noexcept
{
    auto pCategories = CefListValue::Create();
    for (size_t i = 0; i < std::size(s_categories); ++i)
        pCategories->SetString(i, s_categories[i]);

    auto pEmotes = CefListValue::Create();
    for (size_t i = 0; i < std::size(s_emotes); ++i)
    {
        auto pEmote = CefListValue::Create();
        pEmote->SetString(0, s_emotes[i].Event);
        pEmote->SetString(1, s_emotes[i].Label);
        pEmote->SetInt(2, s_emotes[i].Category);
        pEmote->SetBool(3, s_emotes[i].Looping);
        pEmotes->SetList(i, pEmote);
    }

    auto pArguments = CefListValue::Create();
    pArguments->SetList(0, pCategories);
    pArguments->SetList(1, pEmotes);
    pArguments->SetString(2, m_pPose ? m_pPose->Event : "");

    // The wheel goes up before the overlay is active, so the overlay shows the wheel and not its menus and chat.
    Execute("emoteWheelOpen", pArguments);
    InputService::SetOverlayActive(true);

    m_wheelOpen = m_world.GetOverlayService().GetActive();
    m_wheelOpened = std::chrono::steady_clock::now();
    m_releaseSent = false;
    if (!m_wheelOpen)
        Execute("emoteWheelClose");
}

void EmoteService::CloseWheel() noexcept
{
    if (!m_wheelOpen)
        return;
    m_wheelOpen = false;
    Execute("emoteWheelClose");
    InputService::SetOverlayActive(false);
}

void EmoteService::Play(const String& acEvent) noexcept
{
    CloseWheel();

    const Emote* cpEmote = Find(acEvent);
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!cpEmote || !pPlayer)
        return;

    if (IsOnMount(pPlayer) || RideService::IsSeated(pPlayer->formID))
    {
        Utils::ShowHudMessage("You can't emote on a horse");
        return;
    }

    // A new emote replaces a pose (the stop isn't sent: the new emote replaces it on the others' copies too).
    if (m_pPose)
    {
        StopEmote(pPlayer);
        m_pPose = nullptr;
    }

    m_pPending = nullptr;
    if (!SendEvent(pPlayer, cpEmote->Event))
    {
        // Weapon out: the idle can't play, say why.
        if (pPlayer->actorState.IsWeaponDrawn())
        {
            spdlog::info("[EmoteService]: {} refused by the behavior graph (weapon drawn)", cpEmote->Event);
            Utils::ShowHudMessage("Put your weapon away to do that");
            return;
        }
        // Most often the last emote is still playing and the graph won't leave it for a new idle: stand up first and
        // play the new one on the next frame (see PlayPendingEmote).
        StopEmote(pPlayer);
        m_pPending = cpEmote;
        m_pendingTries = 0;
        return;
    }

    Started(cpEmote);
}

void EmoteService::PlayPendingEmote() noexcept
{
    if (!m_pPending)
        return;

    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const Emote* cpEmote = m_pPending;
    if (!pPlayer)
    {
        m_pPending = nullptr;
        return;
    }

    if (SendEvent(pPlayer, cpEmote->Event))
    {
        spdlog::info("[EmoteService]: {} played after standing up ({} frames)", cpEmote->Event, m_pendingTries + 1);
        m_pPending = nullptr;
        Started(cpEmote);
        return;
    }

    if (++m_pendingTries < kPendingTries)
        return;

    spdlog::info("[EmoteService]: {} refused by the behavior graph, even after standing up", cpEmote->Event);
    Utils::ShowHudMessage("You can't do that right now");
    m_pPending = nullptr;
}

void EmoteService::Started(const Emote* acpEmote) noexcept
{
    spdlog::info("[EmoteService]: playing {} ({})", acpEmote->Event, acpEmote->Label);
    if (acpEmote->Looping)
    {
        m_pPose = acpEmote;
        m_poseStart = std::chrono::steady_clock::now();
        m_moveKeyWasDown = true; // a key held right now doesn't count until it's let go
    }

    if (m_transport.IsOnline())
    {
        EmoteRequest request;
        request.Event = acpEmote->Event;
        request.Looping = acpEmote->Looping;
        m_transport.Send(request);
    }
}

void EmoteService::Stop() noexcept
{
    CloseWheel();

    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer)
        return;

    StopEmote(pPlayer);
    m_pPending = nullptr;
    if (m_pPose)
        spdlog::info("[EmoteService]: stopped {}", m_pPose->Event);
    m_pPose = nullptr;

    if (m_transport.IsOnline())
        m_transport.Send(EmoteRequest{});
}

void EmoteService::UpdateLocalEmote() noexcept
{
    if (!m_pPose)
        return;

    bool moving = false;
    for (int key : kMoveKeys)
        moving = moving || KeyDown(key);
    const bool cStartedMoving = moving && !m_moveKeyWasDown;
    m_moveKeyWasDown = moving;

    if (!cStartedMoving || std::chrono::steady_clock::now() - m_poseStart < kPoseGrace || !PlayerIsInGame())
        return;

    Stop();
}

void EmoteService::OnNotifyEmote(const NotifyEmote& acMessage) noexcept
{
    if (acMessage.PlayerId == m_transport.GetLocalPlayerId())
        return;

    if (acMessage.Event.empty())
    {
        bool busy = false;
        Actor* pCopy = CopyOf(acMessage.PlayerId, busy);
        spdlog::debug("[EmoteService]: player {} stopped emoting (copy {:X})", acMessage.PlayerId, pCopy ? pCopy->formID : 0);
        if (pCopy)
            StopEmote(pCopy);
        m_remote.erase(acMessage.PlayerId);
        return;
    }

    if (!Find(acMessage.Event))
        return;

    RemoteEmote& emote = m_remote[acMessage.PlayerId];
    // A pose being replaced: the copy stands up first, as the player did.
    if (emote.PlayedOn && emote.Looping)
    {
        if (Actor* pCopy = Cast<Actor>(TESForm::GetById(emote.PlayedOn)))
            StopEmote(pCopy);
    }
    emote.Event = acMessage.Event;
    emote.Looping = acMessage.Looping;
    emote.PlayedOn = 0;
    emote.Stopped = false;
    emote.Received = std::chrono::steady_clock::now();
}

void EmoteService::PlayRemoteEmotes() noexcept
{
    if (m_remote.empty())
        return;

    const auto cNow = std::chrono::steady_clock::now();
    for (auto itor = m_remote.begin(); itor != m_remote.end();)
    {
        const uint32_t cPlayerId = itor->first;
        RemoteEmote& emote = itor.value();

        bool busy = false;
        Actor* pCopy = CopyOf(cPlayerId, busy);
        // A one-off emote of a player we can't see is dropped.
        if (!pCopy && !emote.Looping && cNow - emote.Received >= kRemoteWaitMax)
        {
            itor = m_remote.erase(itor);
            continue;
        }
        // A pose is played again on a new copy of the player (they came back into view, or we arrived).
        if (!pCopy || pCopy->formID == emote.PlayedOn || (busy && cNow - emote.Received < kRemoteWaitMax))
        {
            ++itor;
            continue;
        }

        const bool cPlayed = SendEvent(pCopy, emote.Event.c_str());
        spdlog::debug("[EmoteService]: {} on player {}'s copy {:X}: {}", emote.Event.c_str(), cPlayerId, pCopy->formID, cPlayed);

        // The copy is still in the player's last emote, which their own character left for this one: the copy's graph
        // refuses a new idle there. It stands up first and plays the emote on the next frame.
        if (!cPlayed && !emote.Stopped)
        {
            StopEmote(pCopy);
            emote.Stopped = true;
            ++itor;
            continue;
        }

        // One-off emotes are done with; poses are kept, for a new copy.
        if (!emote.Looping)
        {
            itor = m_remote.erase(itor);
            continue;
        }
        emote.PlayedOn = pCopy->formID;
        ++itor;
    }
}

Actor* EmoteService::CopyOf(uint32_t aPlayerId, bool& aBusy) const noexcept
{
    aBusy = false;
    auto view = m_world.view<FormIdComponent, PlayerComponent>();
    for (auto entity : view)
    {
        if (view.get<PlayerComponent>(entity).Id != aPlayerId)
            continue;

        auto* pActor = Cast<Actor>(TESForm::GetById(view.get<FormIdComponent>(entity).Id));
        if (!pActor || pActor == PlayerCharacter::Get() || !pActor->GetNiNode() || !pActor->animationGraphHolder.IsReady())
            return nullptr;

        if (const auto* cpAnimation = m_world.try_get<RemoteAnimationComponent>(entity))
            aBusy = !cpAnimation->TimePoints.empty();
        return pActor;
    }
    return nullptr;
}

void EmoteService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    m_remote.clear();
}
