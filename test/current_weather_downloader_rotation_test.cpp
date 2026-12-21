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

//
// Tests for the NOAA station-rotation validity check:
//   CurrentWeatherDownloader::noaa_observation_is_valid(properties, now)
//
// These cover the selection rules that fetch_noaa() relies on when iterating the
// list of observation stations:
//
//   * freshness     : observationTime (fallback generatedAt) older than 90 min
//                     (5400 s) at `now` => rejected
//   * required base : temperature, relativeHumidity, windSpeed,
//                     windDirection, visibility, textDescription must each be
//                     present and non-null => otherwise rejected
//   * pressure (OR) : EITHER barometricPressure OR seaLevelPressure is enough;
//                     only rejected when BOTH are missing
//   * windGust      : null is allowed (calm weather) => never rejected
//
// Every rule is exercised individually so a change to one criterion cannot mask
// a regression in another.

#include <gtest/gtest.h>

#include <cstdio>
#include <ctime>
#include <string>

#include "adore_tridap/current_weather_downloader.hpp"

#include <nlohmann/json.hpp>

namespace
{
using namespace adore::tridap;
using Json = nlohmann::json;

// --- portable UTC epoch + ISO-8601 ('+00:00') helpers ---------------------

// Days since 1970-01-01 for a proleptic Gregorian date (Howard Hinnant).
static long
kDaysSinceEpoch( const int y, const int m, const int d )
{
  int yy = y;
  if( m <= 2 )
  {
    --yy;
  }
  const int      era = ( yy >= 0 ? yy : yy - 399 ) / 400;
  const unsigned yoe = static_cast<unsigned>( yy - era * 400 );
  const unsigned doy = ( 153u * ( m + ( m > 2 ? -3 : 9 ) ) + 2u ) / 5u + d - 1u;
  const unsigned doe = yoe * 365u + yoe / 4u - yoe / 100u + doy;
  return static_cast<long>( era ) * 146097 + static_cast<long>( doe ) - 719468;
}

// Wall-clock time of a UTC broken-down date as std::time_t.
static std::time_t
kEpochUtc( const int Y, const int mo, const int d, const int h, const int mi, const int s )
{
  return kDaysSinceEpoch( Y, mo, d ) * 86400 + static_cast<std::time_t>( h ) * 3600 + static_cast<std::time_t>( mi ) * 60
       + static_cast<std::time_t>( s );
}

// ISO-8601 string with an explicit '+00:00' offset, matching the NOAA fixtures.
static std::string
kIso( const int Y, const int mo, const int d, const int h, const int mi, const int s )
{
  char buf[32];
  std::snprintf( buf, sizeof( buf ), "%04d-%02d-%02dT%02d:%02d:%02d+00:00", Y, mo, d, h, mi, s );
  return std::string( buf );
}

// Value object of the form used by NOAA payloads: { "value": <d> }.
static Json
val( double d )
{
  Json o;
  o["value"] = d;
  return o;
}

static Json
nullval()
{
  Json o;
  o["value"] = nullptr;
  return o;
}

constexpr int     kY          = 2024;
constexpr int     kM          = 1;
constexpr int     kD          = 15;
const std::time_t kObsInstant = kEpochUtc( kY, kM, kD, 10, 0, 0 ); // 2024-01-15 10:00:00Z

// A complete, fresh observation `properties` object (OGC value-object form).
Json
kProps( const std::string& observationTime, const bool withSeaLevelPressure = false )
{
  Json j;
  j["observationTime"]    = observationTime;
  j["temperature"]        = val( 6.7 );
  j["relativeHumidity"]   = val( 73.0 );
  j["dewpoint"]           = val( 1.5 );
  j["windSpeed"]          = val( 12.96 );
  j["windDirection"]      = val( 330.0 );
  j["windGust"]           = nullval(); // calm weather -> must never cause a rejection
  j["visibility"]         = val( 11270.0 );
  j["textDescription"]    = "Light Drizzle";
  j["barometricPressure"] = val( 101325.0 );
  if( withSeaLevelPressure )
  {
    j["seaLevelPressure"] = val( 101325.0 );
  }
  return j;
}

// Reference 'now' at a given UTC time on the same day.
std::time_t
kNowAt( const int h, const int mi, const int s )
{
  return kEpochUtc( kY, kM, kD, h, mi, s );
}

} // namespace

