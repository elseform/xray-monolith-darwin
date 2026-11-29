#pragma once

#include "../../../xrCore/rt_lzo1x.h"
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

// Read-only preview of the current ALife save format. No engine globals, entity
// creation, script execution or filesystem writes. Malformed/other versions fail
// closed so a damaged save cannot take down the launcher.
namespace xr_save {
struct Metadata { std::string character, location; };
class Reader {
    const uint8_t* bytes_;
    size_t size_, offset_ = 0;
public:
    Reader(const uint8_t* bytes, size_t size) : bytes_(bytes), size_(size) {}
    size_t remaining() const { return size_ - offset_; }
    void skip(size_t count) {
        if (count > remaining()) throw std::out_of_range("save preview");
        offset_ += count;
    }
    template<typename T> T number() {
        T result; if (sizeof(T) > remaining()) throw std::out_of_range("save preview");
        std::memcpy(&result, bytes_ + offset_, sizeof(T)); offset_ += sizeof(T); return result;
    }
    std::string text() {
        const void* end = std::memchr(bytes_ + offset_, 0, remaining());
        if (!end) throw std::out_of_range("save preview string");
        size_t count = static_cast<const uint8_t*>(end) - (bytes_ + offset_);
        std::string result(reinterpret_cast<const char*>(bytes_ + offset_), count);
        skip(count + 1); return result;
    }
    Reader take(size_t count) {
        if (count > remaining()) throw std::out_of_range("save preview slice");
        Reader result(bytes_ + offset_, count); skip(count); return result;
    }
    Reader chunk(uint32_t wanted) const {
        Reader scan = *this;
        while (scan.remaining()) {
            uint32_t id = scan.number<uint32_t>(), size = scan.number<uint32_t>();
            Reader data = scan.take(size);
            if (id == wanted) return data;
        }
        throw std::out_of_range("missing save preview chunk");
    }
};
inline Metadata parse(const uint8_t* bytes, size_t size) {
    try {
        Reader header(bytes, size);
        if (header.number<uint32_t>() != 0xffffffff || header.number<uint32_t>() != 6) return {};
        uint32_t unpacked = header.number<uint32_t>();
        constexpr size_t limit = 128 * 1024 * 1024;
        if (!unpacked || unpacked > limit || size > limit) return {};
        std::vector<uint8_t> payload(unpacked);
        lzo_uint length = unpacked;
        if (lzo1x_decompress_safe(const_cast<lzo_bytep>(bytes + 12), size - 12,
                payload.data(), &length, nullptr) != LZO_E_OK || length != unpacked) return {};
        Reader save(payload.data(), payload.size());
        Metadata result;
        // CALifeSpawnRegistry's chunk 0 stores spawn name, GUID and (for level
        // packs) the current level ID/name, as read by CSavedGameWrapper.
        Reader spawn = save.chunk(1).chunk(0);
        spawn.text(); spawn.skip(16);
        if (spawn.remaining()) { spawn.skip(1); result.location = spawn.text(); }
        Reader objects = save.chunk(2);
        if (!objects.number<uint32_t>()) return result;
        Reader actor = objects.take(objects.number<uint16_t>());
        // CSE_Abstract::Spawn_Read, modern object format (128).
        if (actor.number<uint16_t>() != 1 || actor.text() != "actor") return result;
        actor.text(); actor.skip(2 + 24 + 2);
        if (actor.number<uint16_t>() != 0) return result;
        actor.skip(4);
        if (!(actor.number<uint16_t>() & (1 << 5)) || actor.number<uint16_t>() != 128) return result;
        actor.skip(4); // game type, script version
        actor.skip(actor.number<uint16_t>()); // client data
        actor.skip(2); // spawn ID
        uint16_t stateSize = actor.number<uint16_t>();
        if (stateSize < 2) return result;
        Reader state = actor.take(stateSize - 2);
        // CSE_ALifeObject -> DynamicObjectVisual -> CreatureAbstract -> TraderAbstract.
        state.skip(18); state.text(); state.skip(8); // graph/distance/control/node/flags, ini, story IDs
        state.text(); state.skip(1 + 3 + 4); // visual, flags, team/squad/group, health
        for (int i = 0; i < 2; ++i) { // vectors of restriction IDs
            uint32_t count = state.number<uint32_t>();
            if (count > state.remaining() / 2) return result;
            state.skip(size_t(count) * 2);
        }
        state.skip(2 + 8 + 4); // killer, death time, money
        state.text(); state.skip(4); state.text(); state.skip(12); // specific character, flags, profile, community/rank/reputation
        result.character = state.text();
        return result;
    } catch (const std::exception&) { return {}; }
}
}
