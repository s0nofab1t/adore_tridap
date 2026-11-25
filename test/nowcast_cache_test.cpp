/********************************************************************************
 * Copyright (c) 2026 Contributors to the Eclipse Foundation
 *
 * See the NOTICE file(s) distributed with this work for additional
 * information regarding copyright ownership.
 *
 * This program and the accompanying materials are made available under the
 * terms of the Eclipse Public License 2.0 which is available at
 * https://www.eclipse.org/legal/epl-2.0
 *
 * SPDX-License-Identifier: EPL-2.0
 ********************************************************************************/

#include <gtest/gtest.h>

#include <string>

#include "adore_tridap/config_nowcast.hpp"
#include "adore_tridap/nowcast.hpp"

#include <nlohmann/json.hpp>

#ifndef ADORE_TRIDAP_TEST_DATA_DIR
  // Fallback – will be overridden from CMake for real tests.
  #define ADORE_TRIDAP_TEST_DATA_DIR "."
#endif

namespace
{
std::string
get_test_nowcast_cfg_path()
{
  return std::string( ADORE_TRIDAP_TEST_DATA_DIR ) + "/config/nowcast_cache_test_config.json";
}

std::string
get_test_nowcast_file_cache_path()
{
  return std::string( ADORE_TRIDAP_TEST_DATA_DIR ) + "/cache";
}

std::stringstream* buffer;
std::streambuf*    sbuf;

using namespace adore::tridap;

// Test fixture for NowcastCache tests, with setup and teardown to suppress output during tests
// All tests use a local file cache, so no actual query for data from a server is performed
// Tests focus on verifying that the caching mechanism correctly saves and loads nowcast data,
// and that the loaded nowcast data is consistent with expectations
// For test programs actually querying from a server, see directory adore/adore_test_programs/adore_tridap_test
// The executables of the tests in the aforementioned directory can be found in
// adore/ros2_workspace/install/adore_tridap_test/bin
class NowcastCacheTest : public testing::Test
{
protected:

  // Per-test-suite set-up that suppresses output to std::cout during tests
  // to prevent cluttering the test output with query and parsing logs
  // Output is restored after all tests in this suite have run
  // Called before the first test in this test suite
  static void
  SetUpTestSuite()
  {
    std::cout << "NowcastCacheTest: Suppressing output to std::cout during tests." << std::endl;
    buffer = new std::stringstream();
    sbuf   = std::cout.rdbuf();
    // Redirect cout to the buffer to suppress output during tests
    std::cout.rdbuf( buffer->rdbuf() );
  }

  // Per-test-suite tear-down that restores output to std::cout after tests
  // Called after the last test in this test suite
  static void
  TearDownTestSuite()
  {
    // Restore cout's original buffer
    std::cout.rdbuf( sbuf );
    // Clean up the buffer
    delete buffer;
    buffer = nullptr;
    std::cout << "NowcastCacheTest: Output to std::cout restored after tests." << std::endl;
  }
};
} // namespace

// Check that a nowcast query for a specific time returns the expected thunderstorm probability value,
// indicating that the nowcast data was loaded correctly from the cache
TEST_F( NowcastCacheTest, loaded_nowcast_has_data )
{
  ConfigNowcast cfg( get_test_nowcast_cfg_path() );
  Nowcast       nowcast( cfg, get_test_nowcast_file_cache_path() );

  std::string test_time                = "2019-08-02T18:00:00.000Z";
  double      thunderstorm_probability = nowcast.query( test_time );
  std::cout << "NowcastCacheTest: Thunderstorm probability for " << test_time << ": " << std::setprecision( 17 ) << thunderstorm_probability
            << std::endl;

  // Structural checks
  EXPECT_EQ( thunderstorm_probability, 0.0016004316275939345 )
    << "Expected a thunderstorm probability of 0.0016004316275939345 for the test time " << test_time;
}
