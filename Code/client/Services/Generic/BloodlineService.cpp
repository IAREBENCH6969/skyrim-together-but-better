#include <TiltedOnlinePCH.h>

#include <Services/BloodlineService.h>

#include <Services/OverlayService.h>
#include <Services/PapyrusService.h>
#include <Services/PartyService.h>
#include <Services/TransportService.h>
#include <World.h>

#include <Components.h>
#include <Events/DisconnectedEvent.h>
#include <Events/UpdateEvent.h>
#include <Messages/BloodlineRequest.h>
#include <Messages/NotifyBloodline.h>

#include <Forms/BGSAction.h>
#include <Forms/BGSKeyword.h>
#include <Forms/TESIdleForm.h>
#include <Forms/SpellItem.h>
#include <Forms/TESRace.h>
#include <Games/ActorExtension.h>
#include <Games/Animation/ActorMediator.h>
#include <Games/Animation/PairedAnimation.h>
#include <Games/Animation/TESActionData.h>
#include <Games/TES.h>
#include <PlayerCharacter.h>

#include <OverlayApp.hpp>

extern thread_local bool g_forceAnimation;

namespace
{
// Base game forms (Skyrim.esm).
constexpr uint32_t kSanguinareVampiris = 0xB8780; // SPEL DiseaseSanguinareVampiris
constexpr uint32_t kBeastForm = 0x92C48;          // SPEL WerewolfChange
constexpr uint32_t kVampireKeyword = 0xA82BB;     // KYWD Vampire, on every vampire race
constexpr uint32_t kWerewolfBeastRace = 0xCDD84;  // RACE WerewolfBeastRace
constexpr uint32_t kActionIdle = 0x13002; // AACT ActionIdle
// The game's own paired idles, both actors in one animation. Without them (false), each side plays a one-person idle.
constexpr bool kPairedAnimations = true;
// Dawnguard IDLE IdleVampireStandingFeedFront_Loose, paired: Serana's bite when she turns the player
// (DLC1VampireTurnScript.ReceiveHarkonsGift plays it with PlayIdleWithTarget, Serana on the player).
constexpr uint32_t kStandingFeedIdle = 0xE6A8;
// Dawnguard IDLE pa_VampireLordChangePlayer, paired, Vampire Lord behavior only: Harkon's bite in Lord form, same
// script. It leaves the bitten one in the paired state; the script then plays DLC1PairEnd on them.
constexpr uint32_t kVampireLordBiteIdle = 0x17638;
constexpr uint32_t kPairEndIdle = 0x14CF5;       // Dawnguard IDLE DLC1PairEnd, sends PairEnd to the graph
constexpr uint32_t kWristCutIdle = 0x10194C;     // IDLE pa_WereWolf_CutWrist, paired: the Companions' blood ritual
// How long each clip runs (hkaAnimation duration in its .hkx) plus a margin. The game drives both actors meanwhile,
// see PairedAnimation; once the clip is over they go back to following their owners even if bIsSynced stays set.
constexpr auto kStandingFeedLength = 3470ms + 1500ms;  // paired_vampfeedfront.hkx
constexpr auto kVampireLordBiteLength = 3000ms + 1500ms; // paired_vampirelord_feedfront.hkx
constexpr auto kWristCutClip = 11430ms;
constexpr auto kWristCutLength = kWristCutClip + 1500ms;    // paired_wwcutwrist.hkx
// How far in front of the giver the receiver stands when a paired idle starts (game units). The game doesn't pull the
// two together for an idle played from a script (the quests walk them there first), so we place the receiver.
constexpr float kStandingFeedDistance = 60.f;
constexpr float kVampireLordBiteDistance = 80.f;
constexpr float kWristCutDistance = 90.f; // the werewolf is bigger
// The graph needs a moment to enter the paired animation before bIsSynced says whether it still runs.
constexpr auto kPairedIdleStartup = 700ms;
// One-person idles on each side, with no conditions.
constexpr uint32_t kBiteIdle = 0xE8640;          // IDLE IdleCannibalFeedStanding_Loose, leans in to feed
constexpr uint32_t kBittenIdle = 0xD8735;        // IDLE IdleBracedPain
constexpr uint32_t kGiveIdle = 0xB5E20;          // IDLE IdleGive, holds out a hand
constexpr uint32_t kDrinkIdle = 0xD33B0;         // IDLE IdleDrinkPotion
constexpr uint32_t kWerewolfHowlIdle = 0xCDD9F;  // IDLE HowlStart, werewolf beast form
constexpr uint32_t kWerewolfHowlEnd = 0xDC15E;   // IDLE HowlRelease
constexpr uint32_t kDefaultStateIdle = 0x86840;  // IDLE IdleForceDefaultState, ends an idle that would go on
// Dawnguard.esm forms (base ids, without the load order index).
constexpr uint32_t kVampireLordPower = 0x283B;      // SPEL DLC1VampireChange
constexpr uint32_t kVampireLordBeastRace = 0x283A; // RACE DLC1VampireBeastRace

// A bite or a drink of blood needs the two players next to each other (game units, about 4 m).
constexpr float kReach = 300.f;

constexpr auto kCheckInterval = 2s;
// The receiver reacts a moment after the giver starts; looping idles are ended after a few seconds.
constexpr auto kReactionDelay = 700ms;
constexpr auto kLoopingIdleLength = 4s;
// The server only relays changes, but a report that got lost (sent before the server knew us) is sent again.
constexpr auto kReportInterval = 30s;

const char* GiftName(BloodGift aGift) noexcept
{
    switch (aGift)
    {
    case BloodGift::VampireBite: return "a vampire's bite";
    case BloodGift::VampireLordBite: return "a Vampire Lord's bite";
    case BloodGift::WerewolfBlood: return "a werewolf's blood";
    default: return "their blood";
    }
}

TESForm* DawnguardForm(uint32_t aBaseId) noexcept
{
    Mod* pDawnguard = ModManager::Get()->GetByName("Dawnguard.esm");
    if (!pDawnguard || !pDawnguard->IsLoaded())
        return nullptr;
    return TESForm::GetById(pDawnguard->GetFormId(aBaseId));
}

// The game's own Papyrus natives, looked up by name; null until the VM registered them.
bool HasSpell(Actor* apActor, TESForm* apSpell) noexcept
{
    if (!apActor || !apSpell)
        return false;
    const void* cpFunction = World::Get().ctx().at<PapyrusService>().Get("Actor", "HasSpell");
    if (!cpFunction)
        return false;
    PapyrusFunction<bool, Actor, TESForm*> hasSpell(cpFunction);
    return hasSpell(apActor, apSpell);
}

bool AddSpell(Actor* apActor, TESForm* apSpell) noexcept
{
    SpellItem* pSpell = Cast<SpellItem>(apSpell);
    if (!apActor || !pSpell)
        return false;
    const void* cpFunction = World::Get().ctx().at<PapyrusService>().Get("Actor", "AddSpell");
    if (!cpFunction)
        return false;
    PapyrusFunction<bool, Actor, SpellItem*, bool> addSpell(cpFunction);
    // Not verbose: we show our own message.
    return addSpell(apActor, pSpell, false);
}

// AddSpell fails for a spell the actor already has (a second bite while Sanguinare Vampiris runs): that still counts.
bool GiveSpell(Actor* apActor, TESForm* apSpell) noexcept
{
    return HasSpell(apActor, apSpell) || AddSpell(apActor, apSpell);
}

bool HasKeyword(TESForm* apForm, uint32_t aKeywordId) noexcept
{
    BGSKeyword* pKeyword = Cast<BGSKeyword>(TESForm::GetById(aKeywordId));
    if (!apForm || !pKeyword)
        return false;
    const void* cpFunction = World::Get().ctx().at<PapyrusService>().Get("Form", "HasKeyword");
    if (!cpFunction)
        return false;
    PapyrusFunction<bool, TESForm, BGSKeyword*> hasKeyword(cpFunction);
    return hasKeyword(apForm, pKeyword);
}

// Plays the idle on apActor. g_forceAnimation lets it play on a remote copy and keeps the animation hook from sending
// it to the other players, who play it on their own copies.
bool PlayIdle(Actor* apActor, TESIdleForm* apIdle) noexcept
{
    BGSAction* pAction = Cast<BGSAction>(TESForm::GetById(kActionIdle));
    if (!apActor || !apIdle || !pAction)
        return false;

    g_forceAnimation = true;
    TESActionData actionData(2, apActor, pAction, nullptr);
    actionData.idleForm = apIdle;
    bool played = ActorMediator::Get()->ForceAction(&actionData);
    // The action is refused when the idle's conditions aren't met for this actor; then the way scripts play idles.
    if (!played)
        played = apActor->PlayIdle(apIdle);
    g_forceAnimation = false;
    return played;
}

// Plays a paired idle on apActor with apTarget as the partner, the way the game's scripts do.
bool PlayPairedIdle(Actor* apActor, TESIdleForm* apIdle, TESObjectREFR* apTarget) noexcept
{
    if (!apActor || !apIdle || !apTarget)
        return false;

    g_forceAnimation = true;
    bool played = false;
    if (const void* cpFunction = World::Get().ctx().at<PapyrusService>().Get("Actor", "PlayIdleWithTarget"))
    {
        PapyrusFunction<bool, Actor, TESIdleForm*, TESObjectREFR*> playIdleWithTarget(cpFunction);
        played = playIdleWithTarget(apActor, apIdle, apTarget);
    }
    g_forceAnimation = false;
    return played;
}

// Puts apAsker aDistance in front of apGiver, facing them, as the paired idle expects. Every client does it on its own
// copies from the same positions, so the two line up on every screen.
NiPoint3 AlignForPairedIdle(Actor* apGiver, Actor* apAsker, float aDistance) noexcept
{
    constexpr float cPi = 3.14159265f;
    const float cHeading = apGiver->rotation.z;
    NiPoint3 position = apGiver->position;
    position.x += aDistance * std::sin(cHeading);
    position.y += aDistance * std::cos(cHeading);
    float facing = cHeading + cPi;
    if (facing >= 2.f * cPi)
        facing -= 2.f * cPi;
    apAsker->ForcePosition(position);
    apAsker->SetRotation(apAsker->rotation.x, apAsker->rotation.y, facing);
    return position;
}

void Execute(const char* acpEvent, CefRefPtr<CefListValue> apArguments) noexcept
{
    if (auto* pApp = World::Get().GetOverlayService().GetOverlayApp())
        pApp->ExecuteAsync(acpEvent, apArguments);
}

void Hud(const std::string& acMessage) noexcept
{
    Utils::ShowHudMessage(String(acMessage));
}
} // namespace

