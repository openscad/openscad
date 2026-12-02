# Runs OpenSCAD with the input file given on stdin. add_test() can't redirect stdin.
# Usage: cmake -DOPENSCAD=<binary> -DINPUT=<file.scad> -DARGS=<arguments> -P stdin_multiple_outputs.cmake
separate_arguments(ARGS)
execute_process(COMMAND ${OPENSCAD} ${ARGS} - INPUT_FILE ${INPUT} RESULT_VARIABLE RESULT)
if(NOT RESULT EQUAL 0)
  message(FATAL_ERROR "openscad failed: ${RESULT}")
endif()
