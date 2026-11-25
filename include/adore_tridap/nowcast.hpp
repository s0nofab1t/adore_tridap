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

#include "adore_tridap/config_nowcast.hpp"
#include "adore_tridap/curl_wrapper.hpp"
#include "adore_tridap/json_cache.hpp"

namespace adore
{
namespace tridap
{

/**
 * @brief Class representing a nowcast.
 */
class Nowcast
{
public:

  /** @brief Constructor for Nowcast using a configuration object
   * @param[in] cfg Configuration object containing server and project details
   * @param[in] file_cache_path Path to the directory for caching nowcast layer data
   */
  Nowcast( const ConfigNowcast& cfg, const std::string& file_cache_path = "" );

  /** @brief Parameterized constructor for Nowcast
   * @param[in] server_url URL of the nowcast server
   * @param[in] username Username for authentication
   * @param[in] password Password for authentication
   * @param[in] project_name Name of the project on the nowcast server
   * @param[in] srs_name Name of the spatial reference system (e.g., "EPSG:25832")
   * @param[in] bounding_box Bounding box for the nowcast layer data request
   * @param[in] layer_name_nowcast Name of the nowcast layer to query
   * @param[in] file_cache_path Path to the directory for caching nowcast layer data
   * @param[in] curl_global_init Boolean flag to indicate whether to perform global cURL initialization
   * @param[in] curl_global_cleanup Boolean flag to indicate whether to perform global cURL cleanup in the destructor
   * @param[in] debug_mode Boolean flag to enable or disable debug mode
   */
  Nowcast( const std::string& server_url, const std::string& username, const std::string& password, const std::string& project_name,
           const std::string& srs_name, const BoundingBox& bounding_box, const std::string& layer_name_nowcast,
           const std::string& file_cache_path = "", const bool curl_global_init = false, const bool curl_global_cleanup = false,
           const bool debug_mode = false );

  /** @brief Returns the current time in ISO 8601 format
   * @return Current time as a string formatted in ISO 8601 (e.g., "2024-06-01T12:00:00Z")
   */
  static std::string now( const bool debug_mode = false );

  /** @brief Queries a specific nowcast layer at a given time
   * @param[in] layer_name Name of the nowcast layer to query
   * @param[in] time The time for which to query the nowcast layer, formatted as a string (e.g., "2024-06-01T12:00:00Z" or
   * "2024-06-01T12:00:00.000Z")
   * @details The time parameter must be in ISO 8601 format.
   * @return Probability of a thunderstorm at the specified time in the configured bounding box, as a double value [0, 1] (returns -1.0 if
   * the query fails)
   */
  double query( const std::string& layer_name, const std::string& time );

  /** @brief Queries the configured nowcast layer for the current time
   * @param[in] time The time for which to query the nowcast layer, formatted as a string (e.g., "2024-06-01T12:00:00Z" or
   * "2024-06-01T12:00:00.000Z")
   * @details The time parameter must be in ISO 8601 format.
   * @return Probability of a thunderstorm at the specified time in the configured bounding box, as a double value [0, 1] (returns -1.0 if
   * the query fails)
   */
  double query( const std::string& time = now() );

private:

  double pull_result();

  std::unique_ptr<CurlWrapper> curl_wrapper;
  const std::string            server_url;
  const std::string            project_name;
  const std::string            layer_name_nowcast;
  const std::string            srs_name;
  const BoundingBox            bounding_box;
  const bool                   debug_mode; // Flag to enable or disable debug mode
  nlohmann::json               json_data;
  JsonCache                    nowcast_cache; // Instance of JsonCache for caching nowcast data
};

} // namespace tridap
} // namespace adore
