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
 
#include "adore_tridap/weather_forecast_downloader.hpp"

#include <gtest/gtest.h>

#include <fstream>
#include <string>
#include <utility>
#include <vector>

#include "adore_tridap/weather_forecast.hpp"
#include "adore_tridap/config_weather_forecast_downloader.hpp"

#include <nlohmann/json.hpp>

#ifndef ADORE_TRIDAP_TEST_DATA_DIR
  // Fallback – will be overridden from CMake for real tests.
  // The config files created below are written into this directory.
  #define ADORE_TRIDAP_TEST_DATA_DIR "."
#endif

namespace
{
using namespace adore::tridap;

int g_weather_forecast_test_config_counter = 0;

std::string
get_test_data_dir()
{
  return std::string( ADORE_TRIDAP_TEST_DATA_DIR );
}

std::string
get_test_weather_forecast_downloader_cfg_path()
{
  return std::string( ADORE_TRIDAP_TEST_DATA_DIR ) + "/config/weather_forecast_downloader_test_config.json";
}

/// Writes a config object with the given "sources" map to a unique JSON file and returns its path
std::string
make_temp_config( const nlohmann::json& sources )
{
  const std::string path = get_test_data_dir() + "/config/weather_forecast_downloader_test_config_"
                         + std::to_string( ++g_weather_forecast_test_config_counter ) + ".json";
  std::ofstream     file( path );
  file << sources.dump( 2 ) << std::endl;
  return path;
}

/// NOAA "forecastHourly" response fixture (mirrors api.weather.gov /points -> forecastHourly)
nlohmann::json
noaa_forecast_fixture()
{
  return nlohmann::json::parse( R"JSON({
    "properties": {
      "forecastHourly": "https://api.weather.gov/gridpoints/MPX/37,45/forecast-hourly",
      "periods": [
        {
          "number": 1,
          "startTime": "2024-01-01T00:00:00-06:00",
          "shortForecast": "Slight Rain Likely",
          "windSpeed": "10 mph",
          "temperature": 50,
          "temperatureUnit": "F",
          "probabilityOfPrecipitation": { "value": 40 }
        },
        {
          "number": 2,
          "startTime": "2024-01-01T06:00:00-06:00",
          "shortForecast": "Rain",
          "windSpeed": "15 mph",
          "temperature": 48,
          "temperatureUnit": "F",
          "probabilityOfPrecipitation": { "value": 80 }
        },
        {
          "number": 3,
          "startTime": "2024-01-01T12:00:00-06:00",
          "shortForecast": "Clear",
          "windSpeed": "5 mph",
          "temperature": 55,
          "temperatureUnit": "F",
          "probabilityOfPrecipitation": { "value": 0 }
        }
      ]
    }
  })JSON" );
}

/// Generates a NOAA "forecastHourly" response with n periods (all identical), used for the cap test
nlohmann::json
many_periods( int n )
{
  nlohmann::json  root;
  nlohmann::json& periods = root["properties"]["periods"];
  for( int i = 0; i < n; ++i )
  {
    nlohmann::json p;
    p["number"]                              = i + 1;
    p["startTime"]                           = "2024-01-01T00:00:00-06:00";
    p["shortForecast"]                       = "Test";
    p["windSpeed"]                           = "5 mph";
    p["temperature"]                         = 50;
    p["temperatureUnit"]                     = "F";
    p["probabilityOfPrecipitation"]["value"] = 0;
    periods.push_back( p );
  }
  return root;
}

/// Bright Sky (DWD) weather response fixture
nlohmann::json
dwd_fixture()
{
  return nlohmann::json::parse( R"JSON({
    "weather": [
      {
        "timestamp": "2024-01-01T00:00:00",
        "condition": "Rain",
        "icon": "LGT_RAIN",
        "temperature": 12.5,
        "precipitation": 2.0,
        "precipitation_probability": 60,
        "wind_speed": 15.0,
        "wind_direction": 180.0,
        "wind_gust_speed": 25.0,
        "cloud_cover": 80.0,
        "visibility": 10000.0
      },
      {
        "timestamp": "2024-01-01T01:00:00",
        "condition": "Clear",
        "icon": "SKC",
        "temperature": 10.0,
        "precipitation": 0.0,
        "precipitation_probability": 0,
        "wind_speed": 10.0,
        "wind_direction": 170.0,
        "wind_gust_speed": 15.0,
        "cloud_cover": 10.0,
        "visibility": 15000.0
      }
    ],
    "sources": [ { "timezone": "Europe/Berlin" } ]
  })JSON" );
}

