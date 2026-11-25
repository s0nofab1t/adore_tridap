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

#include "adore_tridap/nowcast.hpp"

#include <chrono>
#include <iomanip>
#include <iostream>
#include <string>

namespace adore
{
namespace tridap
{

// Convenience constructor for Nowcast using a configuration object
Nowcast::Nowcast( const ConfigNowcast& cfg, const std::string& file_cache_path ) :
  server_url( cfg.server_url ),
  project_name( cfg.project_name ),
  layer_name_nowcast( cfg.layer_name_nowcast ),
  bounding_box( cfg.bbox ),
  debug_mode( false )
{
  nowcast_cache.set_debug_mode( debug_mode );
  nowcast_cache.set_up_file_cache_path( file_cache_path );
  curl_wrapper = CurlWrapper::make( false, false, debug_mode );
  if( curl_wrapper )
  {
    curl_wrapper->set_general_options( cfg.username, cfg.password );
  }
}

// Parameterized constructor for Nowcast
Nowcast::Nowcast( const std::string& server_url, const std::string& username, const std::string& password, const std::string& project_name,
                  const std::string& srs_name, const BoundingBox& bounding_box, const std::string& layer_name_nowcast,
                  const std::string& file_cache_path, const bool curl_global_init, const bool curl_global_cleanup, const bool debug_mode ) :
  server_url( server_url ),
  project_name( project_name ),
  srs_name( srs_name ),
  bounding_box( bounding_box ),
  layer_name_nowcast( layer_name_nowcast ),
  debug_mode( debug_mode )
{
  nowcast_cache.set_debug_mode( debug_mode );
  nowcast_cache.set_up_file_cache_path( file_cache_path );

  curl_wrapper = CurlWrapper::make( curl_global_init, curl_global_cleanup, debug_mode );
  if( curl_wrapper )
  {
    curl_wrapper->set_general_options( username, password );
  }
}

std::string
Nowcast::now( const bool debug_mode )
{
  // Fetch the current system time
  auto now = std::chrono::system_clock::now();

  // Convert the time to the C time format (std::time_t)
  std::time_t time = std::chrono::system_clock::to_time_t( now );

  // Use gmtime für UTC (inserts a required 'Z' at the end of the ISO-string)
  std::tm* utc_time = std::gmtime( &time );

  // Format the time as a string in the desired format (ISO 8601, e.g. "2024-06-01T12:00:00Z")
  std::stringstream ss;

  // C17 style formatting using std::put_time
  ss << std::put_time( utc_time, "%FT%TZ" ); // %F = YYYY-MM-DD, %T = HH:MM:SS

  // Debugging line to see the formatted time string
  if( debug_mode )
  {
    std::cout << "Nowcast::now: Formatted UTC time string: " << ss.str() << std::endl;
  }

  return ss.str();
}

// Method for querying a specific nowcast layer
double
Nowcast::query( const std::string& layer_name, const std::string& time )
{
  // Construct a unique key for the cache based on the request parameters (incl. bounding, its CRS, and the requested time)
  std::string url_key = server_url + project_name + "/" + layer_name + "&" + bounding_box.to_string() + "&" + time;
  // Check if the nowcast data is already in the cache
  auto cached_nowcast = nowcast_cache.try_get( url_key );
  if( cached_nowcast != nullptr )
  {
    // If the nowcast data is found in the cache, load it from there
    json_data = *cached_nowcast;
    if( debug_mode )
    {
      // Debugging line to see the key being requested from cache
      std::cout << "Nowcast::query: Nowcast data found in cache for key: " << url_key << std::endl;
      // Debugging line to see the JSON data being pretty printed
      std::cout << "Nowcast::query: Pretty printing cached nowcast data." << std::endl;
      std::cout << json_data.dump( 4 ) << std::endl; // pretty print the json data
    }
    if( json_data.empty() )
    {
      std::cerr << "Nowcast::query: No nowcast data to pretty print." << std::endl;
      return -1.0; // Return -1.0 if there is no data to pretty print
    }
    return pull_result(); // Extract the thunderstorm probability from the JSON data
  }
  // Loading a nowcast as JSON from a WMS (Web Map Service) server
  // Using cURL to perform the HTTP request and retrieve the JSON data
  if( curl_wrapper )
  {
    assert( curl_wrapper->get_curl() != nullptr ); // by this point curl must be initialized
    // Set cURL options
    std::string url = server_url + project_name + "/wms?service=WMS&version=1.1.1&request=GetFeatureInfo&query_layers=" + layer_name
                    + "&layers=" + layer_name + "&info_format=application/json&feature_count=50&X=50&Y=50&srs=" + bounding_box.get_crs()
                    + "&width=101&height=101&bbox=" + std::to_string( bounding_box.get_min_lat() ) + ","
                    + std::to_string( bounding_box.get_min_lon() ) + "," + std::to_string( bounding_box.get_max_lat() ) + ","
                    + std::to_string( bounding_box.get_max_lon() ) + "&time=" + time;
    if( debug_mode )
    {
      // Debugging line to see the constructed URL
      std::cout << "Nowcast::query: Constructed URL: " << url << std::endl;
    }
    if( curl_wrapper->download( url ) != CURLE_OK )
    {
      std::cerr << "Nowcast::query: cURL download failed for URL: " << url << std::endl;
      return -1.0; // Return -1.0 if the cURL download fails
    }
    const std::string& json_str = curl_wrapper->get_read_buffer();
    if( debug_mode )
    {
      // Debugging line to see the JSON string being downloaded
      std::cout << "Nowcast::query: Downloaded JSON string: " << json_str << std::endl;
    }
    json_data = nlohmann::json::parse( json_str ); // parse into member json_data
    // Put the nowcast into the cache
    nowcast_cache.put( url_key, json_data );
    if( debug_mode )
    {
      // Debugging line to see the key being saved to cache
      std::cout << "Nowcast::query: Nowcast put into cache for key: " << url_key << std::endl;
    }

    // An expected response looks like:
    // {
    // "crs": null,
    // "features": [
    //     {
    //         "geometry": null,
    //         "id": "",
    //         "properties": {
    //             "thunderstorm_probability": 0.0016004316275939345
    //         },
    //         "type": "Feature"
    //     }
    // ],
    // "numberReturned": 1,
    // "timeStamp": "2026-07-10T12:02:33.920Z",
    // "totalFeatures": "unknown",
    // "type": "FeatureCollection"
    // }

    // Parse the JSON response to extract the thunderstorm probability value
    if( debug_mode )
    {
      // Debugging line to see the JSON data being pretty printed
      std::cout << "Nowcast::query: Pretty printing nowcast data." << std::endl;
      if( json_data.empty() )
      {
        std::cerr << "Nowcast::query: No nowcast data to pretty print." << std::endl;
        return -1.0; // Return -1.0 if there is no data to pretty print
      }
      std::cout << json_data.dump( 4 ) << std::endl; // pretty print the json data
    }
    return pull_result(); // Extract the thunderstorm probability from the JSON data
  }
  std::cerr << "Nowcast::query: cURL wrapper and cURL are not initialized." << std::endl;
  return -1.0; // Return -1.0 if cURL is not initialized
}

// Method for querying the nowcast layer for the current time
double
Nowcast::query( const std::string& time )
{
  return query( layer_name_nowcast, time );
}

// Private method to extract the thunderstorm probability result from the JSON data
double
Nowcast::pull_result()
{
  try
  {
    if( json_data.contains( "features" ) && json_data["features"].is_array() && !json_data["features"].empty()
        && json_data["features"][0].contains( "properties" )
        && json_data["features"][0]["properties"].contains( "thunderstorm_probability" ) )
    {
      return json_data["features"][0]["properties"]["thunderstorm_probability"].get<double>();
    }
    else
    {
      std::cerr << "Nowcast::pull_result: JSON response does not contain expected structure." << std::endl;
      return -1.0; // Return -1.0 if the expected structure is not found
    }
  }
  catch( const nlohmann::json::exception& e )
  {
    std::cerr << "Nowcast::pull_result: JSON parsing error: " << e.what() << std::endl;
    return -1.0; // Return -1.0 if there is a JSON parsing error
  }
}

} // namespace tridap
} // namespace adore
