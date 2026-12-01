# irr_core stands for every module that exists.
add_library(irr_core INTERFACE)

irr_core_module(itch)
irr_core_module(book itch)
irr_core_module(mold)
irr_core_module(arbiter mold)
irr_core_module(queue HEADER_ONLY)

find_package(Threads REQUIRED)
if(TARGET irr_core_queue)
  target_link_libraries(irr_core_queue INTERFACE Threads::Threads)
endif()

# Linux only (SPEC 2): the receiver holds no #ifdef.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  irr_core_module(receiver arbiter mold queue)
endif()