BloodlineService::BloodlineService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept
    : m_world(aWorld)
    , m_transport(aTransport)
{
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&BloodlineService::OnUpdate>(this);
    m_disconnectedConnection = aDispatcher.sink<DisconnectedEvent>().connect<&BloodlineService::OnDisconnected>(this);
    m_notifyConnection = aDispatcher.sink<NotifyBloodline>().connect<&BloodlineService::OnNotifyBloodline>(this);
}

Bloodline BloodlineService::GetBloodline(uint32_t aPlayerId) const noexcept
{
    auto itor = m_players.find(aPlayerId);
    return itor != m_players.end() ? itor->second : Bloodline::None;
}

Bloodline BloodlineService::DetectLocalBloodline() noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || !pPlayer->race)
        return Bloodline::None;

    TESRace* pRace = pPlayer->race;
    TESForm* pLordRace = DawnguardForm(kVampireLordBeastRace);

    if (pRace->formID == kWerewolfBeastRace || HasSpell(pPlayer, TESForm::GetById(kBeastForm)))
        return Bloodline::Werewolf;
    if ((pLordRace && pRace == pLordRace) || HasSpell(pPlayer, DawnguardForm(kVampireLordPower)))
        return Bloodline::VampireLord;

    // The native echoes to the console, so only ask when the race changes.
    static uint32_t s_lastRaceId = 0;
    static bool s_lastRaceIsVampire = false;
    if (pRace->formID != s_lastRaceId)
    {
        s_lastRaceId = pRace->formID;
        s_lastRaceIsVampire = HasKeyword(pRace, kVampireKeyword);
    }
    return s_lastRaceIsVampire ? Bloodline::Vampire : Bloodline::None;
}