/// Open-Meteo forecast response fixture
nlohmann::json
open_meteo_fixture()
{
  return nlohmann::json::parse( R"JSON({
    "latitude": 52.52,
    "longitude": 13.405,
    "timezone": "Europe/Berlin",
    "hourly": {
      "time": ["2024-01-01T00:00:00", "2024-01-01T01:00:00"],
      "temperature_2m": [2.5, 1.8],
      "apparent_temperature": [1.0, 0.5],
      "precipitation": [0.0, 0.0],
      "precipitation_probability": [0, 10],
      "wind_speed_10m": [5.2, 6.1],
      "wind_direction_10m": [180, 190],
      "wind_gusts_10m": [7.5, 8.0],
      "cloud_cover": [50, 60],
      "visibility": [10000, 12000],
      "weather_code": [3, 45]
    }
  })JSON" );
}

// Suppress std::cout during tests.
std::stringstream* buffer = nullptr;
std::streambuf*    sbuf   = nullptr;
} // end of namespace

class WeatherForecastDownloaderTest : public testing::Test
{
protected:

  static void
  SetUpTestSuite()
  {
    std::cout << "WeatherForecastDownloaderTest: Suppressing output to std::cout during tests." << std::endl;
    buffer = new std::stringstream();
    sbuf   = std::cout.rdbuf();
    std::cout.rdbuf( buffer->rdbuf() );
  }

  static void
  TearDownTestSuite()
  {
    std::cout.rdbuf( sbuf );
    delete buffer;
    buffer = nullptr;
    std::cout << "WeatherForecastDownloaderTest: Output to std::cout restored after tests." << std::endl;
  }
};

// Each parser produces a WeatherForecast-shaped result from a source-specific fixture
TEST_F( WeatherForecastDownloaderTest, parse_noaa_generates_valid_forecast )
{
  WeatherForecastDownloader downloader( get_test_weather_forecast_downloader_cfg_path() );

  EXPECT_TRUE( downloader.parse_noaa( noaa_forecast_fixture().dump(), 50.0, 10.0 ) );

  const nlohmann::json& j = downloader.get_json_data();
  EXPECT_EQ( j.at( "source" ), "noaa" );
  EXPECT_NEAR( j.at( "latitude" ), 50.0, 1e-9 );
  EXPECT_NEAR( j.at( "longitude" ), 10.0, 1e-9 );
  // Set at call time, just check it exists and is a number:
  EXPECT_NEAR( j.at( "fetch_time_unix" ), j.at( "fetch_time_unix" ), 1e9 );
  EXPECT_TRUE( j.contains( "fetch_time_unix" ) );
  EXPECT_TRUE( j.contains( "valid_until_unix" ) );
  EXPECT_EQ( j.at( "timezone" ), "UTC" );
  EXPECT_TRUE( j.at( "hourly" ).is_array() );
  EXPECT_EQ( j.at( "hourly" ).size(), 3u );

  const nlohmann::json& e0 = j.at( "hourly" ).at( 0 );
  // 50 F -> 10 C, 10 mph -> 16.0934 km/h -> rounded 16.1
  EXPECT_NEAR( e0.at( "temperature_c" ), 10.0, 1e-6 );
  EXPECT_NEAR( e0.at( "apparent_temperature_c" ), 10.0, 1e-6 );
  EXPECT_NEAR( e0.at( "wind_speed_kmh" ), 16.1, 1e-3 );
  EXPECT_NEAR( e0.at( "precipitation_probability_pct" ), 40.0, 1e-9 );
  EXPECT_NEAR( e0.at( "precipitation_mm" ), 0.0, 1e-9 );
  EXPECT_EQ( e0.at( "weather_code" ), 0 );
  EXPECT_EQ( e0.at( "weather_description" ), "Slight Rain Likely" );

  // Structural completeness: every HourlyEntry key is present
  for( const char* key :
       { "time_iso", "temperature_c", "apparent_temperature_c", "precipitation_mm", "precipitation_probability_pct", "wind_speed_kmh",
         "wind_direction_deg", "wind_gusts_kmh", "cloud_cover_pct", "visibility_m", "weather_code", "weather_description" } )
  {
    EXPECT_TRUE( e0.contains( key ) ) << "missing key: " << key;
  }
}

