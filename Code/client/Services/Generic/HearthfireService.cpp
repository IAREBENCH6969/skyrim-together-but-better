#include <TiltedOnlinePCH.h>

#include <Services/HearthfireService.h>
#include <Services/HearthfireData.h>

#include <Services/TransportService.h>
#include <World.h>

#include <Events/ConnectedEvent.h>
#include <Events/DisconnectedEvent.h>
#include <Events/UpdateEvent.h>
#include <Messages/HearthfireRequest.h>
#include <Messages/NotifyHearthfire.h>

#include <Forms/TESObjectCELL.h>
#include <Games/TES.h>
#include <PlayerCharacter.h>
#include <TESObjectREFR.h>

#include <Utils.h>

#include <algorithm>
#include <span>

namespace
{
// HearthFires.esm base ids of what tells us a house and where it is.
struct HouseInfo
{
    const char* Name;
    std::span<const uint32_t> Refs;
    uint32_t SiteMarker; // on once the land is bought (BYOHHouseNSiteMarker)
    uint32_t Deed;       // BOOK BYOHHouseNDeed
    uint32_t Interiors[2];
};

const HouseInfo kHouses[HearthfireService::kHouseCount] = {
    {"Lakeview Manor", HearthfireData::kLakeviewRefs, 0x0307B, 0x1579F, {0x02FEC, 0x04849}},
    {"Windstad Manor", HearthfireData::kWindstadRefs, 0x0A50E, 0x157A0, {0x11CB3, 0x15154}},
    {"Heljarchen Hall", HearthfireData::kHeljarchenRefs, 0x0C3C6, 0x157A1, {0x16A56, 0x16A55}},
};

// Pieces are checked this often; building is slow, and the game takes a moment to switch a piece.
constexpr auto kScanInterval = std::chrono::seconds(2);
// How long a switch we asked for may take to show in the reference's flags.
constexpr auto kSettleTime = std::chrono::seconds(6);
// A building tool this close to a house's site marker (game units) belongs to that house. The plots are far apart.
constexpr float kPlotRadius = 6000.f;
} // namespace

HearthfireService::HearthfireService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept
    : m_world(aWorld)
    , m_transport(aTransport)
{
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&HearthfireService::OnUpdate>(this);
    m_connectedConnection = aDispatcher.sink<ConnectedEvent>().connect<&HearthfireService::OnConnected>(this);
    m_disconnectedConnection = aDispatcher.sink<DisconnectedEvent>().connect<&HearthfireService::OnDisconnected>(this);
    m_notifyConnection = aDispatcher.sink<NotifyHearthfire>().connect<&HearthfireService::OnNotify>(this);
}

bool HearthfireService::Resolve() noexcept
{
    if (m_pMod)
        return true;
    if (m_missing)
        return false;
    const Mod* pMod = ModManager::Get()->GetByName("HearthFires.esm");
    if (!pMod || !pMod->IsLoaded())
    {
        m_missing = true;
        spdlog::info("[HearthfireService]: HearthFires.esm isn't loaded, houses aren't shared");
        return false;
    }
    m_pMod = pMod;
    return true;
}

