#include <TiltedOnlinePCH.h>

#include <Services/RaceMenuService.h>

#include <Services/PapyrusService.h>
#include <Services/TransportService.h>
#include <World.h>

#include <Components.h>
#include <Events/ConnectedEvent.h>
#include <Events/DisconnectedEvent.h>
#include <Events/UpdateEvent.h>
#include <Messages/NotifyRaceMenu.h>
#include <Messages/RaceMenuRequest.h>

#include <Interface/UI.h>
#include <Misc/BSFixedString.h>
#include <PlayerCharacter.h>

#include <zlib.h>

#include <filesystem>
#include <fstream>
#include <iterator>

namespace
{
// RaceMenu writes presets relative to the game folder and reads them relative to Data. Ours go in a subfolder so
// they don't show up in RaceMenu's own preset list.
constexpr char kPresetFolder[] = "Data\\SKSE\\Plugins\\CharGen\\Presets\\STBB_coop";
constexpr char kPresetPrefix[] = "STBB_coop\\";
constexpr char kLocalPreset[] = "local";

// How often our own look is checked for changes. Saving a preset takes a millisecond or two.
constexpr auto kLocalCheckInterval = std::chrono::seconds(10);
// After RaceMenu closes, RaceMenu needs a moment to finish putting the new look on the player.
constexpr auto kAfterMenuDelay = std::chrono::seconds(2);
// How often remote characters are checked for a look to put on.
constexpr auto kApplyInterval = std::chrono::milliseconds(500);
// A remote character's 3D must have been there this long: Skyrim Together still dresses it right after it loads.
constexpr auto kSettleTime = std::chrono::seconds(1);
// The natives are registered while the game starts; past this, RaceMenu isn't there.
constexpr auto kResolveTimeout = std::chrono::seconds(30);
// LoadCharacterPresetEx flags: face is always applied; + overrides (overlays), body morphs, bone scales, skin.
constexpr uint32_t kApplyAll = 1 | 2 | 4 | 8;

struct StaticFunctionTag;
// SKSE natives take (StaticFunctionTag*, arguments...): no VM or stack id, unlike the game's own. RaceMenu takes its
// strings as CommonLibSSE's BSFixedString by value; that type has a copy constructor, so MSVC passes the address of
// a copy instead, and the called function destroys that copy (see NativeString).
using TSaveCharacterPreset = void (*)(StaticFunctionTag*, Actor*, BSFixedString*);
using TLoadCharacterPresetEx = bool (*)(StaticFunctionTag*, Actor*, BSFixedString*, void* /* BGSColorForm* */, uint32_t);

// A by-value string argument for a native. The native destroys it (giving back its string cache reference), so it
// is never destroyed here. Our BSFixedString has the same layout: one pointer into the game's string cache.
class NativeString
{
public:
    explicit NativeString(const char* acpText) noexcept { new (m_storage) BSFixedString(acpText); }
    NativeString(const NativeString&) = delete;
    NativeString& operator=(const NativeString&) = delete;

    BSFixedString* Get() noexcept { return reinterpret_cast<BSFixedString*>(m_storage); }

private:
    alignas(BSFixedString) std::byte m_storage[sizeof(BSFixedString)];
};

uint32_t Fnv1a(const std::string& acData) noexcept
{
    uint32_t hash = 2166136261u;
    for (unsigned char c : acData)
    {
        hash ^= c;
        hash *= 16777619u;
    }
    // 0 means "nothing sent yet".
    return hash ? hash : 1;
}

std::filesystem::path PresetFile(const char* acpName) noexcept
{
    return std::filesystem::path(kPresetFolder) / (std::string(acpName) + ".jslot");
}

std::string RemoteName(uint32_t aPlayerId) noexcept
{
    return "player_" + std::to_string(aPlayerId);
}

bool InLoadingScreen() noexcept
{
    UI* pUI = UI::Get();
    return !pUI || pUI->GetMenuOpen(BSFixedString("Loading Menu"));
}
} // namespace

RaceMenuService::RaceMenuService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept
    : m_world(aWorld)
    , m_transport(aTransport)
{
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&RaceMenuService::OnUpdate>(this);
    m_connectedConnection = aDispatcher.sink<ConnectedEvent>().connect<&RaceMenuService::OnConnected>(this);
    m_disconnectedConnection = aDispatcher.sink<DisconnectedEvent>().connect<&RaceMenuService::OnDisconnected>(this);
    m_notifyConnection = aDispatcher.sink<NotifyRaceMenu>().connect<&RaceMenuService::OnNotify>(this);
}

