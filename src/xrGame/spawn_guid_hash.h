#pragma once

#include <cstdint>

namespace spawn_overlays
{
// Feed identical pack fields to each historical checksum contract. Keep the
// loaded contract when it matches, so resaving does not strand an older engine.
class SpawnGuidHash
{
public:
    using Checksum = std::uint32_t (*)(const void*, std::uint32_t, std::uint32_t);

    SpawnGuidHash(const std::uint64_t* base, Checksum checksum)
        : m_checksum(checksum), m_guid{base[0], base[1]} {}

    void begin_pack(const void* name, std::uint32_t size, const void* guid, std::uint32_t guid_size)
    {
        m_name = m_checksum(name, size, 0);
        m_pack = m_checksum(guid, guid_size, m_name);
    }

    void append(const void* data, std::uint32_t size)
    {
        m_pack = m_checksum(data, size, m_pack);
    }

    void end_pack(const void* guid, std::uint32_t size)
    {
        m_guid[0] ^= (std::uint64_t(m_name) << 32) | m_pack;
        m_guid[1] ^= (std::uint64_t(m_pack) << 32) | m_checksum(guid, size, ~m_name);
    }

    // Call on the Windows contract, passing the old software contract as other.
    const std::uint64_t* select(const SpawnGuidHash& other, const std::uint64_t* saved) const
    {
        return saved && saved[0] == other.m_guid[0] && saved[1] == other.m_guid[1]
            ? other.m_guid : m_guid;
    }

private:
    Checksum m_checksum;
    std::uint64_t m_guid[2];
    std::uint32_t m_name = 0;
    std::uint32_t m_pack = 0;
};
}
