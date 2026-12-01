# Fuzz targets of TESTING 7: libFuzzer with ASan and UBSan, presets mac-fuzz and linux-fuzz.
function(irr_fuzz_target name library)
  if(NOT TARGET ${library})
    return()
  endif()
  add_executable(${name} ${name}.cpp)
  target_link_libraries(${name} PRIVATE ${library} irr_fuzzer)
endfunction()

irr_fuzz_target(fuzz_itch irr_core_itch)
irr_fuzz_target(fuzz_mold irr_core_mold)
irr_fuzz_target(fuzz_arbiter irr_core_arbiter)
irr_fuzz_target(fuzz_book irr_core_book)
