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
#include <optional>
#include <string>

namespace adore
{
namespace tridap
{

/**
 * @brief Human-readable description for a WMO weather code
 * @details Mirrors `WeatherForecast.weather_code_description` from the Python source
 */
inline std::string
weather_code_description( std::optional<int> code )
{
  int val;
  if( !code )
  {
    return "Undefined (null)";
  }
  else
  {
    val = *code;
  }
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
  const auto it = wmo_codes.find( val );
  if( it != wmo_codes.end() )
  {
    return it->second;
  }
  return "Unknown (" + std::to_string( val ) + ")";
}

} // namespace tridap
} // namespace adore
