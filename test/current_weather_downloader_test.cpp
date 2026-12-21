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

#include "adore_tridap/current_weather_downloader.hpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <thread>

#include "adore_tridap/config_weather_data_downloader.hpp"
#include "adore_tridap/current_weather.hpp"

namespace adore
{
namespace tridap
{
namespace
{

std::string
create_temp_dir()
{
  namespace fs = std::filesystem;
  auto dir     = fs::temp_directory_path()
               / ( "cwd_test_" + std::to_string( std::time( nullptr ) ) + "_"
                   + std::to_string( std::hash<std::thread::id>{}( std::this_thread::get_id() ) ) );
  fs::create_directories( dir );
  return dir.string();
}

std::string
write_config( const std::string& dir, const std::string& content )
{
  namespace fs       = std::filesystem;
  auto          path = fs::path( dir ) / "config.json";
  std::ofstream f( path );
  f << content;
  return path.string();
}

// All three sources enabled, priorities 1/2/3 => chain: noaa, dwd, open_meteo
std::string kConfig123 = R"JSON({
  "sources": {
    "noaa":       { "enabled": true,  "priority": 1,  "timeout_s": 10 },
    "dwd":        { "enabled": true,  "priority": 2,  "timeout_s": 10 },
    "open_meteo": { "enabled": true,  "priority": 3,  "timeout_s": 10 }
  },
  "logging": { "enabled": true, "max_files": 100 }
})JSON";

// All sources enabled but WITHOUT any priority => all default 99 => chain: noaa, dwd, open_meteo
std::string kConfigDefaults = R"JSON({
  "sources": { "noaa": {}, "dwd": {}, "open_meteo": {} },
  "logging": { "enabled": true, "max_files": 100 }
})JSON";

// dwd=1, open_meteo=2, noaa=3 => chain: dwd, open_meteo, noaa
std::string kConfig321 = R"JSON({
  "sources": {
    "noaa":       { "enabled": true,  "priority": 3,  "timeout_s": 10 },
    "dwd":        { "enabled": true,  "priority": 1,  "timeout_s": 10 },
    "open_meteo": { "enabled": true,  "priority": 2,  "timeout_s": 10 }
  },
  "logging": { "enabled": true, "max_files": 100 }
})JSON";

// noaa disabled, dwd=2, open_meteo=3 => chain: dwd, open_meteo
std::string kConfigNoaaDisabled = R"JSON({
  "sources": {
    "noaa":       { "enabled": false, "priority": 1,  "timeout_s": 10 },
    "dwd":        { "enabled": true,  "priority": 2,  "timeout_s": 10 },
    "open_meteo": { "enabled": true,  "priority": 3,  "timeout_s": 10 }
  },
  "logging": { "enabled": true, "max_files": 100 }
})JSON";

// open_meteo=1, noaa=2, dwd=2 (tie) => chain: open_meteo, noaa, dwd (stable)
std::string kConfigTie = R"JSON({
  "sources": {
    "noaa":       { "enabled": true,  "priority": 2,  "timeout_s": 10 },
    "dwd":        { "enabled": true,  "priority": 2,  "timeout_s": 10 },
    "open_meteo": { "enabled": true,  "priority": 1,  "timeout_s": 10 }
  },
  "logging": { "enabled": true, "max_files": 100 }
})JSON";

// Realistic NOAA observation (OGC API - Features / observations/latest form),
// matching a Washington D.C. example KDCA. Values are already in the expected
// units: temperature/degC, relativeHumidity/percent, windSpeed/km/h, visibility/m,
// barometricPressure/Pa
std::string kNoaaFeature = R"JSON({
  "type": "Feature",
  "properties": {
    "generatedAt": "2024-01-15T10:00:00+00:00",
    "observationTime": "2024-01-15T10:00:00+00:00",
    "barometricPressure": {"qualityControl": "V", "unitCode": "wmoUnit:Pa", "value": 101325},
    "relativeHumidity": {"qualityControl": "V", "unitCode": "wmoUnit:percent", "value": 72.99849708106},
    "windDirection": {"qualityControl": "V", "unitCode": "wmoUnit:degree_(angle)", "value": 330},
    "windSpeed": {"qualityControl": "V", "unitCode": "wmoUnit:km_h-1", "value": 12.96},
    "windGust": {"qualityControl": "Z", "unitCode": "wmoUnit:km_h-1", "value": null},
    "temperature": {"qualityControl": "V", "unitCode": "wmoUnit:degC", "value": 6.7},
    "windChill": {"qualityControl": "V", "unitCode": "wmoUnit:degC", "value": 4.170657713322222},
    "visibility": {"qualityControl": "C", "unitCode": "wmoUnit:m", "value": 11270},
    "presentWeather": [
      {"intensity": "light", "modifier": null, "rawString": "-DZ", "weather": "drizzle"}
    ],
    "textDescription": "Light Drizzle"
  }
})JSON";