TEST_F( WeatherForecastDownloaderTest, parse_noaa_limits_to_48_periods )
{
  WeatherForecastDownloader downloader( get_test_weather_forecast_downloader_cfg_path() );

  EXPECT_TRUE( downloader.parse_noaa( many_periods( 60 ).dump(), 50.0, 10.0 ) );
  const nlohmann::json& j = downloader.get_json_data();
  EXPECT_EQ( j.at( "hourly" ).size(), 48u ); // This matches the Python periods[:48] slice
}

TEST_F( WeatherForecastDownloaderTest, parse_dwd_generates_valid_forecast )
{
  WeatherForecastDownloader downloader( get_test_weather_forecast_downloader_cfg_path() );

  EXPECT_TRUE( downloader.parse_dwd( dwd_fixture().dump(), 52.0, 13.0 ) );

  const nlohmann::json& j = downloader.get_json_data();
  EXPECT_EQ( j.at( "source" ), "dwd" );
  EXPECT_NEAR( j.at( "latitude" ), 52.0, 1e-9 );
  EXPECT_EQ( j.at( "timezone" ), "Europe/Berlin" );
  EXPECT_EQ( j.at( "hourly" ).size(), 2u );

  const nlohmann::json& e0 = j.at( "hourly" ).at( 0 );
  EXPECT_NEAR( e0.at( "temperature_c" ), 12.5, 1e-6 );
  EXPECT_NEAR( e0.at( "wind_speed_kmh" ), 15.0, 1e-6 );
  EXPECT_NEAR( e0.at( "wind_gusts_kmh" ), 25.0, 1e-6 );
  EXPECT_NEAR( e0.at( "cloud_cover_pct" ), 80.0, 1e-6 );
  EXPECT_NEAR( e0.at( "visibility_m" ), 10000.0, 1e-6 );
  EXPECT_NEAR( e0.at( "precipitation_mm" ), 2.0, 1e-6 );
  EXPECT_NEAR( e0.at( "precipitation_probability_pct" ), 60.0, 1e-6 );
  EXPECT_EQ( e0.at( "weather_code" ), 0 );
  EXPECT_EQ( e0.at( "weather_description" ), "Rain" );
}

TEST_F( WeatherForecastDownloaderTest, parse_open_meteo_generates_valid_forecast )
{
  WeatherForecastDownloader downloader( get_test_weather_forecast_downloader_cfg_path() );

  EXPECT_TRUE( downloader.parse_open_meteo( open_meteo_fixture().dump(), 1.0, 2.0 ) );

  const nlohmann::json& j = downloader.get_json_data();
  EXPECT_EQ( j.at( "source" ), "open_meteo" );
  EXPECT_NEAR( j.at( "latitude" ), 52.52, 1e-6 );
  EXPECT_NEAR( j.at( "longitude" ), 13.405, 1e-6 );
  EXPECT_EQ( j.at( "timezone" ), "Europe/Berlin" );
  EXPECT_EQ( j.at( "hourly" ).size(), 2u );

  const nlohmann::json& e0 = j.at( "hourly" ).at( 0 );
  EXPECT_NEAR( e0.at( "temperature_c" ), 2.5, 1e-6 );
  EXPECT_NEAR( e0.at( "apparent_temperature_c" ), 1.0, 1e-6 );
  EXPECT_NEAR( e0.at( "wind_speed_kmh" ), 5.2, 1e-6 );
  EXPECT_NEAR( e0.at( "wind_direction_deg" ), 180.0, 1e-6 );
  EXPECT_NEAR( e0.at( "wind_gusts_kmh" ), 7.5, 1e-6 );
  EXPECT_NEAR( e0.at( "cloud_cover_pct" ), 50.0, 1e-6 );
  EXPECT_NEAR( e0.at( "visibility_m" ), 10000.0, 1e-6 );
  EXPECT_NEAR( e0.at( "precipitation_probability_pct" ), 0.0, 1e-6 );
  EXPECT_EQ( e0.at( "weather_code" ), 3 );
  EXPECT_EQ( e0.at( "weather_description" ), "Overcast" );
}

