# Global on purpose: GoogleTest must be instrumented too, or ASan's container checks and TSan
# report faults that are not there.
set(irr_sanitizers "${IRR_SANITIZE}")
if(IRR_FUZZ)
  if(NOT CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    message(FATAL_ERROR "IRR_FUZZ needs LLVM's own clang; ${CMAKE_CXX_COMPILER_ID} has no libFuzzer. "
                        "Use the preset mac-fuzz or linux-fuzz.")
  endif()
  set(irr_sanitizers "address,undefined,fuzzer-no-link")
  # A fuzz target links this; everything else only carries the coverage instrumentation.
  add_library(irr_fuzzer INTERFACE)
  target_link_options(irr_fuzzer INTERFACE -fsanitize=fuzzer)
endif()

if(irr_sanitizers)
  add_compile_options("-fsanitize=${irr_sanitizers}" -fno-sanitize-recover=all -fno-omit-frame-pointer)
  add_link_options("-fsanitize=${irr_sanitizers}")
  # ASan cannot see an index one past a std::array that sits inside a larger object: the byte is
  # still addressable. The standard library's own bounds checks can (libstdc++ and libc++).
  add_compile_definitions(_GLIBCXX_ASSERTIONS _LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_FAST)
endif()