// Realistic NOAA observation without a temperature/windChill member: the
// apparent-temperature helper must fall back to the temperature value
std::string kNoaaFeatureCollection = R"JSON({
  "type": "FeatureCollection",
  "features": [
    {
      "type": "Feature",
      "properties": {
        "generatedAt": "2024-01-15T10:00:00+00:00",
        "observationTime": "2024-01-15T10:00:00+00:00",
        "barometricPressure": {"qualityControl": "V", "unitCode": "wmoUnit:Pa", "value": 101000},
        "relativeHumidity": {"qualityControl": "V", "unitCode": "wmoUnit:percent", "value": 55.0},
        "windDirection": {"qualityControl": "V", "unitCode": "wmoUnit:degree_(angle)", "value": 120},
        "windSpeed": {"qualityControl": "V", "unitCode": "wmoUnit:km_h-1", "value": 10.0},
        "windGust": {"qualityControl": "V", "unitCode": "wmoUnit:km_h-1", "value": 15.0},
        "temperature": {"qualityControl": "V", "unitCode": "wmoUnit:degC", "value": 19.85},
        "visibility": {"qualityControl": "C", "unitCode": "wmoUnit:m", "value": 16093}
      }
    }
  ]
})JSON";

// NOAA response without the `weather` array: description must be left empty,
// but the observation is still valid
std::string kNoaaNoWeather = R"JSON({
  "type": "Feature",
  "properties": {
    "generatedAt": "2024-01-15T10:00:00+00:00",
    "observationTime": "2024-01-15T10:00:00+00:00",
    "barometricPressure": {"qualityControl": "V", "unitCode": "wmoUnit:Pa", "value": 101000},
    "relativeHumidity": {"qualityControl": "V", "unitCode": "wmoUnit:percent", "value": 55.0},
    "windDirection": {"qualityControl": "V", "unitCode": "wmoUnit:degree_(angle)", "value": 120},
    "windSpeed": {"qualityControl": "V", "unitCode": "wmoUnit:km_h-1", "value": 10.0},
    "temperature": {"qualityControl": "V", "unitCode": "wmoUnit:degC", "value": 19.85}
  }
})JSON";

// Bright Sky / DWD: a single current `weather` object (brightsky current_weather).
// temperature/humidity/wind in SI-ish units; visibility in km -> *1000 to meters
std::string kBrightSky = R"JSON({
  "id": "test-1",
  "sources": [
    {"id": 1, "station_name": "A", "distance": 10000},
    {"id": 2, "station_name": "B", "distance": 16049}
  ],
  "weather": {
    "timestamp": "2024-01-15T10:00:00Z",
    "condition": "Now",
    "temperature": 4.1, "relative_humidity": 80,
    "wind_speed_10": 22, "wind_direction_10": 250, "wind_gust_speed_10": 32,
    "cloud_cover": 90, "precipitation_60": 0.0, "visibility": 10000.0,
    "pressure_msl": 1014.7
  }
})JSON";

// Bright Sky / DWD: single object, falls back to `icon` for the description
std::string kBrightSkyReversed = R"JSON({
  "id": "test-2",
  "sources": [],
  "weather": {
    "timestamp": "2024-01-15T10:00:00Z",
    "icon": "icon_a",
    "temperature": 4.1, "relative_humidity": 80,
    "wind_speed_10": 22, "wind_direction_10": 250, "wind_gust_speed_10": 32,
    "cloud_cover": 90, "precipitation_60": 0.0, "visibility": 10000.0
  }
})JSON";

// Bright Sky / DWD: no `weather` key at all => parse returns false.
std::string kBrightSkyEmpty = R"JSON({
  "id": "test-3"
})JSON";

// Bright Sky / DWD: single `weather` object with a subset of fields present
// (sources array present for completeness, like a live response)
std::string kBrightSkyTwoSources = R"JSON({
  "id": "test-4",
  "sources": [
    {"id": 1, "station_name": "A", "distance": 10000},
    {"id": 2, "station_name": "B", "distance": 16049}
  ],
  "weather": {
    "timestamp": "2024-01-15T10:00:00Z",
    "condition": "Mixed",
    "temperature": 3.0, "relative_humidity": 70,
    "wind_speed_10": 15, "wind_direction_10": 200
  }
})JSON";

