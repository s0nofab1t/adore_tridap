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
#include <optional>
#include <string>

#include <nlohmann/json.hpp>

namespace adore
{
namespace tridap
{

/**
 * @brief Struct for one "current weather" snapshot.
 * @details Mirrors a point-in-time observation across the three sources
 *          (Bright Sky / DWD, NOAA, Open-Meteo). All values are normalized to a
 *          single unit system (temperature °C, wind km/h, pressure Pa,
 *          precipitation mm/h, visibility m) so a snapshot is comparable
 *          between sources. weather_description mirrors a WMO / free-text
 *          description. This is the counterpart of WeatherForecast, but without
 *          the hourly time series.
 */
struct CurrentWeather
{
  std::string           source;
  double                latitude               = 0.0;
  double                longitude              = 0.0;
  double                fetch_time_unix        = 0.0;          // Unix time of the request
  std::optional<double> observed_time_unix     = std::nullopt; // Unix time of the observation (if known)
  std::string           timezone               = "UTC";
  std::optional<double> temperature_c          = std::nullopt;
  std::optional<double> apparent_temperature_c = std::nullopt; // perceived temperature
  std::optional<double> relative_humidity_pct  = std::nullopt;
  std::optional<double> air_pressure_pa        = std::nullopt;
  std::optional<double> wind_speed_kmh         = std::nullopt;
  std::optional<double> wind_direction_deg     = std::nullopt;
  std::optional<double> wind_gusts_kmh         = std::nullopt;
  std::optional<double> cloud_cover_pct        = std::nullopt;
  std::optional<double> precipitation_mm_h     = std::nullopt;
  std::optional<double> visibility_m           = std::nullopt;
  std::optional<int>    weather_code           = std::nullopt;
  // int                          weather_code                  = -1;
  std::string weather_description;
  bool        valid = false; // true once a source yielded a usable snapshot

  /** @brief Serialize to a JSON object. Contains 'source' + 'fetch_time_unix' so ForecastLogger can persist it */
  nlohmann::json to_json() const;
};

} // namespace tridap
} // namespace adore