void HearthfireService::OnUpdate(const UpdateEvent&) noexcept
{
    if (!m_transport.IsOnline() || !Resolve())
        return;
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || !pPlayer->parentCell)
        return;

    if (!m_helloSent)
    {
        HearthfireRequest hello;
        hello.Payload.Kind = HearthfireKind::Hello;
        m_helloSent = m_transport.Send(hello);
        if (!m_helloSent)
            return;
    }

    const auto cNow = std::chrono::steady_clock::now();
    if (cNow < m_nextScan)
        return;
    m_nextScan = cNow + kScanInterval;

    for (uint8_t index = 0; index < kHouseCount; ++index)
    {
        House& house = m_houses[index];
        const bool cOwned = IsOwned(index);

        if (cOwned)
        {
            // Bought while we showed someone else's house here: theirs goes, the land stays bought.
            if (!house.Changed.empty())
            {
                spdlog::info("[HearthfireService]: {} is ours now, no longer showing {}'s", kHouses[index].Name, house.ShownOwner);
                Restore(index, true);
            }

            Vector<uint32_t> built = ReadBuilt(index);
            if (!house.Owned || !house.Reported || built != house.Sent)
            {
                HearthfireRequest request;
                request.Payload.Kind = HearthfireKind::State;
                request.Payload.House = index;
                request.Payload.Built = built;
                if (m_transport.Send(request))
                {
                    spdlog::info("[HearthfireService]: shared our {} ({} piece(s) built)", kHouses[index].Name, built.size());
                    house.Sent = std::move(built);
                    house.Reported = true;
                }
            }
        }
        else
        {
            if (house.Owned || !house.Reported)
            {
                HearthfireRequest request;
                request.Payload.Kind = HearthfireKind::NotOwned;
                request.Payload.House = index;
                if (m_transport.Send(request))
                {
                    // What the server showed us until now may be our own house: wait for whose it is now.
                    if (house.Owned)
                    {
                        house.HasShown = false;
                        house.Shown.clear();
                    }
                    house.Reported = true;
                    house.Sent.clear();
                }
            }
            if (house.HasShown)
                Show(index);
        }
        house.Owned = cOwned;
    }
}

void HearthfireService::OnConnected(const ConnectedEvent&) noexcept
{
    m_helloSent = false;
    m_nextScan = {};
    for (House& house : m_houses)
        house.Reported = false;
}

void HearthfireService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    RestoreAll();
    m_helloSent = false;
    for (House& house : m_houses)
    {
        house.Reported = false;
        house.HasShown = false;
        house.ShownOwner.clear();
        house.Shown.clear();
    }
}

void HearthfireService::OnNotify(const NotifyHearthfire& acMessage) noexcept
{
    const HearthfirePayload& cPayload = acMessage.Payload;
    if (cPayload.House >= kHouseCount || !Resolve())
        return;
    House& house = m_houses[cPayload.House];
    const char* cpName = kHouses[cPayload.House].Name;

    if (cPayload.Kind == HearthfireKind::State)
    {
        const bool cNewOwner = !house.HasShown || house.ShownOwner != cPayload.Owner;
        house.HasShown = true;
        house.ShownOwner = cPayload.Owner;
        house.Shown.clear();
        house.Shown.insert(cPayload.Built.begin(), cPayload.Built.end());
        spdlog::info("[HearthfireService]: {}'s {} has {} piece(s) built", cPayload.Owner, cpName, cPayload.Built.size());
        if (cNewOwner && !IsOwned(cPayload.House))
            Utils::ShowHudMessage(fmt::format("{} built {}: you can visit it.", cPayload.Owner, cpName).c_str());
        m_nextScan = {};
    }
    else if (cPayload.Kind == HearthfireKind::Clear)
    {
        spdlog::info("[HearthfireService]: nobody shares {} any more", cpName);
        house.HasShown = false;
        house.ShownOwner.clear();
        house.Shown.clear();
        Restore(cPayload.House);
    }
}

bool HearthfireService::IsOwned(uint8_t aHouse) noexcept
{
    const HouseInfo& cInfo = kHouses[aHouse];
    const House& cHouse = m_houses[aHouse];

    const uint32_t cSiteId = m_pMod->GetFormId(cInfo.SiteMarker);
    if (auto itor = cHouse.Changed.find(cSiteId); itor != cHouse.Changed.end())
    {
        // We switched the marker for someone else's house: what counts is how the game had it.
        if (!itor->second)
            return true;
    }
    else if (std::chrono::steady_clock::now() < cHouse.SiteSettles)
    {
        if (!cHouse.SiteWasDisabled)
            return true;
    }
    else if (const auto* pSite = Cast<TESObjectREFR>(TESForm::GetById(cSiteId)); pSite && !pSite->IsDisabled())
        return true;

    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    TESForm* pDeed = TESForm::GetById(m_pMod->GetFormId(cInfo.Deed));
    return pPlayer && pDeed && pPlayer->GetItemCountInInventory(pDeed) > 0;
}

Vector<uint32_t> HearthfireService::ReadBuilt(uint8_t aHouse) const noexcept
{
    Vector<uint32_t> built;
    for (uint32_t id : kHouses[aHouse].Refs)
    {
        const auto* pRef = Cast<TESObjectREFR>(TESForm::GetById(m_pMod->GetFormId(id)));
        if (pRef && !pRef->IsDisabled())
            built.push_back(id);
    }
    return built; // the table is sorted, so this is too
}