// Open-Meteo current snapshot (matches the assertions in ParseOpenMeteoCurrent)
std::string kOpenMeteo = R"JSON({
  "latitude": 52.52,
  "longitude": 13.405,
  "timezone": "Europe/Berlin",
  "current": {
    "time": "2024-01-15T10:00:00",
    "temperature_2m": 9.0,
    "apparent_temperature": 7.5,
    "relative_humidity_2m": 68,
    "surface_pressure": 1005.0,
    "wind_speed_10m": 20.0,
    "wind_direction_10m": 250,
    "wind_gusts_10m": 30.0,
    "cloud_cover": 75,
    "precipitation": 0.0,
    "visibility": 16000,
    "weather_code": 3
  }
})JSON";

// Open-Meteo without `current` => parse returns false
std::string kOpenMeteoNoCurrent = R"JSON({
  "latitude": 52.52,
  "longitude": 13.405,
  "timezone": "Europe/Berlin",
  "hourly": {"time": [], "temperature_2m": []}
})JSON";

} // namespace

// ---------------------------------------------------------------------------
// Constructors
// ---------------------------------------------------------------------------
TEST( CurrentWeatherDownloaderTest, ConstructorFromConfigFile )
{
  auto                                    dir  = create_temp_dir();
  auto                                    path = write_config( dir, kConfig123 );
  std::optional<CurrentWeatherDownloader> downloader;
  ASSERT_NO_THROW( downloader.emplace( path ) );
  EXPECT_TRUE( downloader->is_initialized() );
}

// ---------------------------------------------------------------------------
// NOAA parsing
// ---------------------------------------------------------------------------
TEST( CurrentWeatherDownloaderTest, ParseNoaaFeature )
{
  auto                     dir  = create_temp_dir();
  auto                     path = write_config( dir, kConfig123 );
  CurrentWeatherDownloader downloader( path );
  EXPECT_TRUE( downloader.parse_noaa( kNoaaFeature, 38.8977, -77.0365 ) );
  EXPECT_EQ( downloader.get_current().source, "noaa" );
  EXPECT_TRUE( downloader.get_current().valid );
  ASSERT_TRUE( downloader.get_current().temperature_c.has_value() );
  EXPECT_NEAR( *downloader.get_current().temperature_c, 6.7, 0.01 );
  ASSERT_TRUE( downloader.get_current().apparent_temperature_c.has_value() );
  EXPECT_NEAR( *downloader.get_current().apparent_temperature_c, 4.1707, 0.01 ); // NWS windChill (degC)
  ASSERT_TRUE( downloader.get_current().relative_humidity_pct.has_value() );
  EXPECT_NEAR( *downloader.get_current().relative_humidity_pct, 72.9984, 0.01 );
  ASSERT_TRUE( downloader.get_current().wind_speed_kmh.has_value() );
  EXPECT_NEAR( *downloader.get_current().wind_speed_kmh, 12.96, 0.01 );
  ASSERT_TRUE( downloader.get_current().wind_direction_deg.has_value() );
  EXPECT_NEAR( *downloader.get_current().wind_direction_deg, 330.0, 0.01 );
  ASSERT_FALSE( downloader.get_current().wind_gusts_kmh.has_value() );
  ASSERT_TRUE( downloader.get_current().air_pressure_pa.has_value() );
  EXPECT_NEAR( *downloader.get_current().air_pressure_pa, 101325.0, 0.01 );
  ASSERT_TRUE( downloader.get_current().visibility_m.has_value() );
  EXPECT_NEAR( *downloader.get_current().visibility_m, 11270.0, 0.01 );
  ASSERT_FALSE( downloader.get_current().precipitation_mm_h.has_value() );
  EXPECT_EQ( downloader.get_current().weather_description, "Light Drizzle" );
}

TEST( CurrentWeatherDownloaderTest, ParseNoaaFeatureCollection )
{
  auto                     dir  = create_temp_dir();
  auto                     path = write_config( dir, kConfig123 );
  CurrentWeatherDownloader downloader( path );
  EXPECT_TRUE( downloader.parse_noaa( kNoaaFeatureCollection, 50.0, 8.0 ) );
  EXPECT_EQ( downloader.get_current().source, "noaa" );
  ASSERT_TRUE( downloader.get_current().temperature_c.has_value() );
  EXPECT_NEAR( *downloader.get_current().temperature_c, 19.85, 0.01 );
  ASSERT_TRUE( downloader.get_current().wind_speed_kmh.has_value() );
  EXPECT_NEAR( *downloader.get_current().wind_speed_kmh, 10.0, 0.01 );
  ASSERT_TRUE( downloader.get_current().wind_gusts_kmh.has_value() );
  EXPECT_NEAR( *downloader.get_current().wind_gusts_kmh, 15.0, 0.01 );
  EXPECT_EQ( downloader.get_current().weather_description, "" );
}

