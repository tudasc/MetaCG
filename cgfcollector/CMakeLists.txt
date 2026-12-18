set(PROJECT_NAME cgfcollector)
set(TARGETS_EXPORT_NAME ${PROJECT_NAME}-target)

file(
  GLOB
  CGFCOLLECTOR_SOURCES
  src/*.cpp
)

add_library(${PROJECT_NAME} SHARED ${CGFCOLLECTOR_SOURCES})
add_flang(${PROJECT_NAME})
add_metacg(${PROJECT_NAME})
add_spdlog_libraries(${PROJECT_NAME})

target_include_directories(${PROJECT_NAME} PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)

install(
  TARGETS ${PROJECT_NAME}
  EXPORT ${TARGETS_EXPORT_NAME}
  LIBRARY DESTINATION lib
  ARCHIVE DESTINATION lib
)

configure_package_config_file(
  ${METACG_Directory}/cmake/Config.cmake.in ${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}Config.cmake
  INSTALL_DESTINATION lib/cmake
)

install(FILES ${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}Config.cmake DESTINATION lib/cmake)

# generate wrapper scripts

function(
  configure_file_and_install
  TEMPLATE
  OUTPUT_BASENAME
  DESTINATION
)
  set(BUILD_OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/${OUTPUT_BASENAME}")
  set(INSTALL_OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/${OUTPUT_BASENAME}.install")

  # build-time values for development
  set(CGFCOLLECTOR_FILE_NAME_LIB "${CMAKE_CURRENT_BINARY_DIR}/lib${PROJECT_NAME}.so")
  set(CGFCOLLECTOR_CGDIFF_BIN "${CMAKE_BINARY_DIR}/tools/cgdiff/cgdiff")
  set(CGFCOLLECTOR_CGFORMAT_BIN "${CMAKE_BINARY_DIR}/tools/cgformat/cgformat")
  set(CGFCOLLECTOR_COMP_WRAPPER "${CMAKE_CURRENT_BINARY_DIR}/cgfcollector_comp_wrapper.sh")
  set(CGFCOLLECTOR_LINK_WRAPPER "${CMAKE_CURRENT_BINARY_DIR}/cgfcollector_link_wrapper.sh")
  set(CGFCOLLECTOR_TEST_CASES_DIR "${CMAKE_CURRENT_SOURCE_DIR}/test")
  set(CGMERGE2_BIN "${CMAKE_BINARY_DIR}/tools/cgmerge2/cgmerge2")

  configure_file(
    "${TEMPLATE}"
    "${BUILD_OUTPUT}"
    @ONLY
  )

  if(DESTINATION
     STREQUAL
     ""
  )
    return()
  endif()

  # install-time values
  set(CGFCOLLECTOR_FILE_NAME_LIB "${CMAKE_INSTALL_PREFIX}/lib/lib${PROJECT_NAME}.so")
  set(CGMERGE2_BIN "`${CMAKE_INSTALL_PREFIX}/bin/cgmerge2")

  configure_file(
    "${TEMPLATE}"
    "${INSTALL_OUTPUT}"
    @ONLY
  )

  install(
    PROGRAMS "${INSTALL_OUTPUT}"
    DESTINATION "${DESTINATION}"
    RENAME "${OUTPUT_BASENAME}"
  )
endfunction()

configure_file_and_install(
  "${CMAKE_CURRENT_SOURCE_DIR}/tools/cgfcollector_comp_wrapper.sh.in"
  "cgfcollector_comp_wrapper.sh"
  "bin"
)

configure_file_and_install(
  "${CMAKE_CURRENT_SOURCE_DIR}/tools/cgfcollector_link_wrapper.sh.in"
  "cgfcollector_link_wrapper.sh"
  "bin"
)

configure_file_and_install(
  "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_runner.sh.in"
  "test_runner.sh"
  ""
)

configure_file_and_install(
  "${CMAKE_CURRENT_SOURCE_DIR}/test/multi/cmake_base.txt.in"
  "cmake_base.txt"
  ""
)

configure_file_and_install(
  "${CMAKE_CURRENT_SOURCE_DIR}/test/multi/make_base.in"
  "make_base"
  ""
)

configure_file_and_install(
  "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_comp_wrapper.sh.in"
  "test_comp_wrapper.sh"
  ""
)

configure_file_and_install(
  "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_link_wrapper.sh.in"
  "test_link_wrapper.sh"
  ""
)

# tests

# dependency for tests
find_program(FORTDEPEND_BIN fortdepend HINTS ${Python_ROOT_DIR}/bin)
if(NOT FORTDEPEND_BIN)
  message(FATAL_ERROR "fortdepend not found.")
endif()

message(STATUS "Found fortdepend: ${FORTDEPEND_BIN}")

add_test(NAME cgfcollector_tests COMMAND ${CMAKE_CURRENT_BINARY_DIR}/test_runner.sh)
set_tests_properties(cgfcollector_tests PROPERTIES ENVIRONMENT "FORTDEPEND_BIN=${FORTDEPEND_BIN}")

add_test(NAME cgfcollector_comp_wrapper_test COMMAND ${CMAKE_CURRENT_BINARY_DIR}/test_comp_wrapper.sh)
add_test(NAME cgfcollector_link_wrapper_test COMMAND ${CMAKE_CURRENT_BINARY_DIR}/test_link_wrapper.sh)
