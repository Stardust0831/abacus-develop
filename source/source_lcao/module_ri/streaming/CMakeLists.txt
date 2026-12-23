add_executable(rirs_sample_rows EXCLUDE_FROM_ALL unittests/test_sample_rows.cpp)
target_link_libraries(rirs_sample_rows PRIVATE abacus::linalg_libs)

add_library(rirs_quadrature MODULE EXCLUDE_FROM_ALL fine.cu fourier_blocks.cuh
                                                    ionic.cuh)
target_link_libraries(rirs_quadrature PRIVATE CUDA::cublas)
set_target_properties(rirs_quadrature PROPERTIES LIBRARY_OUTPUT_DIRECTORY
                                                 "${PROJECT_BINARY_DIR}")

# Reuse ABACUS's full link closure for the standalone multi-GPU check.
add_executable(rirs_fit_check EXCLUDE_FROM_ALL
               unittests/test_distributed_fit.cpp)
target_link_libraries(
  rirs_fit_check PRIVATE "$<TARGET_PROPERTY:${ABACUS_BIN_NAME},LINK_LIBRARIES>")
set_target_properties(rirs_fit_check PROPERTIES RUNTIME_OUTPUT_DIRECTORY
                                                "${PROJECT_BINARY_DIR}")