BloodForm BloodlineService::DetectLocalForm() noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || !pPlayer->race)
        return BloodForm::Mortal;
    if (pPlayer->race->formID == kWerewolfBeastRace)
        return BloodForm::Werewolf;
    const TESForm* cpLordRace = DawnguardForm(kVampireLordBeastRace);
    return cpLordRace && pPlayer->race == cpLordRace ? BloodForm::VampireLord : BloodForm::Mortal;
}

void BloodlineService::OnUpdate(const UpdateEvent&) noexcept
{
    if (!m_pendingIdles.empty())
        PlayPendingIdles();

    if (m_pairedGiver)
        UpdatePairedIdle();

    if (!m_transport.IsOnline())
        return;

    const auto cNow = std::chrono::steady_clock::now();
    if (cNow < m_nextCheck)
        return;
    m_nextCheck = cNow + kCheckInterval;

    const Bloodline cDetected = DetectLocalBloodline();

    // Sanguinare Vampiris from a Vampire Lord's bite has run its course: now the Lord's power.
    if (m_lordBloodlinePending && cDetected == Bloodline::Vampire)
    {
        m_lordBloodlinePending = false;
        if (AddSpell(PlayerCharacter::Get(), DawnguardForm(kVampireLordPower)))
        {
            Hud("The Vampire Lord's blood awakens in you. You can now take the form of a Vampire Lord.");
            m_nextCheck = cNow; // report the new state right away
        }
        return;
    }
    if (cDetected == Bloodline::Werewolf || cDetected == Bloodline::VampireLord)
        m_lordBloodlinePending = false;

    if (cDetected == m_localBloodline && m_reported && cNow < m_nextReport)
        return;

    const bool cChanged = cDetected != m_localBloodline || !m_reported;
    m_localBloodline = cDetected;
    m_reported = true;
    m_nextReport = cNow + kReportInterval;

    BloodlineRequest request;
    request.Action = BloodlineAction::Report;
    request.State = cDetected;
    m_transport.Send(request);

    if (cChanged)
    {
        spdlog::info("[BloodlineService]: local bloodline is {}", static_cast<int>(cDetected));
        auto pArguments = CefListValue::Create();
        pArguments->SetInt(0, static_cast<int>(cDetected));
        Execute("bloodlineSelf", pArguments);
    }
}

