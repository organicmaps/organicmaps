# Tests are enabled by default.Define -DBUILD_TESTING=OFF to disable tests.
include(CTest)

# Some libraries are linked by the unit tests and by the command-line tools
# alike, so they have to be built when either of the two is enabled.
if (BUILD_TESTING OR (PLATFORM_DESKTOP AND NOT SKIP_TOOLS))
  set(OMIM_TESTS_OR_TOOLS ON)
endif()
if ((BUILD_TESTING AND BUILD_INTEGRATION_TESTS) OR (PLATFORM_DESKTOP AND NOT SKIP_TOOLS))
  set(OMIM_INTEGRATION_TESTS_OR_TOOLS ON)
endif()

# Tests read files from a data directory.
if (BUILD_TESTING)
  if (NOT IS_DIRECTORY ${CMAKE_BINARY_DIR}/data AND NOT IS_SYMLINK ${CMAKE_BINARY_DIR}/data)
    file(CREATE_LINK ${OMIM_ROOT}/data ${CMAKE_BINARY_DIR}/data SYMBOLIC)
  endif()

  # TestServer fixture configuration
  add_test(
    NAME OmimStartTestServer
    COMMAND Python3::Interpreter start_server.py
    WORKING_DIRECTORY ${OMIM_ROOT}/tools/python/test_server
  )
  add_test(
    NAME OmimStopTestServer
    COMMAND Python3::Interpreter stop_server.py
    WORKING_DIRECTORY ${OMIM_ROOT}/tools/python/test_server
  )
  set_tests_properties(OmimStartTestServer PROPERTIES FIXTURES_SETUP TestServer)
  set_tests_properties(OmimStopTestServer PROPERTIES FIXTURES_CLEANUP TestServer)
  set_tests_properties(OmimStartTestServer OmimStopTestServer PROPERTIES LABELS "omim-fixture")

  if (COVERAGE_REPORT)
    include(OmimCoverage)
  endif ()
endif()

# Options:
# * REQUIRE_QT - requires QT event loop
# * REQUIRE_SERVER - requires test server (TestServer fixture that runs testserver.py)
# * NO_PLATFORM_INIT - test doesn't require platform dependencies
# * BOOST_TEST - test is written with Boost.Test
# * GTEST - test is written with GoogleTest
function(omim_add_test name)
  if (NOT BUILD_TESTING)
    return()
  endif()

  set(options REQUIRE_QT REQUIRE_SERVER NO_PLATFORM_INIT BOOST_TEST GTEST)
  cmake_parse_arguments(TEST "${options}" "" "" ${ARGN})

  set(TEST_NAME ${name})
  set(TEST_SRC ${TEST_UNPARSED_ARGUMENTS})

  omim_add_test_target(${TEST_NAME} "${TEST_SRC}" ${TEST_NO_PLATFORM_INIT} ${TEST_REQUIRE_QT} ${TEST_BOOST_TEST} ${TEST_GTEST})
  omim_add_ctest(${TEST_NAME} ${TEST_REQUIRE_SERVER} ${TEST_BOOST_TEST} ${TEST_GTEST})
endfunction()

function(omim_add_test_subdirectory subdir)
  if (BUILD_TESTING)
    add_subdirectory(${subdir})
  else()
    message(STATUS "BUILD_TESTING is OFF: Skipping test subdirectory ${subdir}")
  endif()
endfunction()

# Suites that need real maps or a live download server. The "ci" preset
# skips them, and the compile-only matrix leg explicitly opts in.
function(omim_add_integration_test_subdirectory subdir)
  if (NOT BUILD_INTEGRATION_TESTS)
    message(STATUS "BUILD_INTEGRATION_TESTS is OFF: Skipping test subdirectory ${subdir}")
    return()
  endif()
  # Inherited by the subdirectory, where omim_add_ctest() turns it into a label.
  set(OMIM_INTEGRATION_TEST ON)
  omim_add_test_subdirectory(${subdir})
endfunction()

function(omim_add_test_target name src no_platform_init require_qt boost_test gtest)
  omim_add_executable(${name} ${src})
  if(NOT ${boost_test} AND NOT ${gtest})
    target_sources(${name} PRIVATE ${OMIM_ROOT}/libs/testing/testingmain.cpp)
  endif()

  target_compile_options(${name} PRIVATE ${OMIM_WARNING_FLAGS})
  target_include_directories(${name} PRIVATE ${OMIM_INCLUDE_DIRS})

  if(no_platform_init)
    target_compile_definitions(${name} PRIVATE OMIM_UNIT_TEST_DISABLE_PLATFORM_INIT)
  else()
    target_link_libraries(${name} PRIVATE platform)
  endif()

  if(require_qt)
    target_compile_definitions(${name} PRIVATE OMIM_UNIT_TEST_WITH_QT_EVENT_LOOP)
    target_link_libraries(${name} PRIVATE Qt6::Widgets)
  endif()

  if (NOT boost_test AND NOT gtest)
    # testingmain.cpp uses base::HighResTimer::ElapsedNano
    target_link_libraries(${name} PRIVATE base)
  endif()
  if (gtest)
    target_link_libraries(${name} PRIVATE GTest::gtest_main gmock)
  endif ()
endfunction()

function(omim_add_ctest name require_server boost_test gtest)
  if (NOT boost_test AND NOT gtest)
    set(test_command ${name}
      --data_path=${OMIM_DATA_DIR}
      --user_resource_path=${OMIM_USER_RESOURCES_DIR}
      --writable_path=${CMAKE_BINARY_DIR}/test_writable/${name}
    )
  else()
    set(test_command ${name})
  endif()
  add_test(
    NAME ${name}
    COMMAND ${test_command}
    WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
  )
  if (require_server)
    set_tests_properties(${name} PROPERTIES FIXTURES_REQUIRED TestServer)
  endif()
  # A separate label keeps the integration suites out of every "omim-test" run.
  if (OMIM_INTEGRATION_TEST)
    set_tests_properties(${name} PROPERTIES LABELS "omim-integration-test")
  else()
    set_tests_properties(${name} PROPERTIES LABELS "omim-test")
  endif()
endfunction()
