#include "version.h"

// Only this file sees DA2_VERSION (and it skips the precompiled header), so a new
// version rebuilds nothing else.
#ifndef DA2_VERSION
#define DA2_VERSION "dev"
#endif

namespace da2
{
    const char* Version()
    {
        return DA2_VERSION;
    }
}
