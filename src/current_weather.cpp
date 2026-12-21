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

#include "adore_tridap/current_weather.hpp"

#include "adore_tridap/json_helpers.hpp"

namespace adore
{
namespace tridap
{

nlohmann::json
CurrentWeather::to_json() const
{
  nlohmann::json result;
  result["source"]                 = source;
  result["latitude"]               = latitude;
  result["longitude"]              = longitude;
  result["fetch_time_unix"]        = fetch_time_unix;
  result["observed_time_unix"]     = to_json_value( observed_time_unix );
  result["timezone"]               = timezone;
  result["temperature_c"]          = to_json_value( temperature_c );
  result["apparent_temperature_c"] = to_json_value( apparent_temperature_c );
  result["relative_humidity_pct"]  = to_json_value( relative_humidity_pct );
  result["air_pressure_pa"]        = to_json_value( air_pressure_pa );
  result["wind_speed_kmh"]         = to_json_value( wind_speed_kmh );
  result["wind_direction_deg"]     = to_json_value( wind_direction_deg );
  result["wind_gusts_kmh"]         = to_json_value( wind_gusts_kmh );
  result["cloud_cover_pct"]        = to_json_value( cloud_cover_pct );
  result["precipitation_mm_h"]     = to_json_value( precipitation_mm_h );
  result["visibility_m"]           = to_json_value( visibility_m );
  result["weather_code"]           = to_json_value( weather_code );
  result["weather_description"]    = weather_description;
  result["valid"]                  = valid;
  return result;
}

} // namespace tridap
} // namespace adore
