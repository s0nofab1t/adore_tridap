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
#include <cstddef>
#include <filesystem>
#include <mutex>
#include <string>

#include "adore_tridap/weather_forecast.hpp"

#include <nlohmann/json.hpp>

namespace adore
{
namespace tridap
{

/**
 * @brief Class to write weather forecasts as human-readable log files
 * @details Mirrors `weather_service_interface.forecast_logger.ForecastLogger`. Forecasts are serialized
 *          with 2-space indentation and written atomically (temp file + rename) into the resolved log
 *          directory (`$ROS_HOME/weather_forecasts`, or `~/.ros/weather_forecasts` when ROS_HOME is unset)
 *          using the filename pattern `weather_forecast_{fetch_time_unix}_{source}.json`. The distinctive
 *          `weather_forecast_` prefix guarantees that neither the C++ logger nor its pruning ever touches
 *          the Python side's `forecast_*.json` files — the two loggers cannot collide. After every log
 *          call the directory is pruned to the `max_files` newest entries, matching the Python `_prune`
 */
class ForecastLogger
{
public:

  /** Parameterized constructor
   * @param[in] enabled Whether logging is active (false => a no-op)
   * @param[in] max_files Maximum number of kept log files (defaults to 100, like the Python service)
   * @param[in] file_name_prefix Filename prefix for log files and the pruning glob (defaults to
   *                               "weather_forecast_", deliberately distinct from the Python-side
   *                               "forecast_" prefix to make cross-process collisions impossible)
   */
  explicit ForecastLogger( const bool enabled, const std::size_t max_files = 100,
                           const std::string& file_name_prefix = "weather_forecast_" );

  /** @brief Log one forecast (writes weather_forecast_to_json(forecast)) */
  void log( const WeatherForecast& forecast );

  /** @brief Log a forecast that is already serialized as JSON (e.g. the downloader's json_data) */
  void log_json( const nlohmann::json& forecast_json );

  /** @brief Prune the log directory down to `max_files` newest (by last-write time), scoped to `file_name_prefix` */
  void prune() const;

  // Public getters

  inline const std::filesystem::path&
  get_log_dir() const
  {
    return log_dir;
  }

  inline const std::string&
  get_file_name_prefix() const
  {
    return file_name_prefix;
  }

  inline const bool
  get_enabled() const
  {
    return enabled;
  }

  inline const std::size_t
  get_max_files() const
  {
    return max_files;
  }

private:

  /** @brief Resolves the directory to save the log files (containing downloaded weather reports) */
  static std::filesystem::path resolve_log_dir();
  /** @brief Write the JSON content into the file given by the path in an atomic manner */
  void write_atomic( const std::string& path, const nlohmann::json& content ) const;

  bool                  enabled;
  std::size_t           max_files;
  std::string           file_name_prefix;
  std::filesystem::path log_dir;
  mutable std::mutex    mutex;
};

} // namespace tridap
} // namespace adore