void BloodlineService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    m_reported = false;
    m_players.clear();
    m_askedBy.clear();
    m_pendingIdles.clear();
}

void BloodlineService::Ask(uint32_t aPlayerId, BloodGift aGift) noexcept
{
    if (!m_transport.IsOnline() || aGift >= BloodGift::Count)
        return;

    const String cName = NameOf(aPlayerId);
    const Bloodline cSelf = DetectLocalBloodline();
    const Bloodline cOther = GetBloodline(aPlayerId);

    if (!CanGiveBloodGift(cOther, aGift))
    {
        Hud(fmt::format("{} can't give you {}", cName, GiftName(aGift)));
        return;
    }
    if (!CanReceiveBloodGift(cSelf, aGift))
    {
        if (cSelf == Bloodline::Werewolf)
            Hud("Your beast blood rejects it. Cure your lycanthropy first.");
        else if (aGift == BloodGift::WerewolfBlood && cSelf != Bloodline::None)
            Hud("The blood of a vampire and a werewolf don't mix. Cure your vampirism first.");
        else
            Hud(fmt::format("You already carry that curse; {} has nothing more to give you", cName));
        return;
    }
    if (!NearbyCopyOf(aPlayerId))
    {
        Hud(fmt::format("Stand next to {} to ask for {}", cName, GiftName(aGift)));
        return;
    }

    BloodlineRequest request;
    request.Action = BloodlineAction::Ask;
    request.PlayerId = aPlayerId;
    request.Gift = aGift;
    m_transport.Send(request);

    Hud(fmt::format("You asked {} for {}", cName, GiftName(aGift)));
}

void BloodlineService::Accept(uint32_t aAskerId) noexcept
{
    auto itor = m_askedBy.find(aAskerId);
    if (itor == m_askedBy.end())
        return;
    const BloodGift cGift = itor->second;
    m_askedBy.erase(itor);

    if (!CanGiveBloodGift(DetectLocalBloodline(), cGift))
    {
        Hud(fmt::format("You can't give {} right now", GiftName(cGift)));
        SendDecline(aAskerId, BloodlineCloseReason::NotEligible);
        return;
    }
    if (!NearbyCopyOf(aAskerId))
    {
        Hud(fmt::format("{} is too far away", NameOf(aAskerId)));
        SendDecline(aAskerId, BloodlineCloseReason::TooFar);
        return;
    }

    BloodlineRequest request;
    request.Action = BloodlineAction::Accept;
    request.PlayerId = aAskerId;
    request.Form = DetectLocalForm();
    m_transport.Send(request);
}

void BloodlineService::Decline(uint32_t aAskerId) noexcept
{
    if (m_askedBy.erase(aAskerId))
        SendDecline(aAskerId, BloodlineCloseReason::Declined);
}

