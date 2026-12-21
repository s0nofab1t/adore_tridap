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
#include <utility>
#include <vector>

namespace adore
{
namespace tridap
{

/**
 * @brief Enabled/priority configuration for a single weather source
 * @details Mirrors the YAML entries from the Python service, e.g.
 *          `noaa: { enabled: true, priority: 1 }`
 */
struct WeatherSourceConfig
{
  bool enabled   = true;
  int  priority  = 99;
  long timeout_s = 10L;
};

/**
 * @brief Class to handle the configuration for `WeatherForecastDownloader`, loaded from a `..._config.json` file
 * @details Expected file shape:
 *   {
 *     "sources": {
 *       "noaa":       { "enabled": true,  "priority": 2,  "timeout_s": 10 },
 *       "dwd":        { "enabled": true,  "priority": 1,  "timeout_s": 10 },
 *       "open_meteo": { "enabled": true,  "priority": 3,  "timeout_s": 10 },
 *     },
 *     "logging":      { "enabled": false }
 *   }
 */
class ConfigWeatherDataDownloader
{
public:

  /** @brief Default constructor */
  ConfigWeatherDataDownloader() = default;
  /** @brief Parameterized constructor
   * @param[in] config_path The path to the configuration file
   */
  explicit ConfigWeatherDataDownloader( const std::string& config_path );

  // Public getters

  inline const bool
  get_logging_enabled() const
  {
    return logging_enabled;
  }

  inline const std::size_t
  get_logging_max_files() const
  {
    return logging_max_files;
  }

  inline const std::string&
  get_config_path() const
  {
    return config_path;
  }

  inline const std::map<std::string, WeatherSourceConfig>&
  get_sources() const
  {
    return sources;
  }

  /**
   * @brief Build the ordered source chain for this configuration
   * @details Mirrors the Python `build_source_chain()`: the three known sources
   *          (`noaa`, `dwd`, `open_meteo`) are considered in this fixed order,
   *          enabled sources are kept (default `enabled=true` when unspecified),
   *          and the result is sorted by ascending `priority` (default 99).
   *          Ties keep the fixed registry order (stable sort)
   * @return the sources in evaluation order, each with its config
   */
  std::vector<std::pair<std::string, WeatherSourceConfig>> build_source_chain() const;

private:

  std::string                                config_path;
  std::map<std::string, WeatherSourceConfig> sources;
  bool                                       logging_enabled   = true;
  std::size_t                                logging_max_files = 100;
};

} // namespace tridap
} // namespace adore
