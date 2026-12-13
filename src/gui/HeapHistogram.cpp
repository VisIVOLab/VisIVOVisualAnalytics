#include "HeapHistogram.h"

#ifdef __APPLE__
#include <malloc/malloc.h>
#include <mach/mach.h>

namespace {
kern_return_t readInProcess(task_t, vm_address_t address, vm_size_t, void **local)
{
    *local = reinterpret_cast<void *>(address);
    return KERN_SUCCESS;
}

void record(task_t, void *context, unsigned, vm_range_t *ranges, unsigned count)
{
    auto *out = static_cast<visivo::HeapHistogram *>(context);
    for (unsigned i = 0; i < count; ++i) {
        const std::size_t size = ranges[i].size;
        const std::size_t cls = (size + visivo::HeapHistogram::kClass - 1) / visivo::HeapHistogram::kClass;
        if (cls < visivo::HeapHistogram::kClasses) {
            out->blocks[cls] += 1;
        } else {
            out->largeBlocks += 1;
            out->largeBytes += size;
        }
    }
}
}   // namespace

namespace visivo {

bool takeHeapHistogram(HeapHistogram &out)
{
    out = HeapHistogram{};
    vm_address_t *zones = nullptr;
    unsigned count = 0;
    if (malloc_get_all_zones(mach_task_self(), readInProcess, &zones, &count) != KERN_SUCCESS)
        return false;
    for (unsigned i = 0; i < count; ++i) {
        auto *zone = reinterpret_cast<malloc_zone_t *>(zones[i]);
        if (zone && zone->introspect && zone->introspect->enumerator)
            zone->introspect->enumerator(mach_task_self(), &out, MALLOC_PTR_IN_USE_RANGE_TYPE,
                                         zones[i], readInProcess, record);
    }
    return true;
}

}   // namespace visivo
#else
namespace visivo {
bool takeHeapHistogram(HeapHistogram &out)
{
    out = HeapHistogram{};
    return false;
}
}   // namespace visivo
#endif