void BloodlineService::Cancel() noexcept
{
    BloodlineRequest request;
    request.Action = BloodlineAction::Cancel;
    m_transport.Send(request);
}

void BloodlineService::SendDecline(uint32_t aAskerId, BloodlineCloseReason aReason) noexcept
{
    BloodlineRequest request;
    request.Action = BloodlineAction::Decline;
    request.PlayerId = aAskerId;
    request.Reason = aReason;
    m_transport.Send(request);
}

void BloodlineService::OnNotifyBloodline(const NotifyBloodline& acMessage) noexcept
{
    switch (acMessage.Event)
    {
    case BloodlineEvent::State:
    {
        m_players[acMessage.PlayerId] = acMessage.State;
        auto pArguments = CefListValue::Create();
        pArguments->SetInt(0, acMessage.PlayerId);
        pArguments->SetInt(1, static_cast<int>(acMessage.State));
        Execute("bloodlineState", pArguments);
        break;
    }
    case BloodlineEvent::Asked:
    {
        spdlog::info("[BloodlineService]: player {} asks for gift {}", acMessage.PlayerId, static_cast<int>(acMessage.Gift));
        m_askedBy[acMessage.PlayerId] = acMessage.Gift;
        // The answer is given in the overlay; say so in case it's closed.
        Hud(fmt::format("{} asks you for {}. Answer in the overlay.", NameOf(acMessage.PlayerId), GiftName(acMessage.Gift)));
        auto pArguments = CefListValue::Create();
        pArguments->SetInt(0, acMessage.PlayerId);
        pArguments->SetInt(1, static_cast<int>(acMessage.Gift));
        Execute("bloodlineAsked", pArguments);
        break;
    }
    case BloodlineEvent::Feed: PlayFeedAnimation(acMessage.PlayerId, acMessage.TargetId, acMessage.Gift, acMessage.Form); break;
    case BloodlineEvent::Granted: ApplyGift(acMessage.PlayerId, acMessage.Gift); break;
    case BloodlineEvent::Closed:
    {
        m_askedBy.erase(acMessage.PlayerId);
        const String cName = NameOf(acMessage.PlayerId);
        switch (acMessage.Reason)
        {
        case BloodlineCloseReason::Completed:
            Hud(acMessage.Gift == BloodGift::WerewolfBlood ? fmt::format("You shared your blood with {}", cName) : fmt::format("You bit {}", cName));
            break;
        case BloodlineCloseReason::Declined: Hud(fmt::format("{} turned you down", cName)); break;
        case BloodlineCloseReason::Cancelled: Hud(fmt::format("{} withdrew their request", cName)); break;
        case BloodlineCloseReason::Expired: Hud(fmt::format("The request between you and {} expired", cName)); break;
        case BloodlineCloseReason::Disconnected: Hud(fmt::format("{} left", cName)); break;
        case BloodlineCloseReason::NotEligible: Hud(fmt::format("{} can't be shared between you and {} right now", GiftName(acMessage.Gift), cName)); break;
        case BloodlineCloseReason::TooFar: Hud(fmt::format("You were too far from {}", cName)); break;
        default: break;
        }
        auto pArguments = CefListValue::Create();
        pArguments->SetInt(0, static_cast<int>(acMessage.Reason));
        pArguments->SetInt(1, acMessage.PlayerId);
        pArguments->SetInt(2, static_cast<int>(acMessage.Gift));
        Execute("bloodlineClosed", pArguments);
        break;
    }
    default: break;
    }
}

