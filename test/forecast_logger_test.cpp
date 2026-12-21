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

#include "adore_tridap/forecast_logger.hpp"

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <utility>
#include <vector>

#include "adore_tridap/env_guard.hpp"
#include "adore_tridap/weather_forecast.hpp"

#include <nlohmann/json.hpp>


namespace fs = std::filesystem;
using namespace adore::tridap;

namespace
{
std::atomic<std::uint64_t> g_counter{ 0 };

// Creates a unique temporary directory for testing and returns its path
fs::path
make_unique_temp_dir()
{
  const auto      id  = g_counter.fetch_add( 1, std::memory_order_relaxed );
  const auto      dir = fs::temp_directory_path() / ( "adore_tridap_forecast_logger_test_" + std::to_string( id ) );
  std::error_code ec;
  fs::create_directories( dir, ec );
  return dir;
}

// Sets the last write time (modification time) of a file to a specific time (in seconds since epoch)
void
set_mtime( const fs::path& p, std::time_t secs_since_epoch )
{
  auto sys_time  = std::chrono::system_clock::from_time_t( secs_since_epoch );
  auto file_time = fs::file_time_type::clock::now() + ( sys_time - std::chrono::system_clock::now() );

  fs::last_write_time( p, file_time );
}

// Creates a JSON object representing a weather forecast with a given timestamp and source
nlohmann::json
make_json( int ts, const std::string& source )
{
  nlohmann::json j;
  j["source"]          = source;
  j["fetch_time_unix"] = ts;
  j["hourly"]          = nlohmann::json::array();
  return j;
}

// Creates a WeatherForecast object with a given source and fetch time
WeatherForecast
make_forecast( const std::string& source, double fetch_time_unix )
{
  WeatherForecast f;
  f.source           = source;
  f.latitude         = 52.52;
  f.longitude        = 13.405;
  f.fetch_time_unix  = fetch_time_unix;
  f.valid_until_unix = fetch_time_unix + 3600.0;
  f.timezone         = "UTC";
  HourlyEntry e;
  e.time_iso            = "2024-01-01T00:00:00";
  e.temperature_c       = 12.5;
  e.weather_description = "Rain";
  f.hourly.push_back( e );
  return f;
}
} // namespace

TEST( ForecastLogger, disabled_is_noop )
{
  fs::path ros_home = make_unique_temp_dir();
  {
    EnvGuard guard( "ROS_HOME" );
    guard.set( ros_home.string() );
    ForecastLogger logger( false /* disabled */, 100 );
    logger.log( make_forecast( "noaa", 1734567890.0 ) );
    EXPECT_FALSE( fs::exists( ros_home / "weather_forecasts" / "weather_forecast_1734567890_noaa.json" ) );
    EXPECT_FALSE( fs::is_directory( ros_home / "weather_forecasts" ) ); // dir not created when disabled
  }
  fs::remove_all( ros_home );
}

TEST( ForecastLogger, writes_expected_file_with_indent2 )
{
  fs::path ros_home = make_unique_temp_dir();
  {
    EnvGuard guard( "ROS_HOME" );
    guard.set( ros_home.string() );
    ForecastLogger        logger( true, 100 );
    const WeatherForecast f = make_forecast( "noaa", 1734567890.0 );
    logger.log( f );
    const fs::path expected = ros_home / "weather_forecasts" / "weather_forecast_1734567890_noaa.json";
    EXPECT_TRUE( fs::exists( expected ) );
    std::ifstream     in( expected, std::ios::binary );
    std::stringstream ss;
    ss << in.rdbuf();
    EXPECT_EQ( ss.str(), weather_forecast_to_json( f ).dump( 2 ) ); // indent=2, like Python´s json.dump
  }
  fs::remove_all( ros_home );
}

TEST( ForecastLogger, logs_json_directly )
{
  fs::path ros_home = make_unique_temp_dir();
  {
    EnvGuard guard( "ROS_HOME" );
    guard.set( ros_home.string() );
    ForecastLogger logger( true, 100 );
    logger.log_json( make_json( 1700000000, "dwd" ) );
    EXPECT_TRUE( fs::exists( ros_home / "weather_forecasts" / "weather_forecast_1700000000_dwd.json" ) );
  }
  fs::remove_all( ros_home );
}

TEST( ForecastLogger, resolves_ros_home )
{
  fs::path ros_home = make_unique_temp_dir();
  {
    EnvGuard guard( "ROS_HOME" );
    guard.set( ros_home.string() );
    ForecastLogger logger( true, 100 );
    EXPECT_EQ( logger.get_log_dir(), ros_home / "weather_forecasts" );
    EXPECT_EQ( logger.get_file_name_prefix(), "weather_forecast_" );
    EXPECT_EQ( logger.get_max_files(), 100u );
  }
  fs::remove_all( ros_home );
}

