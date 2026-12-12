# (SoD) State of Decay's generated game code (ppc/, XenonRecomp output) for ARM64 Android, as
# a static library for the runtime. DA2RecompLib's flags in GCC style (clang-cl's
# /fp:strict -> -ffp-model=strict, /FI mmio_hook.h -> -include), as the ARM64 instruction tests
# (tests/insn) build it. Replaces DAO's android/ppc-probe (its harness isn't needed here).
cmake_minimum_required(VERSION 3.22)

if (NOT EXISTS ${DA2_PPC_DIR}/ppc_func_mapping.cpp)
    message(FATAL_ERROR "No generated code in ${DA2_PPC_DIR} (PHASE1_RESULT.md: How to regenerate).")
endif()

set(DA2_PPC_FLAGS -fno-strict-aliasing -ffp-model=strict -ffp-contract=off
    -include ${RECOMP}/DA2RecompLib/mmio_hook.h
    -Wno-unused-label -Wno-unused-variable -Wno-unused-but-set-variable)

file(GLOB DA2_PPC_SOURCES CONFIGURE_DEPENDS
    ${DA2_PPC_DIR}/ppc_recomp.*.cpp
    ${DA2_PPC_DIR}/ppc_func_mapping.cpp)
list(LENGTH DA2_PPC_SOURCES _n)
message(STATUS "Generated units: ${_n}")

add_library(daoppc STATIC ${DA2_PPC_SOURCES})
target_include_directories(daoppc PRIVATE ${DA2_PPC_DIR} ${XENON_TP}/simde)
target_compile_options(daoppc PRIVATE ${DA2_PPC_FLAGS})
target_precompile_headers(daoppc PRIVATE ${DA2_PPC_DIR}/ppc_recomp_shared.h)
