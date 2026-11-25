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

#include <curl/curl.h>

#include <memory>
#include <string>

#include "adore_tridap/curl_wrapper.hpp"
#include "adore_tridap/weather_forecast.hpp"
#include "adore_tridap/config_weather_forecast_downloader.hpp"
#include "adore_tridap/forecast_logger.hpp"

#include <nlohmann/json.hpp>

namespace adore
{
namespace tridap
{

/**
 * @brief Class to downloads weather forecasts from multiple configurable sources
 * @details Mirrors the ADORe `weather_service_interface` Python module.
 *          The download order is derived from the configured sources
 *          (`noaa`, `dwd`, `open_meteo`); the first source that yields a
 *          valid forecast wins and the remaining sources are ignored
 */
class WeatherForecastDownloader
{
public:

  /** @brief Parameterized constructor #1: using a configuration object */
  explicit WeatherForecastDownloader( const ConfigWeatherForecastDownloader& cfg );
  /** @brief Parameterized constructor #2: explicit curl global init/cleanup
   *         and debug flags. Use this from standalone test programs that let the internal curl
   *         wrapper initialize/cleanup cURL globally (pass true, true, true). */
  WeatherForecastDownloader( const ConfigWeatherForecastDownloader& cfg, const bool curl_global_init = false,
                             const bool curl_global_cleanup = false, const bool debug_mode = false );
  /** @brief Parameterized constructor #3: loading the configuration from a `..._config.json` file */
  explicit WeatherForecastDownloader( const std::string& config_path );
  ~WeatherForecastDownloader() = default;

  /** @brief Download a forecast for (lat, lon) using the configured source chain
   * @details Tries each enabled source in priority order and stops at the first success
   * @param[in] latitude Latitude of the requested location.
   * @param[in] longitude Longitude of the requested location.
   * @return true if a forecast was obtained from at least one source
   */
  bool download( double latitude, double longitude );

  /** @brief Downloads from a single source by name (bypasses the source chain)
   * @param[in] source_name One of "noaa", "dwd", "open_meteo"
   * @param[in] latitude Latitude of the requested location
   * @param[in] longitude Longitude of the requested location
   * @return true if the source produced a valid forecast
   */
  bool download_from( const std::string& source, double latitude, double longitude );

  /**
   * @brief Parse a NOAA forecast response into the member JSON
   * @param[in] raw_json Raw JSON body of the `forecastHourly` response
   * @param[in] latitude Latitude requested (used as the forecast location)
   * @param[in] longitude Longitude requested (used as the forecast location)
   * @return true if the response was parsed successfully
   */
  bool parse_noaa( const std::string& raw_json, double latitude, double longitude );
  /** @brief Parse a DWD (Bright Sky) response into the member JSON 
   * @param[in] raw_json Raw JSON body of the `forecastHourly` response
   * @param[in] latitude Latitude requested (used as the forecast location)
   * @param[in] longitude Longitude requested (used as the forecast location)
   * @return true if the response was parsed successfully
   */
  bool parse_dwd( const std::string& raw_json, double latitude, double longitude );
  /** @brief Parse an Open-Meteo response into the member JSON 
   * @param[in] raw_json Raw JSON body of the `forecastHourly` response
   * @param[in] latitude Latitude requested (used as the forecast location)
   * @param[in] longitude Longitude requested (used as the forecast location)
   * @return true if the response was parsed successfully   
   */
  bool parse_open_meteo( const std::string& raw_json, double latitude, double longitude );

  /** @brief Clears the member JSON data */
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

  inline nlohmann::json&
  get_json_data()
  {
    return json_data;
  }

  inline const ConfigWeatherForecastDownloader&
  get_config() const
  {
    return cfg;
  }

  inline const std::string&
  get_config_path() const
  {
    return cfg.get_config_path();
  }

  inline bool
  is_initialized() const
  {
    return static_cast<bool>( curl_wrapper );
  }

private:

  /** @brief Sets the timeout in seconds for the whole request, as configured for the given source */
  bool set_configured_timeout( const std::string& source_name );
  /** @brief Performs the two-step NOAA request (points -> forecastHourly) */
  bool fetch_noaa( double latitude, double longitude );
  /** @brief Builds the NOAA points URL, rounded to 4 decimals like the Python source */
  static std::string noaa_points_url( double latitude, double longitude );
  /** @brief Builds the Bright Sky (DWD) weather URL with start/end date params */
  static std::string dwd_url( double latitude, double longitude );
  /** @brief Builds the Open-Meteo forecast URL */
  static std::string open_meteo_url( double latitude, double longitude );
  /** @brief Fetches a URL via cURL, returning the response body in `out_body` */
  bool http_get( const std::string& url, std::string& out_body );
  
  std::unique_ptr<ForecastLogger> logger;
  ConfigWeatherForecastDownloader cfg;
  const bool                      debug_mode;
  std::unique_ptr<CurlWrapper>    curl_wrapper;
  nlohmann::json                  json_data;
};

} // namespace tridap
} // namespace adore
