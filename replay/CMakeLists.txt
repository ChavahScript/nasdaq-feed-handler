# Replay core (SPEC 14): strict C11, so that the same files also build for a board.
add_library(irr_replay STATIC packet.c faults.c schedule.c reply.c)
target_include_directories(irr_replay PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
set_target_properties(irr_replay PROPERTIES C_EXTENSIONS OFF)
