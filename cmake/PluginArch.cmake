# Target CPU level shared by the plugins.
#
#   FOOYIN_PLUGINS_MARCH  x86-64 level passed to -march (default x86-64-v3:
#                         AVX2, FMA, BMI2; Intel Haswell / AMD Excavator and
#                         newer). Empty builds for any x86-64 CPU.
#
# -ffp-contract=off keeps the compiler from fusing a*b+c into FMA
# instructions, which -march=x86-64-v3 would otherwise allow everywhere:
# fused results round differently, and fakebitrate's lossprint port must
# match the Rust reference bit for bit. Code that wants FMA opts in per file.
#
# Measured on fakebitrate (20 songs, full analysis): 87.4 s at -O3,
# 80.3 s with -march=x86-64-v3 -ffp-contract=off; identical results.

set(FOOYIN_PLUGINS_MARCH "x86-64-v3" CACHE STRING "x86-64 level for -march (empty = any x86-64 CPU)")

if(FOOYIN_PLUGINS_MARCH
   AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64)$"
   AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    message(STATUS "Optimising for -march=${FOOYIN_PLUGINS_MARCH}")
    add_compile_options(-march=${FOOYIN_PLUGINS_MARCH} -ffp-contract=off)
else()
    message(STATUS "Optimising for any CPU of this architecture")
endif()