void HearthfireService::Show(uint8_t aHouse) noexcept
{
    House& house = m_houses[aHouse];
    uint32_t switched = 0;
    for (uint32_t id : kHouses[aHouse].Refs)
    {
        const uint32_t cFormId = m_pMod->GetFormId(id);
        auto* pRef = Cast<TESObjectREFR>(TESForm::GetById(cFormId));
        if (!pRef)
            continue;
        const bool cWant = house.Shown.contains(id);
        if (cWant == !pRef->IsDisabled())
            continue;
        house.Changed.try_emplace(cFormId, pRef->IsDisabled());
        if (cWant)
            pRef->Enable();
        else
            pRef->Disable();
        ++switched;
    }
    if (switched)
        spdlog::info("[HearthfireService]: showing {}'s {}: switched {} piece(s)", house.ShownOwner, kHouses[aHouse].Name, switched);
}

void HearthfireService::Restore(uint8_t aHouse, bool aKeepSite) noexcept
{
    House& house = m_houses[aHouse];
    if (house.Changed.empty() || !m_pMod)
        return;
    const uint32_t cSiteId = m_pMod->GetFormId(kHouses[aHouse].SiteMarker);
    uint32_t switched = 0;
    for (const auto& [formId, wasDisabled] : house.Changed)
    {
        if (formId == cSiteId)
        {
            if (aKeepSite)
                continue;
            house.SiteWasDisabled = wasDisabled;
            house.SiteSettles = std::chrono::steady_clock::now() + kSettleTime;
        }
        // Always switched, even when the flag already says so: a switch we asked for a moment ago may still be on its
        // way (the game fades pieces in and out), and switching a piece to the state it has does nothing.
        auto* pRef = Cast<TESObjectREFR>(TESForm::GetById(formId));
        if (!pRef)
            continue;
        if (wasDisabled)
            pRef->Disable();
        else
            pRef->Enable();
        ++switched;
    }
    house.Changed.clear();
    spdlog::info("[HearthfireService]: {} is back as this game has it ({} piece(s) put back)", kHouses[aHouse].Name, switched);
}

void HearthfireService::RestoreAll() noexcept
{
    for (uint8_t index = 0; index < kHouseCount; ++index)
        Restore(index);
}

bool HearthfireService::BlockActivation(TESObjectREFR* apRef) noexcept
{
    if (!m_pMod || !apRef || !apRef->baseForm)
        return false;
    const uint32_t cBaseId = apRef->baseForm->formID;
    const bool cIsTool = std::any_of(std::begin(HearthfireData::kBuildingTools), std::end(HearthfireData::kBuildingTools),
                                     [this, cBaseId](uint32_t aId) { return m_pMod->GetFormId(aId) == cBaseId; });
    if (!cIsTool)
        return false;

    const uint32_t cCellId = apRef->parentCell ? apRef->parentCell->formID : 0;
    for (uint8_t index = 0; index < kHouseCount; ++index)
    {
        const House& cHouse = m_houses[index];
        const HouseInfo& cInfo = kHouses[index];
        if (cHouse.Owned || cHouse.Changed.empty())
            continue;

        bool inHouse = cCellId && (cCellId == m_pMod->GetFormId(cInfo.Interiors[0]) || cCellId == m_pMod->GetFormId(cInfo.Interiors[1]));
        if (!inHouse)
        {
            const auto* pSite = Cast<TESObjectREFR>(TESForm::GetById(m_pMod->GetFormId(cInfo.SiteMarker)));
            if (pSite)
            {
                const float cDx = pSite->position.x - apRef->position.x;
                const float cDy = pSite->position.y - apRef->position.y;
                inHouse = cDx * cDx + cDy * cDy < kPlotRadius * kPlotRadius;
            }
        }
        if (inHouse)
        {
            Utils::ShowHudMessage(fmt::format("This is {}'s {}: only they can build here.", cHouse.ShownOwner, cInfo.Name).c_str());
            return true;
        }
    }
    return false;
}