void BloodlineService::ApplyGift(uint32_t aGiverId, BloodGift aGift) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const String cName = NameOf(aGiverId);
    const Bloodline cSelf = DetectLocalBloodline();
    spdlog::info("[BloodlineService]: player {} gave us gift {} (we are {})", aGiverId, static_cast<int>(aGift), static_cast<int>(cSelf));

    if (!CanReceiveBloodGift(cSelf, aGift))
    {
        Hud(fmt::format("{}'s gift has no hold on you", cName));
        return;
    }

    bool applied = false;
    switch (aGift)
    {
    case BloodGift::VampireBite:
        applied = GiveSpell(pPlayer, TESForm::GetById(kSanguinareVampiris));
        if (applied)
            Hud(fmt::format("{} bit you. You have contracted Sanguinare Vampiris; in three days you will become a vampire.", cName));
        break;
    case BloodGift::VampireLordBite:
        if (cSelf == Bloodline::Vampire)
        {
            applied = AddSpell(pPlayer, DawnguardForm(kVampireLordPower));
            if (applied)
                Hud(fmt::format("{} shared the blood of a Vampire Lord. You can now take the form of a Vampire Lord.", cName));
        }
        else
        {
            applied = GiveSpell(pPlayer, TESForm::GetById(kSanguinareVampiris));
            if (applied)
            {
                m_lordBloodlinePending = true;
                Hud(fmt::format("{}, a Vampire Lord, bit you. You have contracted Sanguinare Vampiris; once you turn, the Lord's power is yours.", cName));
            }
        }
        break;
    case BloodGift::WerewolfBlood:
        applied = AddSpell(pPlayer, TESForm::GetById(kBeastForm));
        if (applied)
            Hud(fmt::format("You drank {}'s blood. The beast blood is yours: you can now use Beast Form.", cName));
        break;
    default: break;
    }

    if (!applied)
    {
        spdlog::error("[BloodlineService]: could not apply gift {} (is Dawnguard loaded?)", static_cast<int>(aGift));
        Hud("Nothing happened. (The spell couldn't be found; Vampire Lords need Dawnguard.)");
    }

    m_nextCheck = {}; // report the change on the next frame
}

void BloodlineService::PlayFeedAnimation(uint32_t aGiverId, uint32_t aAskerId, BloodGift aGift, BloodForm aGiverForm) noexcept
{
    Actor* pGiver = ActorOf(aGiverId);
    Actor* pAsker = ActorOf(aAskerId);
    if (!pGiver || !pAsker || !pGiver->race || pGiver->GetParentCellEx() != pAsker->GetParentCellEx())
    {
        spdlog::debug("[BloodlineService]: no feed animation, players {} and {} aren't both here", aGiverId, aAskerId);
        return;
    }

    const float cDx = pGiver->position.x - pAsker->position.x;
    const float cDy = pGiver->position.y - pAsker->position.y;
    const float cDz = pGiver->position.z - pAsker->position.z;
    if (cDx * cDx + cDy * cDy + cDz * cDz > kReach * kReach)
    {
        spdlog::debug("[BloodlineService]: no feed animation, players {} and {} are too far apart", aGiverId, aAskerId);
        return;
    }

    const auto cNow = std::chrono::steady_clock::now();
    // The giver says which form they're in: our copy of them may still be respawning after a transformation.
    const bool cGiverIsLord = aGiverForm == BloodForm::VampireLord;
    const bool cGiverIsBeast = aGiverForm != BloodForm::Mortal;
    const TESForm* cpLordRace = DawnguardForm(kVampireLordBeastRace);
    const bool cCopyIsBeast = pGiver->race->formID == kWerewolfBeastRace || (cpLordRace && pGiver->race == cpLordRace);
    if (cCopyIsBeast != cGiverIsBeast)
        spdlog::warn("[BloodlineService]: our copy {:X} of player {} has race {:X}, but they are in form {}", pGiver->formID, aGiverId, pGiver->race->formID,
                     static_cast<int>(aGiverForm));

    const bool cGiverIsWerewolf = aGiverForm == BloodForm::Werewolf;

    // The game's paired idles: Serana's bite, Harkon's bite in Lord form, the Companions' blood ritual.
    // In the Companions' ritual (C03BloodRitual) Skjor, human, plays pa_WereWolf_CutWrist on Aela in beast form: the
    // target half is a werewolf animation (human&werewolf), so the receiver cuts the transformed giver's wrist. A human
    // target never enters it, so a giver in mortal form gets the one-person idles below.
    const bool cBloodRitual = aGift == BloodGift::WerewolfBlood && cGiverIsWerewolf;
    const bool cBite = aGift != BloodGift::WerewolfBlood && (!cGiverIsBeast || cGiverIsLord);
    if (kPairedAnimations && (cBloodRitual || cBite))
    {
        TESIdleForm* pIdle = nullptr;
        std::chrono::milliseconds length{};
        float distance = 0.f;
        if (aGift == BloodGift::WerewolfBlood)
        {
            pIdle = Cast<TESIdleForm>(TESForm::GetById(kWristCutIdle));
            length = kWristCutLength;
            distance = kWristCutDistance;
        }
        else if (cGiverIsLord)
        {
            pIdle = Cast<TESIdleForm>(DawnguardForm(kVampireLordBiteIdle));
            length = kVampireLordBiteLength;
            distance = kVampireLordBiteDistance;
        }
        else
        {
            pIdle = Cast<TESIdleForm>(DawnguardForm(kStandingFeedIdle));
            length = kStandingFeedLength;
            distance = kStandingFeedDistance;
        }

        if (pIdle)
        {
            // Who plays the idle and who it's played on: the giver bites, the receiver cuts the werewolf's wrist.
            Actor* pActor = cBloodRitual ? pAsker : pGiver;
            Actor* pTarget = cBloodRitual ? pGiver : pAsker;
            PairedAnimation::Start(pActor->formID, pTarget->formID, length);
            m_pairedGiver = cBloodRitual ? aAskerId : aGiverId;
            m_pairedAsker = cBloodRitual ? aGiverId : aAskerId;
            m_pairedStart = cNow;
            m_pairedLength = length;
            m_pairedNeedsPairEnd = cGiverIsLord;
            m_pairedAskerPosition = AlignForPairedIdle(pActor, pTarget, distance);
            const bool cPlayed = PlayPairedIdle(pActor, pIdle, pTarget);
            spdlog::debug("[PairedAnimation]: start idle {:X} on {:X} with {:X}: {}", pIdle->formID, pActor->formID, pTarget->formID, cPlayed);
            if (cPlayed)
            {
                // Then the receiver drinks, as the player does from the basin in the Companions' ritual.
                if (cBloodRitual)
                    m_pendingIdles.push_back({aAskerId, kDrinkIdle, cNow + kWristCutLength + 300ms, false}); // after PairEnd frees them
                return;
            }
            PairedAnimation::Start(0, 0, {});
            m_pairedGiver = m_pairedAsker = 0;
        }
    }

    if (aGift == BloodGift::WerewolfBlood)
    {
        if (cGiverIsBeast)
        {
            m_pendingIdles.push_back({aGiverId, kWerewolfHowlIdle, cNow, false});
            m_pendingIdles.push_back({aGiverId, kWerewolfHowlEnd, cNow + kReactionDelay, false});
        }
        else
        {
            m_pendingIdles.push_back({aGiverId, kGiveIdle, cNow, false});
            if (aGiverId == m_transport.GetLocalPlayerId())
                Hud("Take your beast form first for the full blood ritual.");
        }
        m_pendingIdles.push_back({aAskerId, kDrinkIdle, cNow + kReactionDelay, false});
    }
    else
    {
        // A transformed Vampire Lord only has killmove feeds, which can kill the target: only the bitten one reacts.
        if (!cGiverIsBeast)
            m_pendingIdles.push_back({aGiverId, kBiteIdle, cNow, true});
        m_pendingIdles.push_back({aAskerId, kBittenIdle, cNow + kReactionDelay, true});
    }

    PlayPendingIdles();
}