TEST( CurrentWeatherDownloaderTest, ParseNoaaWithoutWeatherArray )
{
  auto                     dir  = create_temp_dir();
  auto                     path = write_config( dir, kConfig123 );
  CurrentWeatherDownloader downloader( path );
  EXPECT_TRUE( downloader.parse_noaa( kNoaaNoWeather, 50.0, 8.0 ) );
  ASSERT_TRUE( downloader.get_current().temperature_c.has_value() );
  EXPECT_NEAR( *downloader.get_current().temperature_c, 19.85, 0.01 );
  ASSERT_TRUE( downloader.get_current().wind_speed_kmh.has_value() );
  EXPECT_NEAR( *downloader.get_current().wind_speed_kmh, 10.0, 0.01 );
  EXPECT_EQ( downloader.get_current().weather_description, "" );
}

TEST( CurrentWeatherDownloaderTest, ParseNoaaMalformedJson )
{
  auto                     dir  = create_temp_dir();
  auto                     path = write_config( dir, kConfig123 );
  CurrentWeatherDownloader downloader( path );
  EXPECT_FALSE( downloader.parse_noaa( "{ this is not json", 50.0, 8.0 ) );
}

// ---------------------------------------------------------------------------
// Bright Sky / DWD parsing
// ---------------------------------------------------------------------------
TEST( CurrentWeatherDownloaderTest, ParseDwdSingleObject )
{
  auto                     dir  = create_temp_dir();
  auto                     path = write_config( dir, kConfig123 );
  CurrentWeatherDownloader downloader( path );
  EXPECT_TRUE( downloader.parse_dwd( kBrightSky, 52.52, 13.405 ) );
  EXPECT_EQ( downloader.get_current().source, "dwd" );
  EXPECT_TRUE( downloader.get_current().valid );
  // Bright Sky values are read from the single `weather` object.
  ASSERT_TRUE( downloader.get_current().temperature_c.has_value() );
  EXPECT_NEAR( *downloader.get_current().temperature_c, 4.1, 0.01 );
  ASSERT_TRUE( downloader.get_current().relative_humidity_pct.has_value() );
  EXPECT_NEAR( *downloader.get_current().relative_humidity_pct, 80.0, 0.01 );
  ASSERT_TRUE( downloader.get_current().wind_speed_kmh.has_value() );
  EXPECT_NEAR( *downloader.get_current().wind_speed_kmh, 22.0, 0.01 );
  ASSERT_TRUE( downloader.get_current().wind_direction_deg.has_value() );
  EXPECT_NEAR( *downloader.get_current().wind_direction_deg, 250.0, 0.01 );
  ASSERT_TRUE( downloader.get_current().wind_gusts_kmh.has_value() );
  EXPECT_NEAR( *downloader.get_current().wind_gusts_kmh, 32.0, 0.01 );
  ASSERT_TRUE( downloader.get_current().cloud_cover_pct.has_value() );
  EXPECT_NEAR( *downloader.get_current().cloud_cover_pct, 90.0, 0.01 );
  ASSERT_TRUE( downloader.get_current().precipitation_mm_h.has_value() );
  EXPECT_NEAR( *downloader.get_current().precipitation_mm_h, 0.0, 0.01 );
  ASSERT_TRUE( downloader.get_current().visibility_m.has_value() );
  EXPECT_NEAR( *downloader.get_current().visibility_m, 10000.0, 0.01 ); // 10.0 km -> 10000 m
  ASSERT_TRUE( downloader.get_current().air_pressure_pa.has_value() );
  EXPECT_NEAR( *downloader.get_current().air_pressure_pa, 101470.0, 1.0 ); // 1014.7 hPa -> Pa
  EXPECT_EQ( downloader.get_current().weather_description, "Now" );
  EXPECT_GT( downloader.get_current().observed_time_unix, 0.0 ); // parsed from weather.timestamp
}

TEST( CurrentWeatherDownloaderTest, ParseDwdFallbackToIcon )
{
  auto                     dir  = create_temp_dir();
  auto                     path = write_config( dir, kConfig123 );
  CurrentWeatherDownloader downloader( path );
  EXPECT_TRUE( downloader.parse_dwd( kBrightSkyReversed, 52.52, 13.405 ) );
  // No `condition` -> falls back to `icon`
  EXPECT_EQ( downloader.get_current().weather_description, "icon_a" );
}