bool RaceMenuService::Resolve() noexcept
{
    if (m_pSavePreset && m_pLoadPreset)
        return true;
    if (m_missing)
        return false;

    const auto& papyrus = m_world.ctx().at<PapyrusService>();
    m_pSavePreset = papyrus.Get("CharGen", "SaveCharacterPreset");
    m_pLoadPreset = papyrus.Get("CharGen", "LoadCharacterPresetEx");
    if (m_pSavePreset && m_pLoadPreset)
    {
        spdlog::info("[RaceMenuService]: RaceMenu found, RaceMenu characters are shared");
        return true;
    }

    const auto cNow = std::chrono::steady_clock::now();
    if (m_resolveDeadline == std::chrono::steady_clock::time_point{})
        m_resolveDeadline = cNow + kResolveTimeout;
    else if (cNow > m_resolveDeadline)
    {
        m_missing = true;
        spdlog::info("[RaceMenuService]: RaceMenu isn't installed (no CharGen.SaveCharacterPreset), RaceMenu characters aren't shared");
    }
    return false;
}

void RaceMenuService::OnUpdate(const UpdateEvent&) noexcept
{
    if (!m_transport.IsOnline())
        return;
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || !pPlayer->parentCell || InLoadingScreen() || !Resolve())
        return;

    if (!m_helloSent)
    {
        RaceMenuRequest hello;
        hello.Payload.Kind = RaceMenuKind::Hello;
        m_helloSent = m_transport.Send(hello);
        if (!m_helloSent)
            return;
    }

    const auto cNow = std::chrono::steady_clock::now();

    // While RaceMenu is open the look is half done: send it once the menu closes.
    const bool cMenuOpen = UI::Get()->GetMenuOpen(BSFixedString("RaceSex Menu"));
    if (m_raceMenuOpen && !cMenuOpen)
        m_nextLocalCheck = cNow + kAfterMenuDelay;
    m_raceMenuOpen = cMenuOpen;

    if (!cMenuOpen && cNow >= m_nextLocalCheck)
    {
        m_nextLocalCheck = cNow + kLocalCheckInterval;
        SendLocalLook();
    }

    if (cNow >= m_nextApply)
    {
        m_nextApply = cNow + kApplyInterval;
        ApplyRemoteLooks();
    }
}

void RaceMenuService::OnConnected(const ConnectedEvent&) noexcept
{
    m_helloSent = false;
    m_sentVersion = 0;
    m_nextLocalCheck = {};
    m_remote.clear();
}

void RaceMenuService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    m_helloSent = false;
    m_sentVersion = 0;
    ForgetRemoteLooks();
}

