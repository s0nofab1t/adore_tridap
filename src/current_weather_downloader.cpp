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

#include <cmath>

#include <algorithm>
#include <array>
#include <chrono>
#include <climits>
#include <cstdlib>
#include <ctime>
#include <iomanip>
#include <iostream>
#include <limits>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "adore_tridap/json_helpers.hpp"
#include "adore_tridap/wmo_code.hpp"

namespace adore
{
namespace tridap
{
namespace
{

// Reads a numeric member (returns default if missing or non-number)
std::optional<double>
jnum( const nlohmann::json& j, const char* key, const std::optional<double> def = std::nullopt )
{
  const auto it = j.find( key );
  return ( it != j.end() && it->is_number() ) ? it->get<double>() : def;
}

// Reads a string member (returns default if missing or non-string)
std::string
jstr( const nlohmann::json& j, const char* key, const std::string& def )
{
  const auto it = j.find( key );
  return ( it != j.end() && it->is_string() ) ? it->get<std::string>() : def;
}

// Returns the member `key` of `j`, or a shared null JSON object when the key is
// absent. Lets the helpers below operate on possibly-missing members without
// inserting bogus entries into a const payload
const nlohmann::json&
member( const nlohmann::json& j, const char* key )
{
  static const nlohmann::json null_json;
  return j.contains( key ) ? j.at( key ) : null_json;
}

// True when `obj` exists as a member whose value is a present, non-null number
// (either wrapped in a NOAA value object or as a bare legacy number)
bool
prop_exists_nonnull( const nlohmann::json& obj )
{
  return ( obj.is_object() && obj.contains( "value" ) && obj["value"].is_number() ) || obj.is_number();
}

// True when property can be extracted successfully
bool
extract_feature_properties( const nlohmann::json& data, nlohmann::json& props )
{
  // Accept either a FeatureCollection (most common) or a single Feature
  if( data.contains( "features" ) && data["features"].is_array() && !data["features"].empty()
      && data["features"][0].contains( "properties" ) && data["features"][0]["properties"].is_object() )
  {
    props = data["features"][0]["properties"];
    return true;
  }
  else if( data.contains( "type" ) && data["type"].is_string() && data["type"] == "Feature" && data.contains( "properties" )
           && data["properties"].is_object() )
  {
    props = data["properties"];
    return true;
  }

  return false;
}

// Reads a numeric "value" from a NOAA "value object" such as
//   { "value": 12.5, "unitCode": "wmoUnit:degC", "qualityControl": "V" }
// Normalizes WMO/NOAA unitCodes into the struct's canonical SI/metric units:
//   - temperature:   degC
//   - wind speed:    km/h
//   - visibility:    m
//   - air pressure:  Pa
//   - humidity/dir:  percent / degrees (passthrough)
// Returns std::optnull when missing or not a number. Also accepts a bare number for
// robustness against legacy payloads
std::optional<double>
prop_value( const nlohmann::json& obj )
{
  if( obj.is_object() && obj.contains( "value" ) && obj["value"].is_number() )
  {
    const double val = obj["value"].get<double>();

    if( obj.contains( "unitCode" ) && obj["unitCode"].is_string() )
    {
      std::string_view unit = obj["unitCode"].get<std::string_view>();
      if( unit.rfind( "wmoUnit:", 0 ) == 0 )
      {
        unit.remove_prefix( 8 );
      }
      else if( unit.rfind( "unit:", 0 ) == 0 )
      {
        unit.remove_prefix( 5 );
      }

      // Temperature -> degC
      if( unit == "degF" )
      {
        return ( val - 32.0 ) * ( 5.0 / 9.0 );
      }
      if( unit == "K" )
      {
        return val - 273.15;
      }

      // Wind speed -> km/h
      if( unit == "m_s-1" )
      {
        return val * 3.6;
      }
      if( unit == "kt" )
      {
        return val * 1.852;
      }
      if( unit == "mi_h-1" )
      {
        return val * 1.609344;
      }

      // Visibility -> m
      if( unit == "km" )
      {
        return val * 1000.0;
      }
      if( unit == "mi" )
      {
        return val * 1609.344;
      }
      if( unit == "ft" || unit == "[ft_i]" )
      {
        return val * 0.3048;
      }

      // Air pressure -> Pa
      if( unit == "hPa" || unit == "mbar" )
      {
        return val * 100.0;
      }
      if( unit == "inHg" || unit == "[in_i'Hg]" )
      {
        return val * 3386.38866667;
      }
      return val; // does not need scaling
    }

    return std::nullopt; // unknown
  }

  if( obj.is_number() ) // legacy fallback
  {
    return obj.get<double>();
  }

  return std::nullopt;
}

// Computes the official NWS Heat Index in degrees Celsius.
// Uses the Steadman initial approximation first and switches to the full
// Rothfusz regression (with NWS dry/humid adjustments) when the average
// reaches at least 80 degF (~26.7 degC)
std::optional<double>
heat_index( const double temperature_c, const double relative_humidity_pct )
{
  if( !std::isfinite( temperature_c ) || !std::isfinite( relative_humidity_pct ) )
  {
    return std::nullopt;
  }

  const double t_f = temperature_c * 9.0 / 5.0 + 32.0;
  const double rh  = std::min( 100.0, std::max( 0.0, relative_humidity_pct ) );

  // 1. Steadman initial formula
  double hi = 0.5 * ( t_f + 61.0 + ( t_f - 68.0 ) * 1.2 + rh * 0.094 );

  // 2. Full Rothfusz regression when mean temperature >= 80 degF
  if( 0.5 * ( hi + t_f ) >= 80.0 )
  {
    hi = -42.379 + 2.04901523 * t_f + 10.14333127 * rh - 0.22475541 * t_f * rh - 0.00683783 * t_f * t_f - 0.05481717 * rh * rh
       + 0.00122874 * t_f * t_f * rh + 0.00085282 * t_f * rh * rh - 0.00000199 * t_f * t_f * rh * rh;

    if( rh < 13.0 && t_f >= 80.0 && t_f <= 112.0 )
    {
      hi -= ( ( 13.0 - rh ) / 4.0 ) * std::sqrt( ( 17.0 - std::abs( t_f - 95.0 ) ) / 17.0 );
    }
    else if( rh > 85.0 && t_f >= 80.0 && t_f <= 87.0 )
    {
      hi += ( ( rh - 85.0 ) / 10.0 ) * ( ( 87.0 - t_f ) / 5.0 );
    }
  }

  return std::isfinite( hi ) ? std::optional<double>( ( hi - 32.0 ) * 5.0 / 9.0 ) : std::nullopt;
}

// NOAA observation carries both windChill (cold) and heatIndex (warm). Use
// whichever is populated; otherwise derive apparent temperature from the
// standard NWS wind-chill / heat-index formulas
std::optional<double>
noaa_apparent_temperature( const nlohmann::json& p, std::optional<double> temperature_c )
{
  // NOAA observation carries both windChill (cold) and heatIndex (warm).
  // Use whichever is populated

  const auto& wc = member( p, "windChill" );
  if( prop_exists_nonnull( wc ) )
  {
    return prop_value( wc );
  }

  const auto& hi = member( p, "heatIndex" );
  if( prop_exists_nonnull( hi ) )
  {
    return prop_value( hi );
  }

  // The following calculations require a valid air temperature
  if( !temperature_c )
  {
    return std::nullopt;
  }

  const double temp_c = *temperature_c;

  const auto& ws = member( p, "windSpeed" );
  if( temp_c <= 10.0 && prop_exists_nonnull( ws ) )
  {
    const auto wind_speed_kmh = prop_value( ws );

    if( wind_speed_kmh && *wind_speed_kmh >= 4.8 )
    {
      const double vt = std::pow( *wind_speed_kmh, 0.16 );

      return 13.12 + 0.6215 * temp_c - 11.37 * vt + 0.3965 * temp_c * vt;
    }
  }

  const auto& rh_obj = member( p, "relativeHumidity" );
  if( temp_c >= 26.67 && prop_exists_nonnull( rh_obj ) )
  {
    const auto rh = prop_value( rh_obj );

    if( rh )
    {
      return heat_index( temp_c, *rh );
    }
  }

  return temperature_c;
}

// Reads a NOAA precipitation value object and converts it to millimeters
// Returns std::nullopt if the value or unit is invalid or unavailable
std::optional<double>
precip_mm( const nlohmann::json& obj )
{
  double val = 0.0;

  if( obj.is_object() && obj.contains( "value" ) && obj["value"].is_number() )
  {
    val = obj["value"].get<double>();
  }
  else if( obj.is_number() )
  {
    val = obj.get<double>();
  }
  else
  {
    return std::nullopt;
  }

  if( !std::isfinite( val ) )
  {
    return std::nullopt;
  }

  // Missing unit: assume millimeters for backward compatibility
  if( !obj.is_object() || !obj.contains( "unitCode" ) || obj["unitCode"].is_null() )
  {
    return val;
  }

  if( !obj["unitCode"].is_string() )
  {
    return std::nullopt;
  }

  const std::string& unit_code = obj["unitCode"].get_ref<const std::string&>();

  std::string_view unit = unit_code;

  if( unit.rfind( "wmoUnit:", 0 ) == 0 )
  {
    unit.remove_prefix( 8 );
  }
  else if( unit.rfind( "unit:", 0 ) == 0 )
  {
    unit.remove_prefix( 5 );
  }

  if( unit == "m" )
  {
    return val * 1000.0;
  }
  if( unit == "cm" )
  {
    return val * 10.0;
  }
  if( unit == "mm" )
  {
    return val;
  }
  if( unit == "in" || unit == "[in_i]" )
  {
    return val * 25.4;
  }

  // Unknown unit
  return std::nullopt;
}

// Reads precipitation observations and estimates the average precipitation
// rate in mm/h
//
// Priority:
//   1. Last-hour accumulation.
//   2. Last-three-hours accumulation.
//   3. Last-six-hours accumulation.
//   4. Legacy precipitation.rate (assumed mm/h)
//
// Multi-hour accumulations represent average rates over their respective
// accumulation periods, not instantaneous precipitation rates
//
// Returns:
//   - A non-negative rate in mm/h when a usable observation is available
//   - 0.0 for a valid dry observation
//   - std::nullopt when no usable observation is available
std::optional<double>
precipitation_rate_mm_h( const nlohmann::json& p )
{
  // 1. Prefer one-hour accumulations
  for( const char* const key : { "precipitationLastHour", "precipitationLast1Hour" } )
  {
    if( const auto mm = precip_mm( member( p, key ) ) )
    {
      return std::max( 0.0, *mm );
    }
  }

  // 2. Fall back to multi-hour accumulations
  static const char* const buckets[] = { "precipitationLast3Hours", "precipitationLast6Hours" };

  static const double scale[] = { 1.0 / 3.0, 1.0 / 6.0 };

  for( int i = 0; i < 2; ++i )
  {
    if( const auto mm = precip_mm( member( p, buckets[i] ) ) )
    {
      return std::max( 0.0, *mm * scale[i] );
    }
  }

  // // 3. Legacy: { "precipitation": { "rate": X } }
  // // Assumed to already be expressed in mm/h
  // const nlohmann::json& precip = member( p, "precipitation" );

  // if( precip.is_object() && precip.contains( "rate" ) && precip["rate"].is_number() )
  // {
  //   const double rate = precip["rate"].get<double>();

  //   if( std::isfinite( rate ) )
  //   {
  //     return std::max( 0.0, rate );
  //   }
  // }

  return std::nullopt;
}

// Human-readable condition: prefer the server-provided textDescription, then
// reconstruct from presentWeather, and finally fall back to a weather array
std::string
weather_description( const nlohmann::json& p )
{
  const nlohmann::json text = member( p, "textDescription" );
  if( text.is_string() )
  {
    const std::string s = text.get<std::string>();
    if( !s.empty() )
    {
      return s;
    }
  }
  if( member( p, "presentWeather" ).is_array() )
  {
    for( const auto& pw : member( p, "presentWeather" ) )
    {
      if( !pw.is_object() )
      {
        continue;
      }
      const std::string intensity = member( pw, "intensity" ).is_string() ? member( pw, "intensity" ).get<std::string>() : "";
      const std::string weather   = member( pw, "weather" ).is_string() ? member( pw, "weather" ).get<std::string>() : "";
      if( !intensity.empty() && !weather.empty() )
      {
        return intensity + " " + weather;
      }
      if( !weather.empty() )
      {
        return weather;
      }
      if( !intensity.empty() )
      {
        return intensity;
      }
    }
  }
  // Fallback to a Bright-Sky-style weather array
  if( member( p, "weather" ).is_array() && !member( p, "weather" ).empty() && member( member( p, "weather" ), "type" ).is_string() )
  {
    return member( member( p, "weather" ), "type" ).get<std::string>();
  }
  return "";
}

bool
is_valid_date_time( const std::tm& t )
{
  const int year  = t.tm_year + 1900;
  const int month = t.tm_mon + 1;
  const int day   = t.tm_mday;
  if( month < 1 || month > 12 || day < 1 )
  {
    return false;
  }
  const bool                    is_leap = ( year % 4 == 0 && year % 100 != 0 ) || ( year % 400 == 0 );
  constexpr std::array<int, 12> days_in_month{ 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
  const int                     max_day = ( month == 2 && is_leap ) ? 29 : days_in_month[month - 1];
  if( day > max_day )
  {
    return false;
  }
  return t.tm_hour >= 0 && t.tm_hour <= 23 && t.tm_min >= 0 && t.tm_min <= 59 && t.tm_sec >= 0
      && t.tm_sec <= 60; // 60 allows for leap seconds
}

// Converts a calendar date to Unix time (seconds since 1970-01-01 UTC)
// Uses Howard Hinnant's days_from_civil algorithm to calculate the number
// of days since the Unix epoch, accounting for Gregorian leap years
// and century rules. The time of day is then added in seconds
std::time_t
to_utc_time_t( const std::tm& t )
{
  int            y      = t.tm_year + 1900;
  const unsigned m      = static_cast<unsigned>( t.tm_mon + 1 );
  const unsigned d      = static_cast<unsigned>( t.tm_mday );
  y                    -= m <= 2;
  const int       era   = ( y >= 0 ? y : y - 399 ) / 400;
  const unsigned  yoe   = static_cast<unsigned>( y - era * 400 );
  const unsigned  doy   = ( 153 * ( m + ( m > 2 ? -3 : 9 ) ) + 2 ) / 5 + d - 1;
  const unsigned  doe   = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  const long long days  = era * 146097LL + static_cast<long long>( doe ) - 719468;
  return static_cast<std::time_t>( days * 86400 + t.tm_hour * 3600 + t.tm_min * 60 + t.tm_sec );
}

// Decodes a single NOAA observation payload (OGC API - Features). All values
// are already expressed in the units expected by the CurrentWeather struct:
//   temperature / apparent / windChill / heatIndex : degC
//   relativeHumidity                                : percent
//   windSpeed / windGust                            : km/h
//   windDirection                                   : degrees
//   visibility                                      : meters
//   barometricPressure / seaLevelPressure           : Pa
//   precipitation (accumulations)                   : mm -> mm/h
bool
decode_noaa_observation( const nlohmann::json& p, CurrentWeather& w )
{
  const std::optional<double> temperature_c = prop_value( member( p, "temperature" ) );
  w.temperature_c                           = temperature_c;
  w.apparent_temperature_c                  = noaa_apparent_temperature( p, temperature_c );
  w.relative_humidity_pct                   = prop_value( member( p, "relativeHumidity" ) );
  w.wind_speed_kmh                          = prop_value( member( p, "windSpeed" ) );
  w.wind_gusts_kmh                          = prop_value( member( p, "windGust" ) );
  w.wind_direction_deg                      = prop_value( member( p, "windDirection" ) );
  w.visibility_m                            = prop_value( member( p, "visibility" ) );

  // Pressure in Pa: prefer the sea-level (reduced) value, fall back to station
  if( prop_exists_nonnull( member( p, "seaLevelPressure" ) ) )
  {
    w.air_pressure_pa = prop_value( member( p, "seaLevelPressure" ) );
  }
  else if( prop_exists_nonnull( member( p, "barometricPressure" ) ) )
  {
    w.air_pressure_pa = prop_value( member( p, "barometricPressure" ) );
  }
  w.precipitation_mm_h  = precipitation_rate_mm_h( p );
  w.weather_description = weather_description( p );
  return true;
}

// Extracts the observations stations URL from a NOAA "points" response
bool
extract_observations_stations_url( const nlohmann::json& points, std::string& obs_url )
{
  try
  {
    obs_url = points.at( "properties" ).at( "observationStations" ).get<std::string>();
  }
  catch( const nlohmann::json::exception& )
  {
    return false;
  }
  return !obs_url.empty();
}

} // namespace

// ---- constructors ----
// Parameterized constructor #1: using a configuration object
CurrentWeatherDownloader::CurrentWeatherDownloader( const ConfigWeatherDataDownloader& cfg ) :
  cfg( cfg ),
  debug_mode( false )
{
  curl_wrapper = CurlWrapper::make( false, false, debug_mode );
  if( curl_wrapper )
  {
    curl_wrapper->set_general_options();
  }
}

// Parameterized constructor #2: explicit curl global init/cleanup and debug flags
CurrentWeatherDownloader::CurrentWeatherDownloader( const ConfigWeatherDataDownloader& cfg, const bool global_init,
                                                    const bool global_cleanup, const bool debug ) :
  cfg( cfg ),
  debug_mode( debug )
{
  curl_wrapper = CurlWrapper::make( global_init, global_cleanup, debug );
  if( curl_wrapper )
  {
    curl_wrapper->set_general_options();
  }
}

// Parameterized constructor #3: loading the configuration from a `..._config.json` file
CurrentWeatherDownloader::CurrentWeatherDownloader( const std::string& config_path ) :
  cfg( config_path ),
  debug_mode( false )
{
  curl_wrapper = CurlWrapper::make( false, false, debug_mode );
  if( curl_wrapper )
  {
    curl_wrapper->set_general_options();
  }
}

// ---- core ----
// Parses an ISO-8601 (UTC) timestamp ("YYYY-MM-DDTHH:MM:SS" or "...Z") into Unix time
std::time_t
CurrentWeatherDownloader::parse_iso_timestamp( const std::string& iso_str )
{
  std::istringstream ss{ iso_str };
  std::tm            t{};

  // 1. Read date (z. B. "2024-01-15")
  ss >> std::get_time( &t, "%Y-%m-%d" );
  if( ss.fail() )
  {
    std::cout << "parse_iso_timestamp: invalid date\n";
    return -1;
  }

  // 2. Mandatory 'T' or 't', followed by an exactly double-digit pattern HH:MM
  if( ss.peek() != 'T' && ss.peek() != 't' )
  {
    std::cout << "parse_iso_timestamp: missing 'T' or missing time of day\n";
    return -1;
  }

  char t_sep = 0, colon = 0;
  char h1 = 0, h2 = 0, m1 = 0, m2 = 0;
  ss >> t_sep >> h1 >> h2 >> colon >> m1 >> m2;

  if( ss.fail() || colon != ':' || !std::isdigit( static_cast<unsigned char>( h1 ) ) || !std::isdigit( static_cast<unsigned char>( h2 ) )
      || !std::isdigit( static_cast<unsigned char>( m1 ) ) || !std::isdigit( static_cast<unsigned char>( m2 ) ) )
  {
    std::cout << "parse_iso_timestamp: invalid time of day\n";
    return -1;
  }

  t.tm_hour = ( h1 - '0' ) * 10 + ( h2 - '0' );
  t.tm_min  = ( m1 - '0' ) * 10 + ( m2 - '0' );

  // 3. Read optional seconds (":SS") exactly as double-digits
  if( ss.peek() == ':' )
  {
    char sec_sep = 0, s1 = 0, s2 = 0;
    ss >> sec_sep >> s1 >> s2;

    if( ss.fail() || !std::isdigit( static_cast<unsigned char>( s1 ) ) || !std::isdigit( static_cast<unsigned char>( s2 ) ) )
    {
      std::cout << "parse_iso_timestamp: invalid seconds\n";
      return -1;
    }

    t.tm_sec = ( s1 - '0' ) * 10 + ( s2 - '0' );
  }

  // 4. Validate calendar and time (BEFORE calculating the offset!)
  if( !is_valid_date_time( t ) )
  {
    std::cout << "parse_iso_timestamp: invalid date- or time-values\n";
    return -1;
  }

  // 5. Read optional time offset ('Z', '+HH:MM', '-HH:MM')
  char sign;
  if( ss >> sign )
  {
    if( sign == '+' || sign == '-' )
    {
      char off_colon = 0, oh1 = 0, oh2 = 0, om1 = 0, om2 = 0;
      ss >> oh1 >> oh2 >> off_colon >> om1 >> om2;

      if( ss.fail() || off_colon != ':' || !std::isdigit( static_cast<unsigned char>( oh1 ) )
          || !std::isdigit( static_cast<unsigned char>( oh2 ) ) || !std::isdigit( static_cast<unsigned char>( om1 ) )
          || !std::isdigit( static_cast<unsigned char>( om2 ) ) )
      {
        std::cout << "parse_iso_timestamp: invalid time offset\n";
        return -1;
      }

      const int offset_hours = ( oh1 - '0' ) * 10 + ( oh2 - '0' );
      const int offset_mins  = ( om1 - '0' ) * 10 + ( om2 - '0' );

      if( offset_hours > 23 || offset_mins > 59 )
      {
        std::cout << "parse_iso_timestamp: time offset is outside valid range\n";
        return -1;
      }

      const int multiplier  = ( sign == '-' ) ? -1 : 1;
      t.tm_hour            -= multiplier * offset_hours;
      t.tm_min             -= multiplier * offset_mins;
    }
    else if( sign != 'Z' && sign != 'z' )
    {
      std::cout << "parse_iso_timestamp: unexpected symbol after time of day\n";
      return -1;
    }
  }

  // 6. Check if there are any unwanted remaining characters in the string
  ss.clear();
  ss >> std::ws;
  if( ss.peek() != std::char_traits<char>::eof() )
  {
    std::cout << "parse_iso_timestamp: unwanted remaining characters at the end of the string\n";
    return -1;
  }

  return to_utc_time_t( t );
}

// Sets the timeout in seconds for the whole request, as configured for the given source
bool
CurrentWeatherDownloader::set_configured_timeout( const std::string& source_name )
{
  if( !curl_wrapper )
  {
    return false;
  }
  const auto pos = cfg.get_sources().find( source_name );
  if( pos == cfg.get_sources().end() )
  {
    std::cerr << "CurrentWeatherDownloader::set_configured_timeout: Unknown source '" << source_name << "'" << std::endl;
    return false;
  }
  return curl_wrapper->set_timeout( pos->second.timeout_s ) == CURLE_OK;
}

// Fetches a URL via cURL, returning the response body in `out_body`
bool
CurrentWeatherDownloader::http_get( const std::string& url, std::string& out_body )
{
  if( !curl_wrapper )
  {
    std::cerr << "CurrentWeatherDownloader::http_get: cURL wrapper is not initialized." << std::endl;
    return false;
  }
  if( curl_wrapper->download( url ) != CURLE_OK )
  {
    std::cerr << "CurrentWeatherDownloader::http_get: cURL download failed for URL: " << url << std::endl;
    return false;
  }
  out_body = curl_wrapper->get_read_buffer();
  return true;
}

// Download the current weather for (lat, lon) using the configured source chain (first valid source wins)
bool
CurrentWeatherDownloader::download( double latitude, double longitude )
{
  const auto chain = cfg.build_source_chain();
  if( chain.empty() )
  {
    std::cerr << "CurrentWeatherDownloader::download: No enabled sources configured." << std::endl;
    return false;
  }
  for( const auto& [source_name, source_cfg] : chain )
  {
    if( debug_mode )
    {
      std::cout << "CurrentWeatherDownloader::download: Trying source '" << source_name << "' (priority " << source_cfg.priority << ")."
                << std::endl;
    }
    if( download_from( source_name, latitude, longitude ) )
    {
      return true;
    }
  }
  std::cerr << "CurrentWeatherDownloader::download: None of the configured sources produced a valid snapshot." << std::endl;
  return false;
}

// Download the current weather for (lat, lon) from a single source by name (bypasses the source chain)
bool
CurrentWeatherDownloader::download_from( const std::string& source, double latitude, double longitude )
{
  if( !set_configured_timeout( source ) )
  {
    return false;
  }
  bool ret = false;
  if( source == "noaa" )
  {
    ret = fetch_noaa( latitude, longitude );
  }
  else
  {
    std::string        url, body;
    std::ostringstream oss;
    if( source == "dwd" )
    {
      oss << "https://api.brightsky.dev/current_weather?lat=" << latitude << "&lon=" << longitude;
    }
    else if( source == "open_meteo" )
    {
      oss << "https://api.open-meteo.com/v1/forecast?latitude=" << latitude << "&longitude=" << longitude
          << "&current=temperature_2m,apparent_temperature,relative_humidity_2m,surface_pressure,wind_speed_10m,wind_direction_10m,"
             "wind_gusts_10m,cloud_cover,precipitation,visibility,weather_code"
          << "&wind_speed_unit=kmh&timezone=UTC";
    }
    else
    {
      std::cerr << "CurrentWeatherDownloader::download_from: Unknown source '" << source << "'" << std::endl;
      return false;
    }
    url = oss.str();
    if( !http_get( url, body ) )
    {
      return false;
    }
    ret = ( source == "dwd" ) ? parse_dwd( body, latitude, longitude ) : parse_open_meteo( body, latitude, longitude );
  }
  if( ret && debug_mode )
  {
    std::cout << "CurrentWeatherDownloader::download_from: snapshot for '" << current.source << "': " << current.to_json().dump( 2 )
              << std::endl;
  }
  return ret;
}

// Fetch the two-step NOAA request (points -> observations) and parse the latest observation
//
// The NOAA `points` response names every candidate observation station in its
// `observationStations` array. `observations/latest` also returns a station's
// last known snapshot even when it has been offline for a while, so we cannot
// trust a single station. We therefore iterate over *all* candidate stations,
// fetch each one's `/observations/latest`, and take the first observation that
// is fresh and complete (see the `noaa_observation_is_valid` helper). `windGust`
// may legitimately be null (calm weather) and never triggers a skip
bool
CurrentWeatherDownloader::fetch_noaa( double latitude, double longitude )
{
  std::ostringstream oss;
  oss << "https://api.weather.gov/points/" << std::fixed << std::setprecision( 4 ) << latitude << ',' << longitude;
  std::string points_body, obs_stations_body, obs_body;
  std::string obs_stations_url, obs_url;

  if( !http_get( oss.str(), points_body ) )
  {
    return false;
  }
  long http_code = 0;
  if( curl_wrapper->response_code( http_code ) != CURLE_OK )
  {
    std::cerr << "CurrentWeatherDownloader::fetch_noaa: Could not retrieve HTTP response code." << std::endl;
    return false;
  }
  if( http_code != 200 )
  {
    std::cerr << "CurrentWeatherDownloader::fetch_noaa: Bad HTTP response code (invalid geoposition for this service)." << std::endl;
    return false;
  }
  nlohmann::json points;
  try
  {
    points = nlohmann::json::parse( points_body );
  }
  catch( const nlohmann::json::exception& e )
  {
    std::cerr << "CurrentWeatherDownloader::fetch_noaa: Failed to parse points response: " << e.what() << std::endl;
    return false;
  }

  if( !extract_observations_stations_url( points, obs_stations_url ) )
  {
    std::cerr << "CurrentWeatherDownloader::fetch_noaa: No observation stations URL in points response." << std::endl;
    return false;
  }

  if( !http_get( obs_stations_url, obs_stations_body ) )
  {
    return false;
  }
  if( curl_wrapper->response_code( http_code ) != CURLE_OK || http_code != 200 )
  {
    std::cerr << "CurrentWeatherDownloader::fetch_noaa: Bad HTTP response code for observation stations URL." << std::endl;
    return false;
  }

  // Extract the URLs of all candidate observation stations and try each in
  // order. The first station whose latest observation is fresh and complete
  // wins; a station that is stale or incomplete is skipped
  std::vector<std::string> station_urls;
  try
  {
    nlohmann::json obs_stations = nlohmann::json::parse( obs_stations_body );
    if( !obs_stations.contains( "observationStations" ) || !obs_stations["observationStations"].is_array()
        || obs_stations["observationStations"].empty() )
    {
      std::cerr << "CurrentWeatherDownloader::fetch_noaa: No observation stations in observation stations response." << std::endl;
      return false;
    }
    for( const auto& url_value : obs_stations["observationStations"] )
    {
      if( url_value.is_string() && !url_value.get<std::string>().empty() )
      {
        station_urls.push_back( url_value.get<std::string>() );
      }
    }
  }
  catch( const nlohmann::json::exception& e )
  {
    std::cerr << "CurrentWeatherDownloader::fetch_noaa: Failed to parse observation stations response: " << e.what() << std::endl;
    return false;
  }

  const std::time_t now = std::time( nullptr );

  bool fetched = false;
  for( const auto& station_url : station_urls )
  {
    if( debug_mode )
    {
      std::cout << "CurrentWeatherDownloader::fetch_noaa: Trying station '" << station_url << "'" << std::endl;
    }
    if( !http_get( station_url + "/observations/latest", obs_body ) )
    {
      continue;
    }
    if( curl_wrapper->response_code( http_code ) != CURLE_OK || http_code != 200 )
    {
      continue;
    }
    nlohmann::json obs_data;
    try
    {
      obs_data = nlohmann::json::parse( obs_body );
    }
    catch( const nlohmann::json::exception& )
    {
      continue;
    }
    // Reuse the same property extraction logic as `parse_noaa`
    nlohmann::json props;
    if( !extract_feature_properties( obs_data, props ) )
    {
      continue;
    }
    if( !noaa_observation_is_valid( props, now ) )
    {
      if( debug_mode )
      {
        std::cout << "CurrentWeatherDownloader::fetch_noaa: Station '" << station_url << "' rejected (stale or incomplete)." << std::endl;
      }
      continue;
    }
    if( debug_mode )
    {
      std::cout << "CurrentWeatherDownloader::fetch_noaa: Accepted station '" << station_url << "'" << std::endl;
    }
    fetched = true;
    break;
  }

  if( !fetched )
  {
    std::cerr << "CurrentWeatherDownloader::fetch_noaa: No observation station produced a fresh, complete snapshot." << std::endl;
    return false;
  }

  return parse_noaa( obs_body, latitude, longitude );
}

// Parse a NOAA observation/FeatureCollection into the member CurrentWeather
bool
CurrentWeatherDownloader::parse_noaa( const std::string& raw_json, double latitude, double longitude )
{
  nlohmann::json data;
  try
  {
    data = nlohmann::json::parse( raw_json );
  }
  catch( const nlohmann::json::exception& e )
  {
    std::cerr << "CurrentWeatherDownloader::parse_noaa: JSON parse failed: " << e.what() << std::endl;
    return false;
  }
  // Accept either a FeatureCollection (most common) or a single Feature
  nlohmann::json props;
  if( !extract_feature_properties( data, props ) )
  {
    std::cerr << "CurrentWeatherDownloader::parse_noaa: response is neither an Observation nor a FeatureCollection." << std::endl;
    return false;
  }

  CurrentWeather w;
  w.source          = "noaa";
  w.latitude        = latitude;
  w.longitude       = longitude;
  w.timezone        = "UTC";
  w.fetch_time_unix = static_cast<double>( std::time( nullptr ) );
  decode_noaa_observation( props, w );
  if( props.contains( "timestamp" ) && props["timestamp"].is_string() )
  {
    const std::time_t ot = parse_iso_timestamp( props["timestamp"].get<std::string>() );
    if( ot >= 0 )
    {
      w.observed_time_unix = static_cast<double>( ot );
    }
  }
  w.valid   = true;
  current   = w;
  json_data = w.to_json();
  return true;
}

// Verifies whether a single NOAA observation `properties` object is fresh
// and carries every base value the UI requires, so station rotation can
// decide whether to accept it or try the next candidate station.
//
// Used by fetch_noaa() to decide, per observation station, whether the latest
// observation is fresh and complete enough to be accepted; otherwise the next
// station is tried. Implemented as a static member so it can be unit-tested
// directly.
bool
CurrentWeatherDownloader::noaa_observation_is_valid( const nlohmann::json& properties, const std::time_t now )
{
  static constexpr std::time_t kMaxAgeSeconds = 5400; // 90 minutes

  if( !properties.is_object() )
  {
    return false;
  }

  // 1) Freshness: observationTime (falling back to generatedAt) must not be older
  //    than the threshold at `now`
  std::string ts;
  if( properties.contains( "observationTime" ) && properties["observationTime"].is_string()
      && !properties["observationTime"].get<std::string>().empty() )
  {
    ts = properties["observationTime"].get<std::string>();
  }
  else if( properties.contains( "generatedAt" ) && properties["generatedAt"].is_string()
           && !properties["generatedAt"].get<std::string>().empty() )
  {
    ts = properties["generatedAt"].get<std::string>();
  }
  if( !ts.empty() )
  {
    const std::time_t obs = parse_iso_timestamp( ts );
    if( obs >= 0 && ( now - obs ) > kMaxAgeSeconds )
    {
      return false;
    }
  }

  // 2) Required base values, each present and non-null:
  //    - single: temperature
  //    - pairs (a whole measurement failed): relativeHumidity+dewpoint,
  //      windSpeed+windDirection, visibility+textDescription
  if( !prop_exists_nonnull( member( properties, "temperature" ) ) )
  {
    return false;
  }
  if( !prop_exists_nonnull( member( properties, "relativeHumidity" ) ) )
  {
    return false;
  }
  if( !prop_exists_nonnull( member( properties, "windSpeed" ) ) )
  {
    return false;
  }
  if( !prop_exists_nonnull( member( properties, "windDirection" ) ) )
  {
    return false;
  }
  if( !prop_exists_nonnull( member( properties, "visibility" ) ) )
  {
    return false;
  }
  const nlohmann::json& td = member( properties, "textDescription" );
  if( !td.is_string() || td.get<std::string>().empty() )
  {
    return false;
  }

  // 3) Pressure: EITHER barometricPressure OR seaLevelPressure is sufficient.
  //    Reject only when BOTH are missing/unavailable
  if( !prop_exists_nonnull( member( properties, "barometricPressure" ) )
      && !prop_exists_nonnull( member( properties, "seaLevelPressure" ) ) )
  {
    return false;
  }

  // windGust may legitimately be null (calm weather) and never triggers a
  // rejection

  return true;
}

// Parse a Bright Sky (DWD) response into the member CurrentWeather
//
// api.brightsky.dev/current_weather returns exactly one current snapshot:
//   "weather": { ... }   (a single JSON object, NOT an array)
// Bright Sky picked the nearest station with a current SYNOP report; if the
// closest station is missing some fields, Bright Sky fills them from the
// next station and reports all values inside that single object
bool
CurrentWeatherDownloader::parse_dwd( const std::string& raw_json, double latitude, double longitude )
{
  nlohmann::json data;
  try
  {
    data = nlohmann::json::parse( raw_json );
  }
  catch( const nlohmann::json::exception& e )
  {
    std::cerr << "CurrentWeatherDownloader::parse_dwd: JSON parse failed: " << e.what() << std::endl;
    return false;
  }
  if( !data.contains( "weather" ) || !data["weather"].is_object() )
  {
    std::cerr << "CurrentWeatherDownloader::parse_dwd: 'weather' is missing or not an object." << std::endl;
    return false;
  }
  const nlohmann::json& w_ = data["weather"];
  const std::time_t now = std::time( nullptr );
  CurrentWeather    w;
  w.source          = "dwd";
  w.latitude        = latitude;
  w.longitude       = longitude;
  w.timezone        = "UTC";
  w.fetch_time_unix = static_cast<double>( now );
  if( w_.contains( "timestamp" ) && w_["timestamp"].is_string() )
  {
    const std::time_t t = parse_iso_timestamp( w_["timestamp"].get<std::string>() );
    if( t >= 0 )
    {
      w.observed_time_unix = static_cast<double>( t );
    }
  }
  // Bright Sky uses SI-ish units; visibility comes in m
  w.temperature_c          = jnum( w_, "temperature" );
  w.apparent_temperature_c = w.temperature_c; // Bright Sky has no apparent temperature
  w.relative_humidity_pct = jnum( w_, "relative_humidity" );
  w.wind_speed_kmh     = jnum( w_, "wind_speed_10" );
  w.wind_direction_deg = jnum( w_, "wind_direction_10" );
  w.wind_gusts_kmh     = jnum( w_, "wind_gust_speed_10" );
  w.cloud_cover_pct    = jnum( w_, "cloud_cover" );
  w.precipitation_mm_h = jnum( w_, "precipitation_60" );
  w.visibility_m = jnum( w_, "visibility" );
  // msl pressure is in hPa -> convert to Pa.
  w.air_pressure_pa = jnum( w_, "pressure_msl" );
  if( w.air_pressure_pa )
    *w.air_pressure_pa *= 100.0;
  w.weather_code        = std::nullopt;                                    // Bright Sky reports `condition` text, no WMO code
  w.weather_description = jstr( w_, "condition", jstr( w_, "icon", "" ) ); // fallback: icon
  w.valid               = true;
  current               = w;
  json_data             = w.to_json();
  return true;
}

// Parse an Open-Meteo response into the member CurrentWeather
bool
CurrentWeatherDownloader::parse_open_meteo( const std::string& raw_json, double latitude, double longitude )
{
  nlohmann::json data;
  try
  {
    data = nlohmann::json::parse( raw_json );
  }
  catch( const nlohmann::json::exception& e )
  {
    std::cerr << "CurrentWeatherDownloader::parse_open_meteo: JSON parse failed: " << e.what() << std::endl;
    return false;
  }
  if( !data.contains( "current" ) || !data["current"].is_object() )
  {
    std::cerr << "CurrentWeatherDownloader::parse_open_meteo: 'current' is missing." << std::endl;
    return false;
  }
  const nlohmann::json& cur = data["current"];
  CurrentWeather w;
  w.source          = "open_meteo";
  w.latitude        = data.value( "latitude", latitude );
  w.longitude       = data.value( "longitude", longitude );
  w.timezone        = jstr( data, "timezone", "UTC" );
  w.fetch_time_unix = static_cast<double>( std::time( nullptr ) );
  if( cur.contains( "time" ) && cur["time"].is_string() )
  {
    const std::time_t t = parse_iso_timestamp( cur["time"].get<std::string>() );
    if( t >= 0 )
    {
      w.observed_time_unix = static_cast<double>( t );
    }
  }
  // Open-Meteo current units: temperature C, humidity, pressure hPa -> Pa, wind km/h, visibility m
  w.temperature_c          = jnum( cur, "temperature_2m" );
  w.apparent_temperature_c = jnum( cur, "apparent_temperature" );
  w.relative_humidity_pct  = jnum( cur, "relative_humidity_2m" );
  w.air_pressure_pa = jnum( cur, "surface_pressure" );
  if( *w.air_pressure_pa )
    *w.air_pressure_pa *= 100.0; // hPa -> Pa
  w.wind_speed_kmh     = jnum( cur, "wind_speed_10m" );
  w.wind_direction_deg = jnum( cur, "wind_direction_10m" );
  w.wind_gusts_kmh     = jnum( cur, "wind_gusts_10m" );
  w.cloud_cover_pct    = jnum( cur, "cloud_cover" );
  w.precipitation_mm_h = jnum( cur, "precipitation" );
  w.visibility_m       = jnum( cur, "visibility" );
  const auto code_it   = cur.find( "weather_code" );
  w.weather_code = ( code_it != cur.end() && code_it->is_number_integer() ) ? code_it->get<int>() : std::optional<int>( std::nullopt );
  w.weather_description = weather_code_description( w.weather_code );
  w.valid               = true;
  current               = w;
  json_data             = w.to_json();
  return true;
}

// ---- misc ----
// Clears the member JSON data and the member CurrentWeather
void
CurrentWeatherDownloader::unload()
{
  json_data.clear();
  current = CurrentWeather();
}

// Pretty prints the member JSON data
void
CurrentWeatherDownloader::pretty_print() const
{
  std::cout << json_data.dump( 4 ) << std::endl;
}

// Saves the member JSON data to a file
void
CurrentWeatherDownloader::save( const std::string& filename ) const
{
  JsonFileHelpers::save( json_data, filename, "CurrentWeatherDownloader::save(" + filename + ")" );
}

// Loads a file into the member JSON data
void
CurrentWeatherDownloader::load( const std::string& filename )
{
  JsonFileHelpers::load( filename, json_data, "CurrentWeatherDownloader::load(" + filename + ")" );
}

} // namespace tridap
} // namespace adore
