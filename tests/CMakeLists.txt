# Tests of TESTING.md. A test program is added only if the module it tests exists (TESTING 1).

# irr_test(<name> LABEL <label> SOURCES <file>... LIBS <target>...)
function(irr_test name)
  cmake_parse_arguments(PARSE_ARGV 1 arg "" "LABEL" "SOURCES;LIBS;DEFINITIONS")
  foreach(library IN LISTS arg_LIBS)
    if(NOT TARGET ${library})
      return()
    endif()
  endforeach()
  add_executable(${name} ${arg_SOURCES})
  target_include_directories(${name} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
  target_compile_definitions(${name} PRIVATE
    IRR_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data" ${arg_DEFINITIONS})
  target_link_libraries(${name} PRIVATE ${arg_LIBS} GTest::gtest_main)
  gtest_discover_tests(${name} TEST_PREFIX "${name}/" DISCOVERY_TIMEOUT 60
    PROPERTIES LABELS "${arg_LABEL}" TIMEOUT 600)
endfunction()

find_package(Threads REQUIRED)

irr_test(test_support LABEL unit SOURCES test_support.cpp)
irr_test(test_itch LABEL unit SOURCES test_itch.cpp LIBS irr_core_itch)
irr_test(test_mold LABEL unit SOURCES test_mold.cpp LIBS irr_core_mold)
irr_test(test_arbiter LABEL unit SOURCES test_arbiter.cpp LIBS irr_core_arbiter)
irr_test(test_queue LABEL unit SOURCES test_queue.cpp LIBS irr_core_queue Threads::Threads)
irr_test(test_queue_threads LABEL threads SOURCES test_queue_threads.cpp LIBS irr_core_queue Threads::Threads)
irr_test(test_book LABEL unit SOURCES test_book.cpp LIBS irr_core_book)
irr_test(test_replay LABEL unit SOURCES test_replay.cpp LIBS irr_replay)
# The table of G1 carries results of book.hpp.
if(TARGET irr_core_book)
  irr_test(test_counting LABEL unit SOURCES test_counting.cpp LIBS irr_core_receiver irr_core_book)
endif()
# Linux only, like the receiver: real sockets, multicast on the loopback interface with TTL 0.
irr_test(test_receiver LABEL unit SOURCES test_receiver.cpp LIBS irr_core_receiver Threads::Threads)

if(TARGET irr_book)
  irr_test(test_programs_book LABEL unit SOURCES test_programs_book.cpp LIBS irr_core_book
    DEFINITIONS IRR_BOOK_PROGRAM="$<TARGET_FILE:irr_book>")
  add_dependencies(test_programs_book irr_book)
endif()
if(TARGET irr_count)
  irr_test(test_programs_count LABEL unit SOURCES test_programs_count.cpp
    DEFINITIONS IRR_COUNT_PROGRAM="$<TARGET_FILE:irr_count>")
  add_dependencies(test_programs_count irr_count)
endif()

# T2.28: only a TSan build can report the planted race.
if(IRR_SANITIZE STREQUAL "thread")
  add_executable(race_canary race_canary.cpp)
  target_link_libraries(race_canary PRIVATE Threads::Threads)
  add_test(NAME T2.28_race_canary COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/race_canary.sh" $<TARGET_FILE:race_canary>)
  set_tests_properties(T2.28_race_canary PROPERTIES LABELS threads TIMEOUT 120)
endif()

# The Python tools: plain unittest, standard library only. uv where it exists, python3 elsewhere.
find_program(IRR_UV uv)
find_program(IRR_PYTHON NAMES python3.13 python3.12 python3.14 python3)
if(IRR_UV)
  set(irr_python_command "${IRR_UV}" run --no-project --python 3.13 python)
elseif(IRR_PYTHON)
  set(irr_python_command "${IRR_PYTHON}")
endif()
if(irr_python_command AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tools_test.py")
  add_test(NAME tools_test COMMAND ${irr_python_command} -B "${CMAKE_CURRENT_SOURCE_DIR}/tools_test.py")
  set_tests_properties(tools_test PROPERTIES LABELS unit TIMEOUT 300)
  if(TARGET irr_count)
    set_tests_properties(tools_test PROPERTIES ENVIRONMENT "IRR_COUNT=$<TARGET_FILE:irr_count>")
  endif()
endif()