void RaceMenuService::SendLocalLook() noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer)
        return;

    std::error_code error;
    std::filesystem::create_directories(kPresetFolder, error);

    const std::string cName = std::string(kPresetPrefix) + kLocalPreset;
    NativeString name(cName.c_str());
    reinterpret_cast<TSaveCharacterPreset>(const_cast<void*>(m_pSavePreset))(nullptr, pPlayer, name.Get());

    std::ifstream file(PresetFile(kLocalPreset), std::ios::binary);
    if (!file)
    {
        spdlog::warn("[RaceMenuService]: RaceMenu didn't write our preset to {}", PresetFile(kLocalPreset).string());
        return;
    }
    const std::string cJson((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    if (cJson.empty() || cJson.size() > RaceMenuPayload::kMaxRawSize)
        return;

    const uint32_t cVersion = Fnv1a(cJson);
    if (cVersion == m_sentVersion)
        return;

    uLongf compressedSize = compressBound(static_cast<uLong>(cJson.size()));
    Vector<uint8_t> compressed(compressedSize);
    if (compress2(compressed.data(), &compressedSize, reinterpret_cast<const Bytef*>(cJson.data()), static_cast<uLong>(cJson.size()), Z_BEST_COMPRESSION) != Z_OK)
    {
        spdlog::error("[RaceMenuService]: couldn't compress our preset");
        return;
    }

    const size_t cParts = (compressedSize + RaceMenuPayload::kPartSize - 1) / RaceMenuPayload::kPartSize;
    if (cParts == 0 || cParts > RaceMenuPayload::kMaxParts)
    {
        spdlog::warn("[RaceMenuService]: our preset is too big to share ({} KB compressed)", compressedSize / 1024);
        m_sentVersion = cVersion;
        return;
    }

    RaceMenuRequest request;
    request.Payload.Kind = RaceMenuKind::Look;
    request.Payload.Version = cVersion;
    request.Payload.RawSize = static_cast<uint32_t>(cJson.size());
    request.Payload.Parts = static_cast<uint16_t>(cParts);
    for (size_t part = 0; part < cParts; ++part)
    {
        const size_t cOffset = part * RaceMenuPayload::kPartSize;
        const size_t cLength = std::min<size_t>(RaceMenuPayload::kPartSize, compressedSize - cOffset);
        request.Payload.Part = static_cast<uint16_t>(part);
        request.Payload.Data.assign(reinterpret_cast<const char*>(compressed.data() + cOffset), cLength);
        if (!m_transport.Send(request))
            return; // tried again at the next check
    }

    m_sentVersion = cVersion;
    spdlog::info("[RaceMenuService]: sent our RaceMenu look ({} KB, {} KB compressed, {} part(s))", cJson.size() / 1024, compressedSize / 1024, cParts);
}

void RaceMenuService::OnNotify(const NotifyRaceMenu& acMessage) noexcept
{
    const RaceMenuPayload& cPayload = acMessage.Payload;
    if (cPayload.Kind != RaceMenuKind::Look || cPayload.PlayerId == m_transport.GetLocalPlayerId())
        return;

    RemoteLook& look = m_remote[cPayload.PlayerId];
    if (look.Version != cPayload.Version || look.RawSize != cPayload.RawSize || look.Parts.size() != cPayload.Parts)
    {
        look.Version = cPayload.Version;
        look.RawSize = cPayload.RawSize;
        look.Parts.assign(cPayload.Parts, String{});
        look.Received = 0;
    }
    String& part = look.Parts[cPayload.Part];
    if (part.empty() && !cPayload.Data.empty())
    {
        part = cPayload.Data;
        ++look.Received;
    }
    if (look.Received < look.Parts.size())
        return;

    String compressed;
    for (const auto& cPart : look.Parts)
        compressed += cPart;
    look.Parts.clear();
    look.Received = 0;

    String json(look.RawSize, '\0');
    uLongf rawSize = look.RawSize;
    if (uncompress(reinterpret_cast<Bytef*>(json.data()), &rawSize, reinterpret_cast<const Bytef*>(compressed.data()), static_cast<uLong>(compressed.size())) != Z_OK || rawSize != look.RawSize)
    {
        spdlog::error("[RaceMenuService]: player {}'s RaceMenu look is broken, ignored", cPayload.PlayerId);
        look.Version = 0;
        return;
    }

    look.Json = std::move(json);
    look.ReadyVersion = look.Version;
    look.Version = 0;
    spdlog::info("[RaceMenuService]: got player {}'s RaceMenu look ({} KB)", cPayload.PlayerId, look.Json.size() / 1024);
    m_nextApply = {};
}

Actor* RaceMenuService::RemoteActorOf(uint32_t aPlayerId) const noexcept
{
    auto view = m_world.view<FormIdComponent, PlayerComponent>(entt::exclude<WaitingFor3D>);
    for (auto entity : view)
    {
        if (view.get<PlayerComponent>(entity).Id == aPlayerId)
            return Cast<Actor>(TESForm::GetById(view.get<FormIdComponent>(entity).Id));
    }
    return nullptr;
}

void RaceMenuService::ApplyRemoteLooks() noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    for (auto it = m_remote.begin(); it != m_remote.end(); ++it)
    {
        const uint32_t playerId = it->first;
        RemoteLook& look = it.value(); // hopscotch_map: it->second is const
        if (look.Json.empty())
            continue;

        Actor* pActor = RemoteActorOf(playerId);
        if (!pActor || pActor == PlayerCharacter::Get() || pActor->IsDeleted() || !pActor->GetNiNode() || !pActor->baseForm)
        {
            look.SeenFormId = 0;
            continue;
        }

        if (look.AppliedVersion == look.ReadyVersion && look.AppliedFormId == pActor->formID && look.AppliedNpc == pActor->baseForm)
            continue;

        if (look.SeenFormId != pActor->formID)
        {
            look.SeenFormId = pActor->formID;
            look.SeenSince = cNow;
        }
        if (cNow - look.SeenSince < kSettleTime)
            continue;

        const std::string cName = RemoteName(playerId);
        std::error_code error;
        std::filesystem::create_directories(kPresetFolder, error);
        {
            std::ofstream file(PresetFile(cName.c_str()), std::ios::binary | std::ios::trunc);
            file.write(look.Json.data(), static_cast<std::streamsize>(look.Json.size()));
            if (!file)
            {
                spdlog::error("[RaceMenuService]: couldn't write {}", PresetFile(cName.c_str()).string());
                continue;
            }
        }

        const std::string cPreset = std::string(kPresetPrefix) + cName;
        NativeString preset(cPreset.c_str());
        const bool cLoaded = reinterpret_cast<TLoadCharacterPresetEx>(const_cast<void*>(m_pLoadPreset))(nullptr, pActor, preset.Get(), nullptr, kApplyAll);

        // Put on or not, don't retry this one every half second; a new look or a new character tries again.
        look.AppliedVersion = look.ReadyVersion;
        look.AppliedFormId = pActor->formID;
        look.AppliedNpc = pActor->baseForm;
        spdlog::info("[RaceMenuService]: {} player {}'s RaceMenu look on {:X}", cLoaded ? "put" : "couldn't put", playerId, pActor->formID);
    }
}

void RaceMenuService::ForgetRemoteLooks() noexcept
{
    for (const auto& [playerId, look] : m_remote)
    {
        std::error_code error;
        std::filesystem::remove(PresetFile(RemoteName(playerId).c_str()), error);
    }
    m_remote.clear();
}
