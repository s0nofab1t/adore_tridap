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
#include <ctime>
#include <memory>
#include <string>

#include "adore_tridap/config_weather_data_downloader.hpp"
#include "adore_tridap/curl_wrapper.hpp"
#include "adore_tridap/current_weather.hpp"

#include <nlohmann/json.hpp>

namespace adore
{
namespace tridap
{

/**
 * @brief Class to download current weather (point-in-time snapshots) from Bright Sky (DWD), NOAA and Open-Meteo.
 * @details Structurally mirrors WeatherForecastDownloader: the configured source chain (priority order, ascending,
 *          built by ConfigWeatherDataDownloader::build_source_chain()) is tried in turn and the first source that
 *          yields a valid snapshot wins. NOAA uses the /points/{lat},{lon}/observations API (Option B),
 *          Bright Sky uses date=today + the timestamp nearest to "now", and Open-Meteo uses the current=<params> parameter.
 */
class CurrentWeatherDownloader
{
public:

  /** @brief Parameterized constructor #1: using a configuration object */
  explicit CurrentWeatherDownloader( const ConfigWeatherDataDownloader& cfg );
  /** @brief Parameterized constructor #2: explicit curl global init/cleanup and debug flags */
  CurrentWeatherDownloader( const ConfigWeatherDataDownloader& cfg, const bool curl_global_init = false,
                            const bool curl_global_cleanup = false, const bool debug_mode = false );
  /** @brief Parameterized constructor #3: loading the configuration from a `..._config.json` file */
  explicit CurrentWeatherDownloader( const std::string& config_path );
  ~CurrentWeatherDownloader() = default;

  /** @brief Download the current weather for (lat, lon) using the configured source chain (first valid source wins) */
  bool download( double latitude, double longitude );
  /** @brief Download the current weather for (lat, lon) from a single source by name (bypasses the source chain) */
  bool download_from( const std::string& source, double latitude, double longitude );

  /** @brief Fetch the two-step NOAA request (points -> observations) and parse the latest observation */
  bool fetch_noaa( double latitude, double longitude );
  /** @brief Parse a NOAA observation/FeatureCollection into the member CurrentWeather */
  bool parse_noaa( const std::string& raw_json, double latitude, double longitude );
  /**
   * @brief Verifies whether a single NOAA observation `properties` object is fresh
   *        and carries every base value the UI requires, so station rotation can
   *        decide whether to accept it or try the next candidate station.
   * @details Declared `static` (no instance state needed) so the selection rule is
   *          directly unit-testable:
   *          CurrentWeatherDownloader::noaa_observation_is_valid(props, now).
   * @return true when the observation is usable, false otherwise.
   */
  static bool noaa_observation_is_valid( const nlohmann::json& properties, const std::time_t now );
  /** @brief Parse a Bright Sky (DWD) response into the member CurrentWeather */
  bool parse_dwd( const std::string& raw_json, double latitude, double longitude );
  /** @brief Parse an Open-Meteo response into the member CurrentWeather */
  bool parse_open_meteo( const std::string& raw_json, double latitude, double longitude );
  /** @brief Parses an ISO-8601 (UTC) timestamp ("YYYY-MM-DDTHH:MM:SS" or "...Z") into Unix time */
  std::time_t static parse_iso_timestamp( const std::string& s );
  /** @brief Clears the member JSON data and the member CurrentWeather */
  void unload();
  /** @brief Pretty prints the member JSON data */
  void pretty_print() const;
  /** @brief Saves the member JSON data to a file */
  void save( const std::string& filename ) const;
  /** @brief Loads a file into the member JSON data */
  void load( const std::string& filename );

  // Getters for member variables
  inline const nlohmann::json&
  get_json_data() const
  {
    return json_data;
  }

  inline const CurrentWeather&
  get_current() const
  {
    return current;
  }

  inline const ConfigWeatherDataDownloader&
  get_config() const
  {
    return cfg;
  }

  inline bool
  is_initialized() const
  {
    return static_cast<bool>( curl_wrapper );
  }

private:

  /** @brief Sets the timeout in seconds for the whole request, as configured for the given source */
  bool set_configured_timeout( const std::string& source_name );
  /** @brief Fetches a URL via cURL, returning the response body in `out_body` */
  bool http_get( const std::string& url, std::string& out_body );

  ConfigWeatherDataDownloader     cfg;
  const bool                      debug_mode;
  std::unique_ptr<CurlWrapper>    curl_wrapper;
  nlohmann::json                  json_data; // serialized current snapshot (== current.to_json())
  CurrentWeather                  current;
};

} // namespace tridap
} // namespace adore
