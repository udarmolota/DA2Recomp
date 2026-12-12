#pragma once
// Force-included into the recompiled code (see CMakeLists.txt). XenonRecomp emits
// PPC_MM_STORE_U32 for stores preceded by eieio; the ones that hit the GPU register
// window (0x7FC80000) are forwarded to the runtime's fake command processor.
#include <cstdint>

void Da2GpuRegisterWrite(uint32_t address, uint32_t value);
// (SoD) The APU's XMA registers (0x7FEA0000), which State of Decay's XMA library writes.
void Da2ApuRegisterWrite(uint32_t address, uint32_t value);

#define PPC_MM_STORE_U32(x, y)                                    \
    do                                                            \
    {                                                             \
        const uint32_t da2MmAddress_ = (x);                       \
        const uint32_t da2MmValue_ = (y);                         \
        PPC_STORE_U32(da2MmAddress_, da2MmValue_);                \
        if ((da2MmAddress_ & 0xFFFF0000u) == 0x7FC80000u)         \
            Da2GpuRegisterWrite(da2MmAddress_, da2MmValue_);      \
        else if ((da2MmAddress_ & 0xFFFF0000u) == 0x7FEA0000u)    \
            Da2ApuRegisterWrite(da2MmAddress_, da2MmValue_);      \
    } while (0)