// Malformed / incomplete responses must not be treated as success
TEST_F( WeatherForecastDownloaderTest, parse_noaa_returns_false_on_invalid_json )
{
  WeatherForecastDownloader downloader( get_test_weather_forecast_downloader_cfg_path() );

  EXPECT_FALSE( downloader.parse_noaa( "{ this is not json", 1.0, 1.0 ) );
}

TEST_F( WeatherForecastDownloaderTest, parse_noaa_returns_false_when_periods_missing )
{
  WeatherForecastDownloader downloader( get_test_weather_forecast_downloader_cfg_path() );

  const std::string body = nlohmann::json::parse( R"JSON({ "properties": {} })JSON" ).dump();
  EXPECT_FALSE( downloader.parse_noaa( body, 1.0, 1.0 ) );
}

TEST_F( WeatherForecastDownloaderTest, parse_dwd_returns_false_when_weather_missing )
{
  WeatherForecastDownloader downloader( get_test_weather_forecast_downloader_cfg_path() );

  const std::string body = nlohmann::json::parse( R"JSON({ "nope": [] })JSON" ).dump();
  EXPECT_FALSE( downloader.parse_dwd( body, 1.0, 1.0 ) );
}

TEST_F( WeatherForecastDownloaderTest, parse_open_meteo_returns_false_when_hourly_missing )
{
  WeatherForecastDownloader downloader( get_test_weather_forecast_downloader_cfg_path() );

  const std::string body = nlohmann::json::parse( R"JSON({ "nope": {} })JSON" ).dump();
  EXPECT_FALSE( downloader.parse_open_meteo( body, 1.0, 1.0 ) );
}

// Weather_code_description mirrors the Python WMO mapping
TEST_F( WeatherForecastDownloaderTest, weather_code_description_maps_wmo_codes )
{
  EXPECT_EQ( weather_code_description( 0 ), "Clear sky" );
  EXPECT_EQ( weather_code_description( 1 ), "Mainly clear" );
  EXPECT_EQ( weather_code_description( 2 ), "Partly cloudy" );
  EXPECT_EQ( weather_code_description( 3 ), "Overcast" );
  EXPECT_EQ( weather_code_description( 45 ), "Fog" );
  EXPECT_EQ( weather_code_description( 61 ), "Slight rain" );
  EXPECT_EQ( weather_code_description( 95 ), "Thunderstorm" );
  EXPECT_EQ( weather_code_description( 99 ), "Thunderstorm with heavy hail" );
  EXPECT_EQ( weather_code_description( 200 ), "Unknown (200)" );
}

// The source chain order (which drives first-success-wins) must honour priority
TEST_F( WeatherForecastDownloaderTest, source_chain_respects_priority )
{
  std::string path = make_temp_config( nlohmann::json::parse( R"JSON({
    "sources": {
      "noaa":       { "enabled": true,  "priority": 1 },
      "dwd":        { "enabled": true,  "priority": 3 },
      "open_meteo": { "enabled": true,  "priority": 2 }
    },
	"logging":      { "enabled": false }
  })JSON" ) );

  ConfigWeatherForecastDownloader cfg( path );
  std::vector<std::string>        order;
  for( const auto& [name, wscfg] : cfg.build_source_chain() )
  {
    order.push_back( name );
  }
  const std::vector<std::string> expected{ "noaa", "open_meteo", "dwd" };
  EXPECT_EQ( order, expected );
}