TEST( CurrentWeatherDownloaderTest, ParseDwdTwoSources )
{
  auto                     dir  = create_temp_dir();
  auto                     path = write_config( dir, kConfig123 );
  CurrentWeatherDownloader downloader( path );
  EXPECT_TRUE( downloader.parse_dwd( kBrightSkyTwoSources, 52.52, 13.405 ) );
  EXPECT_EQ( downloader.get_current().source, "dwd" );
  EXPECT_TRUE( downloader.get_current().valid );
  ASSERT_TRUE( downloader.get_current().temperature_c.has_value() );
  EXPECT_NEAR( *downloader.get_current().temperature_c, 3.0, 0.01 );
  ASSERT_TRUE( downloader.get_current().relative_humidity_pct.has_value() );
  EXPECT_NEAR( *downloader.get_current().relative_humidity_pct, 70.0, 0.01 );
  ASSERT_TRUE( downloader.get_current().wind_speed_kmh.has_value() );
  EXPECT_NEAR( *downloader.get_current().wind_speed_kmh, 15.0, 0.01 );
  ASSERT_TRUE( downloader.get_current().wind_direction_deg.has_value() );
  EXPECT_NEAR( *downloader.get_current().wind_direction_deg, 200.0, 0.01 );
  ASSERT_FALSE( downloader.get_current().wind_gusts_kmh.has_value() );
  ASSERT_FALSE( downloader.get_current().visibility_m.has_value() );
  EXPECT_EQ( downloader.get_current().weather_description, "Mixed" );
}

TEST( CurrentWeatherDownloaderTest, ParseDwdNoWeatherKey )
{
  auto                     dir  = create_temp_dir();
  auto                     path = write_config( dir, kConfig123 );
  CurrentWeatherDownloader downloader( path );
  EXPECT_FALSE( downloader.parse_dwd( kBrightSkyEmpty, 52.52, 13.405 ) );
}

TEST( CurrentWeatherDownloaderTest, ParseDwdMalformedJson )
{
  auto                     dir  = create_temp_dir();
  auto                     path = write_config( dir, kConfig123 );
  CurrentWeatherDownloader downloader( path );
  EXPECT_FALSE( downloader.parse_dwd( "not json", 52.52, 13.405 ) );
}

// ---------------------------------------------------------------------------
// Open-Meteo parsing
// ---------------------------------------------------------------------------
TEST( CurrentWeatherDownloaderTest, ParseOpenMeteoCurrent )
{
  auto                     dir  = create_temp_dir();
  auto                     path = write_config( dir, kConfig123 );
  CurrentWeatherDownloader downloader( path );
  EXPECT_TRUE( downloader.parse_open_meteo( kOpenMeteo, 52.52, 13.405 ) );
  EXPECT_EQ( downloader.get_current().source, "open_meteo" );
  EXPECT_TRUE( downloader.get_current().valid );
  ASSERT_TRUE( downloader.get_current().temperature_c.has_value() );
  EXPECT_NEAR( *downloader.get_current().temperature_c, 9.0, 0.01 );
  ASSERT_TRUE( downloader.get_current().relative_humidity_pct.has_value() );
  EXPECT_NEAR( *downloader.get_current().relative_humidity_pct, 68.0, 0.01 );
  ASSERT_TRUE( downloader.get_current().air_pressure_pa.has_value() );
  EXPECT_NEAR( *downloader.get_current().air_pressure_pa, 100500.0, 0.01 ); // 1005.0 hPa -> 100500 Pa
  ASSERT_TRUE( downloader.get_current().wind_speed_kmh.has_value() );
  EXPECT_NEAR( *downloader.get_current().wind_speed_kmh, 20.0, 0.01 );
  ASSERT_TRUE( downloader.get_current().wind_direction_deg.has_value() );
  EXPECT_NEAR( *downloader.get_current().wind_direction_deg, 250.0, 0.01 );
  ASSERT_TRUE( downloader.get_current().wind_gusts_kmh.has_value() );
  EXPECT_NEAR( *downloader.get_current().wind_gusts_kmh, 30.0, 0.01 );
  ASSERT_TRUE( downloader.get_current().cloud_cover_pct.has_value() );
  EXPECT_NEAR( *downloader.get_current().cloud_cover_pct, 75.0, 0.01 );
  ASSERT_TRUE( downloader.get_current().precipitation_mm_h.has_value() );
  EXPECT_NEAR( *downloader.get_current().precipitation_mm_h, 0.0, 0.01 );
  ASSERT_TRUE( downloader.get_current().visibility_m.has_value() );
  EXPECT_NEAR( *downloader.get_current().visibility_m, 16000.0, 0.01 );
  EXPECT_EQ( downloader.get_current().weather_description, "Overcast" ); // WMO code 3
  EXPECT_GT( downloader.get_current().observed_time_unix, 0.0 );
}

TEST( CurrentWeatherDownloaderTest, ParseOpenMeteoMissingCurrent )
{
  auto                     dir  = create_temp_dir();
  auto                     path = write_config( dir, kConfig123 );
  CurrentWeatherDownloader downloader( path );
  EXPECT_FALSE( downloader.parse_open_meteo( kOpenMeteoNoCurrent, 52.52, 13.405 ) );
}