void BloodlineService::UpdatePairedIdle() noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    Actor* pGiver = ActorOf(m_pairedGiver);
    Actor* pAsker = ActorOf(m_pairedAsker);

    // Not every idle puts the receiver's copy into the synced state (the wrist cut doesn't), and while the idle runs
    // the copy isn't held back by its owner's stream: without this, whatever it was doing (walking) carries it away.
    if (pAsker && pAsker->GetExtension()->IsRemote() && PairedAnimation::IsPlaying(pAsker->formID))
    {
        const float cDx = pAsker->position.x - m_pairedAskerPosition.x;
        const float cDy = pAsker->position.y - m_pairedAskerPosition.y;
        if (cDx * cDx + cDy * cDy > 5.f * 5.f)
        {
            NiPoint3 position = m_pairedAskerPosition;
            position.z = pAsker->position.z;
            pAsker->ForcePosition(position);
        }
    }

    if (cNow < m_nextPairedCheck)
        return;
    m_nextPairedCheck = cNow + 200ms;

    // The graph keeps bIsSynced set while the two are in the paired animation. Once both are out of it, or the clip's
    // length has passed (PairedAnimation::IsPlaying turns false), the remote copies go back to following their owners.
    bool giverSynced = false;
    bool askerSynced = false;
    if (pGiver && pAsker)
    {
        BSFixedString variable("bIsSynced");
        giverSynced = pGiver->GetAnimationVariableBool(&variable);
        askerSynced = pAsker->GetAnimationVariableBool(&variable);
        variable.Release();
    }

    const bool cTimedOut = !pGiver || !PairedAnimation::IsPlaying(pGiver->formID);
    if (!cTimedOut && (cNow < m_pairedStart + kPairedIdleStartup || giverSynced || askerSynced))
        return;

    // Whoever the clip left in the paired state goes back to normal, the way DLC1VampireTurnScript ends Harkon's bite.
    TESIdleForm* pPairEnd = Cast<TESIdleForm>(DawnguardForm(kPairEndIdle));
    if (pPairEnd && pGiver && giverSynced)
        PlayIdle(pGiver, pPairEnd);
    if (pPairEnd && pAsker && (askerSynced || m_pairedNeedsPairEnd))
        PlayIdle(pAsker, pPairEnd);

    float distance = -1.f;
    if (pGiver && pAsker)
    {
        const float cDx = pGiver->position.x - pAsker->position.x;
        const float cDy = pGiver->position.y - pAsker->position.y;
        distance = std::sqrt(cDx * cDx + cDy * cDy);
    }
    spdlog::debug("[PairedAnimation]: end after {} ms ({}, still synced: giver {}, asker {}, {:.0f} units apart)",
                 std::chrono::duration_cast<std::chrono::milliseconds>(cNow - m_pairedStart).count(), cTimedOut ? "clip length" : "bIsSynced cleared",
                 giverSynced, askerSynced, distance);
    PairedAnimation::Start(0, 0, {});
    m_pairedGiver = m_pairedAsker = 0;
    m_pairedNeedsPairEnd = false;
}

