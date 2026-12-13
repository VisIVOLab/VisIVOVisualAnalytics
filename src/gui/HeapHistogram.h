#ifndef HeapHistogram_h
#define HeapHistogram_h

// What kinds of blocks the heap holds, to tell a leak by the size of its blocks: the same
// size class growing by thousands of blocks per cycle names the object (a 48-byte block per
// source is a list node; a 1 MB one is an array). Debug aid for VISIVO_CATALOGUE_DEBUG=2;
// macOS only, an empty answer elsewhere. Takes no allocation while it walks the zones, so
// the walk does not change what it counts.

#include <array>
#include <cstddef>
#include <cstdint>

namespace visivo {

struct HeapHistogram
{
    static constexpr std::size_t kClass = 16;            ///< bytes per size class
    static constexpr std::size_t kClasses = 65536;       ///< up to 1 MiB; larger blocks pool in the last
    std::array<std::uint32_t, kClasses> blocks{};        ///< blocks in each class
    std::uint64_t largeBytes{ 0 };
    std::uint32_t largeBlocks{ 0 };
};

/// Fills @p out with the blocks in use now. False when this platform cannot list them.
bool takeHeapHistogram(HeapHistogram &out);

}   // namespace visivo

#endif
