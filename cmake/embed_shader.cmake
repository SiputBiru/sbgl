execute_process(
  COMMAND "${XXD}" -i "${INPUT_NAME}"
  OUTPUT_VARIABLE shader_header
  RESULT_VARIABLE xxd_result
)
if(NOT xxd_result STREQUAL "0")
  message(FATAL_ERROR "Could not embed ${INPUT_NAME}: ${xxd_result}")
endif()

# Keep the definitions private to each source and align the bytes for Vulkan's
# uint32_t SPIR-V interface.
string(REGEX REPLACE "(^|\n)(unsigned (char|int) )" "\\1static const \\2"
  shader_header "${shader_header}")
file(WRITE "${OUTPUT_HEADER}" [=[#if defined(_MSC_VER)
__declspec(align(4))
#else
__attribute__((aligned(4)))
#endif
]=] "${shader_header}")
