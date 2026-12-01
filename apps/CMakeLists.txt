irr_have(irr_have_records apps/binary_file.hpp apps/binary_file.cpp)
if(irr_have_records)
  add_library(irr_binary_file STATIC binary_file.cpp)
  target_include_directories(irr_binary_file PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
endif()

irr_program(irr_count SOURCES irr_count.cpp LIBS irr_binary_file irr_core_itch)
irr_program(irr_book SOURCES irr_book.cpp LIBS irr_binary_file irr_core_book)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  irr_program(irr_recv SOURCES irr_recv.cpp LIBS irr_core_receiver irr_core_book)
  irr_program(irr_echo SOURCES irr_echo.cpp LIBS irr_core_mold)
  irr_program(irr_send SOURCES irr_send.c LIBS irr_replay)
endif()
