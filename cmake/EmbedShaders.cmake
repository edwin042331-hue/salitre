# Turns WGSL files into a header of string literals, so the module ships as a single .wasm and
# shaders stay plain files that editors and linters understand.
function(embed_shaders target)
  cmake_parse_arguments(ARG "" "OUTPUT" "SOURCES" ${ARGN})
  list(TRANSFORM ARG_SOURCES PREPEND ${CMAKE_SOURCE_DIR}/ OUTPUT_VARIABLE inputs)
  string(REPLACE ";" "|" joined "${inputs}")
  add_custom_command(
    OUTPUT ${ARG_OUTPUT}
    COMMAND ${CMAKE_COMMAND} -DINPUTS=${joined} -DOUTPUT=${ARG_OUTPUT}
            -P ${CMAKE_SOURCE_DIR}/cmake/write_shader_header.cmake
    DEPENDS ${inputs} ${CMAKE_SOURCE_DIR}/cmake/write_shader_header.cmake
    VERBATIM)
  add_custom_target(${target} DEPENDS ${ARG_OUTPUT})
endfunction()