TEST( CurrentWeatherDownloaderTest, ParseOpenMeteoMalformedJson )
{
  auto                     dir  = create_temp_dir();
  auto                     path = write_config( dir, kConfig123 );
  CurrentWeatherDownloader downloader( path );
  EXPECT_FALSE( downloader.parse_open_meteo( "{ broken", 52.52, 13.405 ) );
}

// ---------------------------------------------------------------------------
// Unload / serialize round-trip
// ---------------------------------------------------------------------------
TEST( CurrentWeatherDownloaderTest, UnloadResetsState )
{
  auto                     dir  = create_temp_dir();
  auto                     path = write_config( dir, kConfig123 );
  CurrentWeatherDownloader downloader( path );
  EXPECT_TRUE( downloader.parse_open_meteo( kOpenMeteo, 52.52, 13.405 ) );
  EXPECT_TRUE( downloader.get_current().valid );
  downloader.unload();
  EXPECT_TRUE( downloader.get_current().source.empty() );
  EXPECT_FALSE( downloader.get_current().valid );
  EXPECT_TRUE( downloader.get_json_data().empty() );
}

TEST( CurrentWeatherDownloaderTest, ToJsonHasLoggerKeys )
{
  auto                     dir  = create_temp_dir();
  auto                     path = write_config( dir, kConfig123 );
  CurrentWeatherDownloader downloader( path );
  downloader.parse_open_meteo( kOpenMeteo, 52.52, 13.405 );
  const auto& j = downloader.get_json_data();
  EXPECT_TRUE( j.contains( "source" ) );
  EXPECT_TRUE( j.contains( "fetch_time_unix" ) );
}

// ---------------------------------------------------------------------------
// build_source_chain()
// ---------------------------------------------------------------------------
TEST( CurrentWeatherDownloaderTest, BuildSourceChainDefaultOrder )
{
  auto                              dir  = create_temp_dir();
  auto                              path = write_config( dir, kConfig123 );
  const ConfigWeatherDataDownloader cfg( path );
  auto                              chain = cfg.build_source_chain();
  ASSERT_EQ( chain.size(), static_cast<std::size_t>( 3 ) );
  EXPECT_EQ( chain[0].first, "noaa" );
  EXPECT_EQ( chain[1].first, "dwd" );
  EXPECT_EQ( chain[2].first, "open_meteo" );
  EXPECT_EQ( chain[0].second.priority, 1 );
  EXPECT_EQ( chain[1].second.priority, 2 );
  EXPECT_EQ( chain[2].second.priority, 3 );
}

TEST( CurrentWeatherDownloaderTest, BuildSourceChainEqualPriorities )
{
  auto                              dir  = create_temp_dir();
  auto                              path = write_config( dir, kConfigDefaults );
  const ConfigWeatherDataDownloader cfg( path );
  auto                              chain = cfg.build_source_chain();
  ASSERT_EQ( chain.size(), static_cast<std::size_t>( 3 ) );
  EXPECT_EQ( chain[0].first, "noaa" );
  EXPECT_EQ( chain[1].first, "dwd" );
  EXPECT_EQ( chain[2].first, "open_meteo" );
}

TEST( CurrentWeatherDownloaderTest, BuildSourceChainCustomOrder )
{
  auto                              dir  = create_temp_dir();
  auto                              path = write_config( dir, kConfig321 );
  const ConfigWeatherDataDownloader cfg( path );
  auto                              chain = cfg.build_source_chain();
  ASSERT_EQ( chain.size(), static_cast<std::size_t>( 3 ) );
  EXPECT_EQ( chain[0].first, "dwd" );
  EXPECT_EQ( chain[1].first, "open_meteo" );
  EXPECT_EQ( chain[2].first, "noaa" );
}

TEST( CurrentWeatherDownloaderTest, BuildSourceChainFiltersDisabled )
{
  auto                              dir  = create_temp_dir();
  auto                              path = write_config( dir, kConfigNoaaDisabled );
  const ConfigWeatherDataDownloader cfg( path );
  auto                              chain = cfg.build_source_chain();
  ASSERT_EQ( chain.size(), static_cast<std::size_t>( 2 ) );
  EXPECT_EQ( chain[0].first, "dwd" );
  EXPECT_EQ( chain[1].first, "open_meteo" );
}

TEST( CurrentWeatherDownloaderTest, BuildSourceChainTieKeepsRegistryOrder )
{
  auto                              dir  = create_temp_dir();
  auto                              path = write_config( dir, kConfigTie );
  const ConfigWeatherDataDownloader cfg( path );
  auto                              chain = cfg.build_source_chain();
  ASSERT_EQ( chain.size(), static_cast<std::size_t>( 3 ) );
  EXPECT_EQ( chain[0].first, "open_meteo" ); // priority 1
  EXPECT_EQ( chain[1].first, "noaa" );       // tie at 2, registry order
  EXPECT_EQ( chain[2].first, "dwd" );
}