TEST( ForecastLogger, resolves_fallback_to_dot_ros )
{
  fs::path home     = make_unique_temp_dir();
  fs::path ros_home = make_unique_temp_dir();
  {
    EnvGuard ros_guard( "ROS_HOME" );
    EnvGuard home_guard( "HOME" );
    ros_guard.clear();
    home_guard.set( home.string() );
    ForecastLogger logger( true, 100 );
    EXPECT_EQ( logger.get_log_dir(), home / ".ros" / "weather_forecasts" );
    (void) ros_home;
  }
  fs::remove_all( home );
}

TEST( ForecastLogger, log_triggers_prune_keeps_newest )
{
  fs::path ros_home = make_unique_temp_dir();
  {
    EnvGuard guard( "ROS_HOME" );
    guard.set( ros_home.string() );
    const std::size_t max_files = 2;
    ForecastLogger    logger( true, max_files );
    const fs::path    log_dir = logger.get_log_dir();
    for( int ts : { 100, 200, 300 } )
    {
      logger.log_json( make_json( ts, "noaa" ) );
      set_mtime( log_dir / ( "weather_forecast_" + std::to_string( ts ) + "_noaa.json" ), 1000 + ts );
    }
    EXPECT_FALSE( fs::exists( log_dir / "weather_forecast_100_noaa.json" ) ); // oldest expected to be gone
    EXPECT_TRUE( fs::exists( log_dir / "weather_forecast_200_noaa.json" ) );
    EXPECT_TRUE( fs::exists( log_dir / "weather_forecast_300_noaa.json" ) );
  }
  fs::remove_all( ros_home );
}

TEST( ForecastLogger, prune_keeps_newest_max_files )
{
  fs::path ros_home = make_unique_temp_dir();
  {
    EnvGuard guard( "ROS_HOME" );
    guard.set( ros_home.string() );
    ForecastLogger                                 logger( true, 2 );
    const fs::path                                 log_dir = logger.get_log_dir();
    const std::vector<std::pair<int, std::string>> entries = {
      { 100,       "noaa" },
      { 200,        "dwd" },
      { 300, "open_meteo" },
      { 400,       "noaa" }
    };
    for( const auto& [ts, src] : entries )
    {
      const fs::path f = log_dir / ( "weather_forecast_" + std::to_string( ts ) + "_" + src + ".json" );
      std::ofstream  out( f, std::ios::binary );
      out << make_json( ts, src ).dump( 2 ) << std::endl;
      set_mtime( f, 1000 + ts ); // 1100,1200,1300,1400
    }
    logger.prune();
    EXPECT_TRUE( fs::exists( log_dir / "weather_forecast_400_noaa.json" ) );
    EXPECT_TRUE( fs::exists( log_dir / "weather_forecast_300_open_meteo.json" ) );
    EXPECT_FALSE( fs::exists( log_dir / "weather_forecast_100_noaa.json" ) );
    EXPECT_FALSE( fs::exists( log_dir / "weather_forecast_200_dwd.json" ) );
  }
  fs::remove_all( ros_home );
}

TEST( ForecastLogger, prune_does_not_touch_python_files )
{
  fs::path ros_home = make_unique_temp_dir();
  {
    EnvGuard guard( "ROS_HOME" );
    guard.set( ros_home.string() );
    const std::size_t max_files = 1;
    ForecastLogger    logger( true, max_files );
    const fs::path    log_dir = logger.get_log_dir();
    // "forecast_..." is the prefix for Python; "weather_forecast_..." is the prefix here.
    const fs::path python   = log_dir / "forecast_500_noaa.json";         // mtime 1500 (overall newest)
    const fs::path mine_old = log_dir / "weather_forecast_100_noaa.json"; // mtime 1100
    const fs::path mine_new = log_dir / "weather_forecast_200_noaa.json"; // mtime 1200
    std::ofstream( python ) << make_json( 500, "noaa" ).dump( 2 ) << std::endl;
    std::ofstream( mine_old ) << make_json( 100, "noaa" ).dump( 2 ) << std::endl;
    std::ofstream( mine_new ) << make_json( 200, "noaa" ).dump( 2 ) << std::endl;
    set_mtime( python, 1000 + 500 );
    set_mtime( mine_old, 1000 + 100 );
    set_mtime( mine_new, 1000 + 200 );
    logger.prune();
    // Only own files get pruned, Python´s file survives despite newest mtime.
    EXPECT_TRUE( fs::exists( mine_new ) );
    EXPECT_FALSE( fs::exists( mine_old ) );
    EXPECT_TRUE( fs::exists( python ) );
  }
  fs::remove_all( ros_home );
}