TEST( CurrentWeatherDownloaderRotation, ValidObservationIsAccepted )
{
  const auto props = kProps( kIso( kY, kM, kD, 10, 0, 0 ) );
  EXPECT_TRUE( CurrentWeatherDownloader::noaa_observation_is_valid( props, kNowAt( 10, 1, 0 ) ) ); // 60 s old
}

TEST( CurrentWeatherDownloaderRotation, NullTemperatureIsRejected )
{
  auto props = kProps( kIso( kY, kM, kD, 10, 0, 0 ) );
  props.erase( "temperature" );
  EXPECT_FALSE( CurrentWeatherDownloader::noaa_observation_is_valid( props, kNowAt( 10, 1, 0 ) ) );
}

TEST( CurrentWeatherDownloaderRotation, ExplicitNullTemperatureIsRejected )
{
  auto props           = kProps( kIso( kY, kM, kD, 10, 0, 0 ) );
  props["temperature"] = nullval();
  EXPECT_FALSE( CurrentWeatherDownloader::noaa_observation_is_valid( props, kNowAt( 10, 1, 0 ) ) );
}

TEST( CurrentWeatherDownloaderRotation, NullRelativeHumidityIsRejected )
{
  auto props = kProps( kIso( kY, kM, kD, 10, 0, 0 ) );
  props.erase( "relativeHumidity" );
  EXPECT_FALSE( CurrentWeatherDownloader::noaa_observation_is_valid( props, kNowAt( 10, 1, 0 ) ) );
}

TEST( CurrentWeatherDownloaderRotation, NullDewpointIsAccepted )
{
  auto props = kProps( kIso( kY, kM, kD, 10, 0, 0 ) );
  props.erase( "dewpoint" );
  EXPECT_TRUE( CurrentWeatherDownloader::noaa_observation_is_valid( props, kNowAt( 10, 1, 0 ) ) );
}

TEST( CurrentWeatherDownloaderRotation, NullWindSpeedIsRejected )
{
  auto props = kProps( kIso( kY, kM, kD, 10, 0, 0 ) );
  props.erase( "windSpeed" );
  EXPECT_FALSE( CurrentWeatherDownloader::noaa_observation_is_valid( props, kNowAt( 10, 1, 0 ) ) );
}

TEST( CurrentWeatherDownloaderRotation, NullWindDirectionIsRejected )
{
  auto props = kProps( kIso( kY, kM, kD, 10, 0, 0 ) );
  props.erase( "windDirection" );
  EXPECT_FALSE( CurrentWeatherDownloader::noaa_observation_is_valid( props, kNowAt( 10, 1, 0 ) ) );
}

TEST( CurrentWeatherDownloaderRotation, NullVisibilityIsRejected )
{
  auto props = kProps( kIso( kY, kM, kD, 10, 0, 0 ) );
  props.erase( "visibility" );
  EXPECT_FALSE( CurrentWeatherDownloader::noaa_observation_is_valid( props, kNowAt( 10, 1, 0 ) ) );
}

TEST( CurrentWeatherDownloaderRotation, NullTextDescriptionIsRejected )
{
  auto props = kProps( kIso( kY, kM, kD, 10, 0, 0 ) );
  props.erase( "textDescription" );
  EXPECT_FALSE( CurrentWeatherDownloader::noaa_observation_is_valid( props, kNowAt( 10, 1, 0 ) ) );
}

TEST( CurrentWeatherDownloaderRotation, NullWindGustIsAccepted )
{
  auto props        = kProps( kIso( kY, kM, kD, 10, 0, 0 ) );
  props["windGust"] = nullval(); // explicit calm-weather null
  EXPECT_TRUE( CurrentWeatherDownloader::noaa_observation_is_valid( props, kNowAt( 10, 1, 0 ) ) );
}

// ---- pressure: OR-logic (either member sufficient) ------------------------