// ============================================================================
// 1. Valid time stamps (NOAA, Bright Sky, Open-Meteo)
// ============================================================================

TEST( ParseIsoTimestampTest, ValidUtcFormatsWithAndWithoutSeconds )
{
  // 2024-01-15 10:00:00 UTC = 1705312800
  constexpr std::time_t expected = 1705312800;

  // With seconds (NOAA, Bright Sky)
  EXPECT_EQ( CurrentWeatherDownloader::parse_iso_timestamp( "2024-01-15T10:00:00Z" ), expected );
  EXPECT_EQ( CurrentWeatherDownloader::parse_iso_timestamp( "2024-01-15t10:00:00z" ), expected );
  EXPECT_EQ( CurrentWeatherDownloader::parse_iso_timestamp( "2024-01-15T10:00:00+00:00" ), expected );
  EXPECT_EQ( CurrentWeatherDownloader::parse_iso_timestamp( "2024-01-15T10:00:00-00:00" ), expected );
  EXPECT_EQ( CurrentWeatherDownloader::parse_iso_timestamp( "2024-01-15T10:00:00" ), expected );

  // Without seconds (Open-Meteo current & hourly)
  EXPECT_EQ( CurrentWeatherDownloader::parse_iso_timestamp( "2024-01-15T10:00" ), expected );
  EXPECT_EQ( CurrentWeatherDownloader::parse_iso_timestamp( "2024-01-15T10:00Z" ), expected );
  EXPECT_EQ( CurrentWeatherDownloader::parse_iso_timestamp( "2024-01-15T10:00+00:00" ), expected );
}

TEST( ParseIsoTimestampTest, ValidPositiveAndNegativeOffsets )
{
  constexpr std::time_t expected = 1705312800; // 2024-01-15 10:00:00 UTC

  EXPECT_EQ( CurrentWeatherDownloader::parse_iso_timestamp( "2024-01-15T12:00:00+02:00" ), expected );
  EXPECT_EQ( CurrentWeatherDownloader::parse_iso_timestamp( "2024-01-15T12:00+02:00" ), expected );
  EXPECT_EQ( CurrentWeatherDownloader::parse_iso_timestamp( "2024-01-15T05:00:00-05:00" ), expected );
  EXPECT_EQ( CurrentWeatherDownloader::parse_iso_timestamp( "2024-01-15T15:30:00+05:30" ), expected );
}

TEST( ParseIsoTimestampTest, OffsetCausingDayAndYearRollover )
{
  // 2024-01-01 01:00:00+03:00 -> 2023-12-31 22:00:00 UTC (1704060000)
  EXPECT_EQ( CurrentWeatherDownloader::parse_iso_timestamp( "2024-01-01T01:00:00+03:00" ), 1704060000 );

  // 2023-12-31 23:00:00-02:00 -> 2024-01-01 01:00:00 UTC (1704070800)
  EXPECT_EQ( CurrentWeatherDownloader::parse_iso_timestamp( "2023-12-31T23:00:00-02:00" ), 1704070800 );
}

TEST( ParseIsoTimestampTest, TrailingWhitespaceIsAllowed )
{
  constexpr std::time_t expected = 1705312800;

  EXPECT_EQ( CurrentWeatherDownloader::parse_iso_timestamp( "2024-01-15T10:00:00Z   " ), expected );
  EXPECT_EQ( CurrentWeatherDownloader::parse_iso_timestamp( "2024-01-15T10:00\n\t " ), expected );
}

TEST( ParseIsoTimestampTest, EpochAndLeapYears )
{
  EXPECT_EQ( CurrentWeatherDownloader::parse_iso_timestamp( "1970-01-01T00:00:00Z" ), 0 );
  EXPECT_EQ( CurrentWeatherDownloader::parse_iso_timestamp( "2024-02-29T12:00:00Z" ), 1709208000 );
  EXPECT_EQ( CurrentWeatherDownloader::parse_iso_timestamp( "2000-02-29T00:00:00Z" ), 951782400 );
  EXPECT_EQ( CurrentWeatherDownloader::parse_iso_timestamp( "2016-12-31T23:59:60Z" ), 1483228800 ); // Schaltsekunde
}

// ============================================================================
// 2. Invalid data, torn time of days & format errors
// ============================================================================