void BloodlineService::PlayPendingIdles() noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    for (auto itor = m_pendingIdles.begin(); itor != m_pendingIdles.end();)
    {
        if (itor->Due > cNow)
        {
            ++itor;
            continue;
        }

        const PendingIdle cIdle = *itor;
        itor = m_pendingIdles.erase(itor);

        Actor* pActor = ActorOf(cIdle.PlayerId);
        TESIdleForm* pIdle = Cast<TESIdleForm>(TESForm::GetById(cIdle.IdleId));
        if (!pActor || !pIdle)
            continue;

        const bool cPlayed = PlayIdle(pActor, pIdle);
        spdlog::debug("[BloodlineService]: idle {:X} on {:X} (player {}): {}", cIdle.IdleId, pActor->formID, cIdle.PlayerId, cPlayed);

        // These idles loop until something else plays: back to the default state after a while, so nobody stays in them.
        if (cPlayed && cIdle.EndAfter)
        {
            m_pendingIdles.push_back({cIdle.PlayerId, kDefaultStateIdle, cNow + kLoopingIdleLength, false});
            itor = m_pendingIdles.begin();
        }
    }
}

Actor* BloodlineService::ActorOf(uint32_t aPlayerId) const noexcept
{
    if (aPlayerId == m_transport.GetLocalPlayerId())
        return PlayerCharacter::Get();

    auto view = m_world.view<FormIdComponent, PlayerComponent>();
    for (auto entity : view)
    {
        if (view.get<PlayerComponent>(entity).Id == aPlayerId)
            return Cast<Actor>(TESForm::GetById(view.get<FormIdComponent>(entity).Id));
    }
    return nullptr;
}

Actor* BloodlineService::NearbyCopyOf(uint32_t aPlayerId) const noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer)
        return nullptr;

    auto view = m_world.view<FormIdComponent, PlayerComponent>();
    for (auto entity : view)
    {
        if (view.get<PlayerComponent>(entity).Id != aPlayerId)
            continue;
        auto* pActor = Cast<Actor>(TESForm::GetById(view.get<FormIdComponent>(entity).Id));
        if (!pActor || pActor == pPlayer || pActor->GetParentCellEx() != pPlayer->GetParentCellEx())
            return nullptr;
        const float cDx = pActor->position.x - pPlayer->position.x;
        const float cDy = pActor->position.y - pPlayer->position.y;
        const float cDz = pActor->position.z - pPlayer->position.z;
        return cDx * cDx + cDy * cDy + cDz * cDz <= kReach * kReach ? pActor : nullptr;
    }
    return nullptr;
}

String BloodlineService::NameOf(uint32_t aPlayerId) const noexcept
{
    const auto& players = m_world.GetPartyService().GetPlayers();
    if (auto itor = players.find(aPlayerId); itor != players.end())
        return itor->second;
    return "Another player";
}
