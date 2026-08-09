// ─────────────────────────────────────────────────────────────────────────────
// nvtx_ranges.cpp - Chapter 14: NVTX ranges - named spans on the profiler
// timeline. Requires the NVTX headers from the CUDA toolkit.
//
// Build: nvcc -std=c++20 nvtx_ranges.cpp -o nvtx_ranges
// Profile: nsys profile ./nvtx_ranges   ->  the ranges appear by name
// ─────────────────────────────────────────────────────────────────────────────
#include <nvtx3/nvToolsExt.h>   // header-only NVTX C++ API (nvtx3)

// RAII range: the annotation lives exactly as long as the scope - the
// same RAII discipline as Chapter 3, applied to profiling.
class NvtxRange
{
public:
    explicit NvtxRange(const char* name)
    {
        nvtx3::scoped_range range(name);   // marks the current thread
        (void)range;
    }
};

void pipeline_stage_decode()  { NvtxRange r("decode");  /* ... */ }
void pipeline_stage_match()   { NvtxRange r("match");   /* ... */ }
void pipeline_stage_publish() { NvtxRange r("publish"); /* ... */ }

int main()
{
    pipeline_stage_decode();
    pipeline_stage_match();
    pipeline_stage_publish();
    return 0;
}
