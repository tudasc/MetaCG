set(PROJECT_NAME CGMerge2)
set(TARGETS_EXPORT_NAME ${PROJECT_NAME}-target)

add_executable(cgmerge2 CGMerge2.cpp)
target_include_directories(cgmerge2 PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
# Merge policy plugins are loaded with dlopen
target_link_libraries(cgmerge2 PRIVATE ${CMAKE_DL_LIBS})

add_config_include(cgmerge2)
add_metacg(cgmerge2)
add_cxxopts(cgmerge2)
add_metacg_completion(cgmerge2)
add_clang(cgmerge2)

# OpenMP is optional: if available, input graphs are merged in parallel
find_package(OpenMP)
if(OpenMP_CXX_FOUND)
  target_link_libraries(cgmerge2 PRIVATE OpenMP::OpenMP_CXX)
endif()

install(
  TARGETS cgmerge2
  EXPORT ${TARGETS_EXPORT_NAME}
  RUNTIME DESTINATION bin
)

# TODO: Move to tools Cmakelists?
configure_package_config_file(
  ${METACG_Directory}/cmake/Config.cmake.in ${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}Config.cmake
  INSTALL_DESTINATION lib/cmake
)

install(FILES ${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}Config.cmake DESTINATION lib/cmake)

# Expose cgmerge2's plugin interface
add_library(cgmerge2-plugin-interface INTERFACE)

target_sources(
  cgmerge2-plugin-interface
  PUBLIC FILE_SET
         HEADERS
         BASE_DIRS
         include
         FILES
         include/cgmerge2/interface/CGMerge2Plugin.h
)

target_link_libraries(cgmerge2-plugin-interface INTERFACE metacg::metacg)

install(
  TARGETS cgmerge2-plugin-interface
  EXPORT cgmerge2-plugin-interfaceExport
  FILE_SET HEADERS
  DESTINATION include/
)

# linker-launcher wrapper

set(CGMERGE2_BIN "${CMAKE_INSTALL_PREFIX}/bin/cgmerge2")
configure_file(
  "${CMAKE_CURRENT_SOURCE_DIR}/cgmerge_linker_wrapper.sh.in"
  "${CMAKE_CURRENT_BINARY_DIR}/cgmerge_linker_wrapper.sh.install"
  @ONLY
)
configure_file(
  "${CMAKE_CURRENT_SOURCE_DIR}/cgmerge_shared_libs.sh.in"
  "${CMAKE_CURRENT_BINARY_DIR}/cgmerge_shared_libs.sh.install"
  @ONLY
)
install(
  PROGRAMS "${CMAKE_CURRENT_BINARY_DIR}/cgmerge_linker_wrapper.sh.install"
  DESTINATION bin
  RENAME cgmerge_linker_wrapper.sh
)
install(
  PROGRAMS "${CMAKE_CURRENT_BINARY_DIR}/cgmerge_shared_libs.sh.install"
  DESTINATION bin
  RENAME cgmerge_shared_libs.sh
)

# tests

set(CGMERGE2_TEST_BIN ${CMAKE_CURRENT_BINARY_DIR}/cgmerge2)
set(CGMERGE2_TEST_DATA_DIR ${CMAKE_CURRENT_SOURCE_DIR}/test/data)

configure_file(
  "${CMAKE_CURRENT_SOURCE_DIR}/test/test_runner.sh.in"
  "test_runner.sh"
  @ONLY
)

add_test(NAME cgmerge2_script_tests COMMAND ${CMAKE_CURRENT_BINARY_DIR}/test_runner.sh)
