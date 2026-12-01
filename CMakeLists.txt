cmake_minimum_required(VERSION 3.28)
project(itch_replay_rig LANGUAGES C CXX)

set(IRR_SANITIZE "" CACHE STRING "Value for -fsanitize=, for example address,undefined")
option(IRR_FUZZ "Build the fuzz targets only (needs LLVM's own clang)" OFF)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
# GNU mode for C only: irr_send needs POSIX declarations that strict C11 hides.
set(CMAKE_C_EXTENSIONS ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
list(APPEND CMAKE_MODULE_PATH "${PROJECT_SOURCE_DIR}/cmake")

include(CTest)
include(IrrModules)
include(IrrSanitizers)

# Every part is optional: a directory joins the build once it has a CMakeLists.txt.
irr_have(IRR_HAVE_REPLAY replay/CMakeLists.txt)
irr_have(IRR_HAVE_TESTS tests/CMakeLists.txt)
irr_have(IRR_HAVE_FUZZ fuzz/CMakeLists.txt)

# GoogleTest comes before the warnings: they are for this project's code only.
if(IRR_HAVE_TESTS AND BUILD_TESTING AND NOT IRR_FUZZ)
  include(IrrGoogleTest)
endif()
include(IrrWarnings)

add_subdirectory(core)
if(IRR_HAVE_REPLAY)
  add_subdirectory(replay)
endif()
if(IRR_FUZZ)
  if(IRR_HAVE_FUZZ)
    add_subdirectory(fuzz)
  endif()
else()
  add_subdirectory(apps)
  if(IRR_HAVE_TESTS AND BUILD_TESTING)
    add_subdirectory(tests)
  endif()
endif()
