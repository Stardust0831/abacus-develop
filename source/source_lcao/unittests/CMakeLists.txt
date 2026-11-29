addtest(
  TARGET MODULE_LCAO_radial_table
  LIBS parameter base device
  KEEP_FEATURE_DEFINITIONS __MPI
  SOURCES test_radial_table.cpp)