// Disabled sources are skipped entirely
TEST_F( WeatherForecastDownloaderTest, source_chain_skips_disabled )
{
  std::string path = make_temp_config( nlohmann::json::parse( R"JSON({
    "sources": {
      "noaa":       { "enabled": true,  "priority": 1 },
      "dwd":        { "enabled": false, "priority": 2 },
      "open_meteo": { "enabled": true,  "priority": 3 }
    },
	"logging":      { "enabled": false }
  })JSON" ) );

  ConfigWeatherForecastDownloader cfg( path );
  std::vector<std::string>        order;
  for( const auto& [name, wscfg] : cfg.build_source_chain() )
  {
    order.push_back( name );
  }
  const std::vector<std::string> expected{ "noaa", "open_meteo" };
  EXPECT_EQ( order, expected );
}

// Unspecified sources fall back to defaults (enabled=true, priority=99) and sort last
TEST_F( WeatherForecastDownloaderTest, source_chain_defaults_applied )
{
  std::string path = make_temp_config( nlohmann::json::parse( R"JSON({
    "sources": {
      "noaa":       { "enabled": true,  "priority": 1 },
      "open_meteo": { "enabled": true,  "priority": 2 }
    },
	"logging":      { "enabled": false }
  })JSON" ) );

  ConfigWeatherForecastDownloader cfg( path );
  std::vector<std::string>        order;
  for( const auto& [name, wsfg] : cfg.build_source_chain() )
  {
    order.push_back( name );
  }
  // Source "dwd" is not configured, so it is enabled by default with priority 99 -> sorts last
  const std::vector<std::string> expected{ "noaa", "open_meteo", "dwd" };
  EXPECT_EQ( order, expected );
}

// Equal priorities keep the fixed registry order (noaa, dwd, open_meteo) via stable sort
TEST_F( WeatherForecastDownloaderTest, source_chain_ties_keep_registry_order )
{
  std::string path = make_temp_config( nlohmann::json::parse( R"JSON({
    "sources": {
      "noaa":       { "enabled": true,  "priority": 1 },
      "dwd":        { "enabled": true,  "priority": 1 },
      "open_meteo": { "enabled": true,  "priority": 1 }
    },
	"logging":      { "enabled": false }
  })JSON" ) );

  ConfigWeatherForecastDownloader cfg( path );
  std::vector<std::string>        order;
  for( const auto& [name, wscfg] : cfg.build_source_chain() )
  {
    order.push_back( name );
  }
  const std::vector<std::string> expected{ "noaa", "dwd", "open_meteo" };
  EXPECT_EQ( order, expected );
}

// A full config file loads into the sources map correctly
TEST_F( WeatherForecastDownloaderTest, config_loads_from_file )
{
  const std::string path = make_temp_config( nlohmann::json::parse( R"JSON({
    "sources": {
      "noaa":       { "enabled": true,  "priority": 1 },
      "dwd":        { "enabled": false, "priority": 2 },
      "open_meteo": { "enabled": true,  "priority": 3 }
    },
	"logging":      { "enabled": false }
  })JSON" ) );

  ConfigWeatherForecastDownloader cfg( path );
  EXPECT_EQ( cfg.get_config_path(), path );

  const std::map<std::string, WeatherSourceConfig>& sources = cfg.get_sources();
  ASSERT_TRUE( sources.count( "noaa" ) > 0 );
  ASSERT_TRUE( sources.count( "dwd" ) > 0 );
  ASSERT_TRUE( sources.count( "open_meteo" ) > 0 );
  EXPECT_TRUE( sources.at( "noaa" ).enabled );
  EXPECT_EQ( sources.at( "noaa" ).priority, 1 );
  EXPECT_FALSE( sources.at( "dwd" ).enabled );
  EXPECT_EQ( sources.at( "dwd" ).priority, 2 );
  EXPECT_TRUE( sources.at( "open_meteo" ).enabled );
  EXPECT_EQ( sources.at( "open_meteo" ).priority, 3 );
}
