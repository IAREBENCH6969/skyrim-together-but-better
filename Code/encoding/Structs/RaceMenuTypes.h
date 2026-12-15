#pragma once

#include <TiltedCore/Buffer.hpp>
#include <TiltedCore/Stl.hpp>

using TiltedPhoques::String;

// RaceMenu co-op: other players see your RaceMenu character (extra face sliders, sculpting, overlays and tattoos,
// body morphs, bone scales). The look travels as RaceMenu's own preset file (.jslot JSON), zlib-compressed and
// cut into parts small enough for one network message.

enum class RaceMenuKind : uint8_t
{
    Hello, // client: send me the looks you know
    Look,  // a part of a player's look (client: mine; server: PlayerId's)
    Count
};

struct RaceMenuPayload
{
    // Parts are cut this small so a part always fits in one message.
    static constexpr size_t kPartSize = 48 * 1024;
    // A preset is JSON text: even with heavy sculpting it stays well under this.
    static constexpr uint32_t kMaxRawSize = 16u * 1024 * 1024;
    static constexpr uint16_t kMaxParts = 128;

    bool operator==(const RaceMenuPayload& acRhs) const noexcept = default;

    void Serialize(TiltedPhoques::Buffer::Writer& aWriter) const noexcept;
    void Deserialize(TiltedPhoques::Buffer::Reader& aReader) noexcept;

    RaceMenuKind Kind{RaceMenuKind::Hello};
    uint32_t PlayerId{}; // server: whose look this is
    uint32_t Version{};  // hash of the look, the same in all its parts
    uint32_t RawSize{};  // size of the preset before compression
    uint16_t Part{};
    uint16_t Parts{};
    String Data{};       // this part of the compressed preset
};
