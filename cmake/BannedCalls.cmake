# Project rule: standard C++20 only, no C stdio and no direct pthread use.
file(GLOB files ${ROOT}/src/*.cpp ${ROOT}/src/*.hpp ${ROOT}/tests/*.cpp)
foreach(f IN LISTS files)
  file(STRINGS ${f} hits REGEX "(fopen|fread|fwrite|popen|printf|fputs|[^a-z]puts|scanf|fmt::print|pthread|<cstdio>|<stdio.h>)")
  if(hits)
    message(SEND_ERROR "${f}: ${hits}")
  endif()
endforeach()
