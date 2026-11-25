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

#include "adore_tridap/forecast_logger.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>

#include "adore_tridap/weather_forecast.hpp"

namespace adore
{
namespace tridap
{
namespace
{
// Process- and thread-unique suffix for the temp file so concurrent writes of the same path never collide
std::string
unique_suffix()
{
  static std::atomic<std::uint64_t> counter{ 0 };
  const auto                        ns
    = std::chrono::duration_cast<std::chrono::nanoseconds>( std::chrono::high_resolution_clock::now().time_since_epoch() ).count();
  const auto         tid = std::this_thread::get_id();
  std::ostringstream oss;
  oss << tid;
  std::string tid_str = oss.str();
  return std::to_string( ns ) + "_" + tid_str + "_" + std::to_string( counter.fetch_add( 1, std::memory_order_relaxed ) );
}

// Matches a filename against "prefix*....json" so pruning only touches files written by this logger
bool
matches_prefix_glob( const std::string& name, const std::string& prefix )
{
  if( name.size() < prefix.size() + 5 ) // needs room for ".json" (5 chars) after the prefix
  {
    return false;
  }
  return name.compare( 0, prefix.size(), prefix ) == 0 && name.compare( name.size() - 5, 5, ".json" ) == 0;
}
} // end of namespace

// Parameterized constructor
ForecastLogger::ForecastLogger( const bool enabled, const std::size_t max_files, const std::string& file_name_prefix ) :
  enabled( enabled ),
  max_files( max_files ),
  file_name_prefix( file_name_prefix.empty() ? std::string{ "weather_forecast_" } : file_name_prefix ),
  log_dir( resolve_log_dir() )
{
  if( enabled )
  {
    std::error_code ec;
    std::filesystem::create_directories( log_dir, ec ); // parents=True, exist_ok=True
    if( ec )
    {
      std::cerr << "ForecastLogger: failed to create log dir " << log_dir << ": " << ec.message() << std::endl;
    }
  }
}

// Log one forecast (writes weather_forecast_to_json(forecast))
void
ForecastLogger::log( const WeatherForecast& forecast )
{
  log_json( weather_forecast_to_json( forecast ) );
}

// Log a forecast that is already serialized as JSON (e.g. the downloader's json_data)
void
ForecastLogger::log_json( const nlohmann::json& forecast_json )
{
  if( !enabled )
  {
    return;
  }
  std::lock_guard<std::mutex> lock( mutex );
  if( forecast_json.empty() || !forecast_json.contains( "source" ) || !forecast_json.contains( "fetch_time_unix" ) )
  {
    std::cerr << "ForecastLogger: forecast JSON missing 'source'/'fetch_time_unix', skipping log.";
    return;
  }
  // int(forecast.fetch_time_unix) == truncation toward zero for the magnitude.
  const double       ts_double = forecast_json.at( "fetch_time_unix" ).get<double>();
  const std::int64_t ts        = static_cast<std::int64_t>( ts_double );
  const std::string  path
    = ( log_dir / ( file_name_prefix + std::to_string( ts ) + "_" + forecast_json.at( "source" ).get<std::string>() + ".json" ) ).string();
  write_atomic( path, forecast_json ); // indent=2, like Python´s json.dump(..., indent=2)
  prune();
}

// Prune the log directory down to `max_files` newest (by last-write time), scoped to `file_name_prefix`
void
ForecastLogger::prune() const
{
  std::vector<std::filesystem::path> files;
  std::error_code                    ec;
  for( auto it = std::filesystem::directory_iterator( log_dir, ec ); it != std::filesystem::directory_iterator(); ++it )
  {
    if( !it->is_regular_file() )
    {
      continue;
    }
    if( matches_prefix_glob( it->path().filename().string(), file_name_prefix ) )
    {
      files.push_back( it->path() );
    }
  }
  if( files.size() <= max_files )
  {
    return;
  }
  const std::size_t excess = files.size() - max_files; // like Python´s `len(files) - max_files`
  std::stable_sort( files.begin(), files.end(), []( const std::filesystem::path& a, const std::filesystem::path& b ) {
    return std::filesystem::last_write_time( a ) < std::filesystem::last_write_time( b );
  } );
  for( std::size_t i = 0; i < excess; ++i ) // Python´s `files[:excess]`, oldest first
  {
    std::error_code ece;
    std::filesystem::remove( files[i], ece );
  }
}

// Resolves the directory to save the log files (containing downloaded weather reports)
std::filesystem::path
ForecastLogger::resolve_log_dir()
{
  const char*           ros_home = std::getenv( "ROS_HOME" );
  std::filesystem::path base;
  if( ros_home != nullptr && ros_home[0] != '\0' )
  {
    base = ros_home;
  }
  else
  {
    const char* home  = std::getenv( "HOME" );
    base              = ( home != nullptr && home[0] != '\0' ) ? std::filesystem::path( home ) : std::filesystem::temp_directory_path();
    base             /= ".ros";
  }
  return base / "weather_forecasts";
}

// Write the JSON content into the file given by the path in an atomic manner
void
ForecastLogger::write_atomic( const std::string& path, const nlohmann::json& content ) const
{
  const std::string content_str = content.dump( 2 ); // no newline at the end (like Python json.dump)
  const std::string tmp         = path + "." + unique_suffix() + ".tmp";
  {
    std::ofstream f( tmp, std::ios::out | std::ios::trunc | std::ios::binary );
    if( !f.is_open() )
    {
      throw std::runtime_error( "ForecastLogger: could not open temp file " + tmp );
    }
    f << content_str;
    f.flush();
    if( !f )
    {
      throw std::runtime_error( "ForecastLogger: failed while writing temp file " + tmp );
    }
  }
  std::error_code ec;
  std::filesystem::rename( tmp, path, ec ); // atomic; replaces the target file atomically (no torn reads)
  if( ec )
  {
    std::error_code rm_ec;
    std::filesystem::remove( tmp, rm_ec );
    throw std::runtime_error( "ForecastLogger: rename of " + tmp + " -> " + path + " failed: " + ec.message() );
  }
}

} // namespace tridap
} // namespace adore
