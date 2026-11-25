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

#include "adore_tridap/config_weather_forecast_downloader.hpp"

#include <algorithm>

#include "adore_tridap/json_file_helpers.hpp"

namespace adore
{
namespace tridap
{

// Parameterized constructor
ConfigWeatherForecastDownloader::ConfigWeatherForecastDownloader( const std::string& config_path ) :
  config_path( config_path )
{
  nlohmann::json data;
  JsonFileHelpers::load( config_path, data, "ConfigWeatherForecastDownloader::load(" + config_path + ")" );
  const auto& sources_json = data.value( "sources", nlohmann::json::object() );
  for( auto it = sources_json.begin(); it != sources_json.end(); ++it )
  {
    WeatherSourceConfig cfg;
    cfg.enabled   = it.value().value( "enabled", true );
    cfg.priority  = it.value().value( "priority", 99 );
    cfg.timeout_s = it.value().value( "timeout_s", 10L );
    sources.emplace( it.key(), cfg );
  }
  const auto logging_json = data.value( "logging", nlohmann::json::object() );
  logging_enabled         = logging_json.value( "enabled", true );
  logging_max_files       = logging_json.value( "max_files", std::size_t{ 100 } );
}

// Build the ordered source chain for this configuration
std::vector<std::pair<std::string, WeatherSourceConfig>>
ConfigWeatherForecastDownloader::build_source_chain() const
{
  static const std::vector<std::string>                    kKnownSources = { "noaa", "dwd", "open_meteo" };
  std::vector<std::pair<std::string, WeatherSourceConfig>> chain;
  for( const auto& name : kKnownSources )
  {
    WeatherSourceConfig cfg;
    const auto          it = sources.find( name );
    if( it != sources.end() )
    {
      cfg = it->second;
    }
    if( !cfg.enabled )
    {
      continue;
    }
    chain.emplace_back( name, cfg );
  }
  std::stable_sort( chain.begin(), chain.end(),
                    []( const std::pair<std::string, WeatherSourceConfig>& a, const std::pair<std::string, WeatherSourceConfig>& b ) {
                      return a.second.priority < b.second.priority;
                    } );
  return chain;
}

} // namespace tridap
} // namespace adore