TEST( CurrentWeatherDownloaderRotation, BarometricPressureOnlyIsAccepted )
{
  EXPECT_TRUE( CurrentWeatherDownloader::noaa_observation_is_valid( kProps( kIso( kY, kM, kD, 10, 0, 0 ), false ), kNowAt( 10, 1, 0 ) ) );
}

TEST( CurrentWeatherDownloaderRotation, SeaLevelPressureOnlyIsAccepted )
{
  auto props = kProps( kIso( kY, kM, kD, 10, 0, 0 ), true );
  props.erase( "barometricPressure" );
  EXPECT_TRUE( CurrentWeatherDownloader::noaa_observation_is_valid( props, kNowAt( 10, 1, 0 ) ) );
}

TEST( CurrentWeatherDownloaderRotation, BothPressuresMissingIsRejected )
{
  auto props = kProps( kIso( kY, kM, kD, 10, 0, 0 ), false );
  props.erase( "barometricPressure" );
  EXPECT_FALSE( CurrentWeatherDownloader::noaa_observation_is_valid( props, kNowAt( 10, 1, 0 ) ) );
}

// ---- freshness / staleness ------------------------------------------------

TEST( CurrentWeatherDownloaderRotation, FreshObservationIsAccepted )
{
  EXPECT_TRUE( CurrentWeatherDownloader::noaa_observation_is_valid( kProps( kIso( kY, kM, kD, 10, 0, 0 ) ), kNowAt( 10, 1, 0 ) ) );
}

TEST( CurrentWeatherDownloaderRotation, Exactly90MinutesBoundaryIsAccepted )
{
  // age == 5400 s exactly -> not strictly greater -> accepted
  EXPECT_TRUE( CurrentWeatherDownloader::noaa_observation_is_valid( kProps( kIso( kY, kM, kD, 10, 0, 0 ) ), kNowAt( 11, 30, 0 ) ) );
}

TEST( CurrentWeatherDownloaderRotation, JustOver90MinutesIsRejected )
{
  // age == 5401 s -> rejected
  EXPECT_FALSE( CurrentWeatherDownloader::noaa_observation_is_valid( kProps( kIso( kY, kM, kD, 10, 0, 0 ) ), kNowAt( 11, 30, 1 ) ) );
}

TEST( CurrentWeatherDownloaderRotation, ClearlyStaleObservationIsRejected )
{
  EXPECT_FALSE( CurrentWeatherDownloader::noaa_observation_is_valid( kProps( kIso( kY, kM, kD, 10, 0, 0 ) ), kNowAt( 12, 30, 0 ) ) );
}

TEST( CurrentWeatherDownloaderRotation, GeneratedAtUsedWhenNoObservationTime )
{
  auto props = kProps( kIso( kY, kM, kD, 10, 0, 0 ) );
  props.erase( "observationTime" );
  props["generatedAt"] = kIso( kY, kM, kD, 10, 0, 0 );
  EXPECT_TRUE( CurrentWeatherDownloader::noaa_observation_is_valid( props, kNowAt( 10, 1, 0 ) ) );
}

TEST( CurrentWeatherDownloaderRotation, StaleGeneratedAtIsRejected )
{
  auto props = kProps( kIso( kY, kM, kD, 10, 0, 0 ) );
  props.erase( "observationTime" );
  props["generatedAt"] = kIso( kY, kM, kD, 8, 30, 0 ); // 150 min before now
  EXPECT_FALSE( CurrentWeatherDownloader::noaa_observation_is_valid( props, kNowAt( 10, 1, 0 ) ) );
}

// ---- malformed input ------------------------------------------------------

TEST( CurrentWeatherDownloaderRotation, NonObjectPropertiesIsRejected )
{
  Json j = nlohmann::json::array();
  EXPECT_FALSE( CurrentWeatherDownloader::noaa_observation_is_valid( j, kNowAt( 10, 1, 0 ) ) );
}

TEST( CurrentWeatherDownloaderRotation, EmptyPropertiesIsRejected )
{
  EXPECT_FALSE( CurrentWeatherDownloader::noaa_observation_is_valid( nlohmann::json::object(), kNowAt( 10, 1, 0 ) ) );
}
