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
 
#pragma once

#include <map>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace adore
{
namespace tridap
{

/**
 * @brief Struct for one hourly weather time step
 * @details Mirrors the `HourlyEntry` dataclass from
 *          `adore_interfaces.weather_service_interface.forecast`.
 *          Units: temperature in °C, wind in km/h, precipitation in mm,
 *          wind direction in degrees, precipitation probability in percent,
 *          weather_code per WMO (or source specific)
 */
struct HourlyEntry
{
  std::string time_iso;
  double      temperature_c                 = 0.0;
  double      apparent_temperature_c        = 0.0;
  double      precipitation_mm              = 0.0;
  double      precipitation_probability_pct = 0.0;
  double      wind_speed_kmh                = 0.0;
  double      wind_direction_deg            = 0.0;
  double      wind_gusts_kmh                = 0.0;
  double      cloud_cover_pct               = 0.0;
  double      visibility_m                  = 0.0;
  int         weather_code                  = 0;
  std::string weather_description;
};

/**
 * @brief A full weather forecast
 * @details Mirrors the `WeatherForecast` dataclass from
 *          `adore_interfaces.weather_service_interface.forecast`.
 */
struct WeatherForecast
{
  std::string              source;
  double                   latitude         = 0.0;
  double                   longitude        = 0.0;
  double                   fetch_time_unix  = 0.0;
  double                   valid_until_unix = 0.0;
  std::string              timezone;
  std::vector<HourlyEntry> hourly;
};

/**
 * @brief Human-readable description for a WMO weather code
 * @details Mirrors `WeatherForecast.weather_code_description` from the Python source
 */
inline std::string
weather_code_description( int code )
{
  static const std::map<int, std::string> wmo_codes = {
    {  0,                     "Clear sky" },
    {  1,                  "Mainly clear" },
    {  2,                 "Partly cloudy" },
    {  3,                      "Overcast" },
    { 45,                           "Fog" },
    { 48,           "Depositing rime fog" },
    { 51,                 "Light drizzle" },
    { 53,              "Moderate drizzle" },
    { 55,                 "Dense drizzle" },
    { 61,                   "Slight rain" },
    { 63,                 "Moderate rain" },
    { 65,                    "Heavy rain" },
    { 71,                   "Slight snow" },
    { 73,                 "Moderate snow" },
    { 75,                    "Heavy snow" },
    { 77,                   "Snow grains" },
    { 80,                "Slight showers" },
    { 81,              "Moderate showers" },
    { 82,               "Violent showers" },
    { 85,           "Slight snow showers" },
    { 86,            "Heavy snow showers" },
    { 95,                  "Thunderstorm" },
    { 96, "Thunderstorm with slight hail" },
    { 99,  "Thunderstorm with heavy hail" },
  };
  const auto it = wmo_codes.find( code );
  if( it != wmo_codes.end() )
  {
    return it->second;
  }
  return "Unknown (" + std::to_string( code ) + ")";
}

/**
 * @brief Serialize a WeatherForecast to JSON
 * @details The produced object has exactly the keys of the Python `WeatherForecast.to_dict()`
 *          result: `source`, `latitude`, `longitude`, `fetch_time_unix`, `valid_until_unix`,
 *          `timezone`, `hourly` (an array of objects with the `HourlyEntry` keys)
 */
inline nlohmann::json
weather_forecast_to_json( const WeatherForecast& forecast )
{
  nlohmann::json result;
  result["source"]           = forecast.source;
  result["latitude"]         = forecast.latitude;
  result["longitude"]        = forecast.longitude;
  result["fetch_time_unix"]  = forecast.fetch_time_unix;
  result["valid_until_unix"] = forecast.valid_until_unix;
  result["timezone"]         = forecast.timezone;

  nlohmann::json hourly = nlohmann::json::array();
  for( const auto& entry : forecast.hourly )
  {
    nlohmann::json e;
    e["time_iso"]                      = entry.time_iso;
    e["temperature_c"]                 = entry.temperature_c;
    e["apparent_temperature_c"]        = entry.apparent_temperature_c;
    e["precipitation_mm"]              = entry.precipitation_mm;
    e["precipitation_probability_pct"] = entry.precipitation_probability_pct;
    e["wind_speed_kmh"]                = entry.wind_speed_kmh;
    e["wind_direction_deg"]            = entry.wind_direction_deg;
    e["wind_gusts_kmh"]                = entry.wind_gusts_kmh;
    e["cloud_cover_pct"]               = entry.cloud_cover_pct;
    e["visibility_m"]                  = entry.visibility_m;
    e["weather_code"]                  = entry.weather_code;
    e["weather_description"]           = entry.weather_description;
    hourly.push_back( std::move( e ) );
  }
  result["hourly"] = std::move( hourly );
  return result;
}

} // namespace tridap
} // namespace adore
