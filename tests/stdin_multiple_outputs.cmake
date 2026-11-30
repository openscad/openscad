# Exports the input file, given on stdin, to two output files, which must both be non-empty.
# Usage: cmake -DOPENSCAD=<binary> -DINPUT=<file.scad> -P stdin_multiple_outputs.cmake
set(OUTPUTS stdin-multiple-outputs.stl stdin-multiple-outputs.off)
file(REMOVE ${OUTPUTS})
execute_process(COMMAND ${OPENSCAD} -o stdin-multiple-outputs.stl -o stdin-multiple-outputs.off -
                INPUT_FILE ${INPUT} RESULT_VARIABLE RESULT)
if(NOT RESULT EQUAL 0)
  message(FATAL_ERROR "openscad failed: ${RESULT}")
endif()
foreach(OUTPUT ${OUTPUTS})
  file(SIZE ${OUTPUT} SIZE)
  if(SIZE EQUAL 0)
    message(FATAL_ERROR "${OUTPUT} is empty")
  endif()
endforeach()
