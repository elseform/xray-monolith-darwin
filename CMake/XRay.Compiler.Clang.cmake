include_guard()

set(XRAY_COMPILER_FLAGS
  # Compatibility flags
  -Wno-implicit-function-declaration
  -Wno-c++11-narrowing
  -Wno-invalid-token-paste
  -Wno-nonportable-include-path
  -Wno-shift-negative-value
  -Wno-address-of-temporary
  -Wno-register

  # Silence benign legacy MSVC and vendor header noise
  -Wno-inline-new-delete
  -Wno-implicit-exception-spec-mismatch
  -Wno-inconsistent-missing-override
  -Wno-macro-redefined
  -Wno-deprecated-builtins
  -Wno-comment
  -Wno-extra-tokens
  "-Wno-#pragma-messages"
  -Wno-c++20-extensions
  -Wno-microsoft-pure-definition
  -Wno-explicit-specialization-storage-class
  -Wno-writable-strings

  # Allow member functions named 'and', 'or', 'xor', 'not'
  -fno-operator-names

  # Keep u8"..." literals as const char* in C++20
  -fno-char8_t

  # Initialize to zero for MSVC equivalence
  -ftrivial-auto-var-init=zero
  # ...but warn about it
  -Wuninitialized
)

if(APPLE)
  # Keep source diagnostics useful without exposing the builder's local layout.
  get_filename_component(_xray_source_parent "${PROJECT_SOURCE_DIR}" DIRECTORY)
  foreach(_xray_mapping
      "$ENV{HOME}=/builder"
      "${_xray_source_parent}=/deps"
      "${PROJECT_BINARY_DIR}=/xray-build"
      "${PROJECT_SOURCE_DIR}=/xray")
    add_compile_options(
      "$<$<CONFIG:Release,RelWithDebInfo,MinSizeRel>:-ffile-prefix-map=${_xray_mapping}>"
      "$<$<CONFIG:Release,RelWithDebInfo,MinSizeRel>:-fdebug-prefix-map=${_xray_mapping}>")
  endforeach()
endif()