TEST( ParseIsoTimestampTest, InvalidCalendarDates )
{
  EXPECT_EQ( CurrentWeatherDownloader::parse_iso_timestamp( "2023-02-29T10:00:00Z" ), -1 );
  EXPECT_EQ( CurrentWeatherDownloader::parse_iso_timestamp( "1900-02-29T10:00:00Z" ), -1 );
  EXPECT_EQ( CurrentWeatherDownloader::parse_iso_timestamp( "2024-02-30T10:00:00Z" ), -1 );
  EXPECT_EQ( CurrentWeatherDownloader::parse_iso_timestamp( "2024-04-31T10:00:00Z" ), -1 );
  EXPECT_EQ( CurrentWeatherDownloader::parse_iso_timestamp( "2024-13-01T10:00:00Z" ), -1 );
  EXPECT_EQ( CurrentWeatherDownloader::parse_iso_timestamp( "2024-00-10T10:00:00Z" ), -1 );
  EXPECT_EQ( CurrentWeatherDownloader::parse_iso_timestamp( "2024-01-00T10:00:00Z" ), -1 );
}

TEST( ParseIsoTimestampTest, InvalidOrTruncatedTimes )
{
  EXPECT_EQ( CurrentWeatherDownloader::parse_iso_timestamp( "2024-01-15T24:00:00Z" ), -1 );
  EXPECT_EQ( CurrentWeatherDownloader::parse_iso_timestamp( "2024-01-15T10:60:00Z" ), -1 );
  EXPECT_EQ( CurrentWeatherDownloader::parse_iso_timestamp( "2024-01-15T10:00:61Z" ), -1 );

  // Torn time of days (can not easily by detected when using libstdc++, due to its "EOF-behaviour")
  EXPECT_EQ( CurrentWeatherDownloader::parse_iso_timestamp( "2024-01-15" ), -1 );         // Time of day is missing completely
  EXPECT_EQ( CurrentWeatherDownloader::parse_iso_timestamp( "2024-01-15T" ), -1 );        // Torn after 'T'
  EXPECT_EQ( CurrentWeatherDownloader::parse_iso_timestamp( "2024-01-15T14" ), -1 );      // Minutes are missing
  EXPECT_EQ( CurrentWeatherDownloader::parse_iso_timestamp( "2024-01-15T14:" ), -1 );     // Torn after colon
  EXPECT_EQ( CurrentWeatherDownloader::parse_iso_timestamp( "2024-01-15T14:00:" ), -1 );  // Seconds torn after colon
  EXPECT_EQ( CurrentWeatherDownloader::parse_iso_timestamp( "2024-01-15T14:00:Z" ), -1 ); // Colon without seconds before Z
}

TEST( ParseIsoTimestampTest, InvalidOffsets )
{
  EXPECT_EQ( CurrentWeatherDownloader::parse_iso_timestamp( "2024-01-15T10:00:00+24:00" ), -1 );
  EXPECT_EQ( CurrentWeatherDownloader::parse_iso_timestamp( "2024-01-15T10:00:00-25:00" ), -1 );
  EXPECT_EQ( CurrentWeatherDownloader::parse_iso_timestamp( "2024-01-15T10:00:00+02:60" ), -1 );
  EXPECT_EQ( CurrentWeatherDownloader::parse_iso_timestamp( "2024-01-15T10:00:00+" ), -1 );
  EXPECT_EQ( CurrentWeatherDownloader::parse_iso_timestamp( "2024-01-15T10:00:00-02" ), -1 );
  EXPECT_EQ( CurrentWeatherDownloader::parse_iso_timestamp( "2024-01-15T10:00:00+02:" ), -1 );
  EXPECT_EQ( CurrentWeatherDownloader::parse_iso_timestamp( "2024-01-15T10:00:00+0200" ), -1 );
}

TEST( ParseIsoTimestampTest, TrailingGarbageAndMalformedStrings )
{
  EXPECT_EQ( CurrentWeatherDownloader::parse_iso_timestamp( "" ), -1 );
  EXPECT_EQ( CurrentWeatherDownloader::parse_iso_timestamp( "kein-datum" ), -1 );
  EXPECT_EQ( CurrentWeatherDownloader::parse_iso_timestamp( "2024-01-15 10:00:00Z" ), -1 );
  EXPECT_EQ( CurrentWeatherDownloader::parse_iso_timestamp( "2024-01-15T10:00:00X" ), -1 );
  EXPECT_EQ( CurrentWeatherDownloader::parse_iso_timestamp( "2024-01-15T10:00:00Zfoo" ), -1 );
  EXPECT_EQ( CurrentWeatherDownloader::parse_iso_timestamp( "2024-01-15T10:00:00+02:00bar" ), -1 );
  EXPECT_EQ( CurrentWeatherDownloader::parse_iso_timestamp( "2024-01-15T10:00:00.123Z" ), -1 );
}

} // namespace tridap
} // namespace adore
