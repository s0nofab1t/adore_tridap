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

#include "adore_tridap/weather_forecast_downloader.hpp"

#include <cmath>

#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <iomanip>
#include <iostream>
#include <sstream>

#include "adore_tridap/json_file_helpers.hpp"

namespace adore
{
namespace tridap
{
namespace
{
// Converts a std::time_t to an ISO-8601 UTC string of the form "YYYY-MM-DDTHH:MM:SS"
std::string
iso_utc( const std::time_t time )
{
  std::tm tm_value{};
  gmtime_r( &time, &tm_value );
  char buffer[32];
  std::strftime( buffer, sizeof( buffer ), "%Y-%m-%dT%H:%M:%S", &tm_value );
  return std::string( buffer );
}

// Extracts the `forecastHourly` URL from a NOAA "points" response
bool
extract_forecast_url( const nlohmann::json& points_json, std::string& forecast_url )
{
  try
  {
    forecast_url = points_json["properties"]["forecastHourly"].get<std::string>();
  }
  catch( const nlohmann::json::exception& )
  {
    return false;
  }
  return !forecast_url.empty();
}

// Safely reads a double from a JSON value (non-numbers / out-of-range become 0.0)
double
to_double( const nlohmann::json& value )
{
  return value.is_number() ? value.get<double>() : 0.0;
}

// Rounds to one decimal place, mirroring the Python `round(x, 1)`
double
round_one( double value )
{
  return std::round( value * 10.0 ) / 10.0;
}
} // end of namespace

// Parameterized constructor #1: using a configuration object
WeatherForecastDownloader::WeatherForecastDownloader( const ConfigWeatherForecastDownloader& cfg ) :
  cfg( cfg ),
  debug_mode( false ),
  logger( std::make_unique<ForecastLogger>( cfg.get_logging_enabled(), cfg.get_logging_max_files() ) )
{
  curl_wrapper = CurlWrapper::make( false, false, debug_mode );

  if( curl_wrapper )
  {
    curl_wrapper->set_general_options();
  }
}

// Parameterized constructor #2: explicit curl global init/cleanup
// and debug flags. Use this from standalone test programs that let the internal curl
// wrapper initialize/cleanup cURL globally (pass true, true, true).
WeatherForecastDownloader::WeatherForecastDownloader( const ConfigWeatherForecastDownloader& cfg, const bool curl_global_init,
                                                      const bool curl_global_cleanup, const bool debug_mode ) :
  cfg( cfg ),
  debug_mode( debug_mode ),
  logger( std::make_unique<ForecastLogger>( cfg.get_logging_enabled(), cfg.get_logging_max_files() ) )
{
  curl_wrapper = CurlWrapper::make( curl_global_init, curl_global_cleanup, debug_mode );

  if( curl_wrapper )
  {
    curl_wrapper->set_general_options();
  }
}

// Parameterized constructor #3: loading the configuration from a `..._config.json` file
WeatherForecastDownloader::WeatherForecastDownloader( const std::string& config_path ) :
  cfg( config_path ),
  debug_mode( false ),
  logger( std::make_unique<ForecastLogger>( cfg.get_logging_enabled(), cfg.get_logging_max_files() ) )
{
  curl_wrapper = CurlWrapper::make( false, false, debug_mode );

  if( curl_wrapper )
  {
    curl_wrapper->set_general_options();
  }
}

// Download a forecast for (lat, lon) using the configured source chain
bool
WeatherForecastDownloader::download( double latitude, double longitude )
{
  const std::vector<std::pair<std::string, WeatherSourceConfig>> chain = cfg.build_source_chain();
  if( chain.empty() )
  {
    std::cerr << "WeatherForecastDownloader::download: No enabled sources configured." << std::endl;
    return false;
  }
  for( const auto& [source_name, source_cfg] : chain )
  {
    if( debug_mode )
    {
      std::cout << "WeatherForecastDownloader::download: Trying source '" << source_name << "' (priority " << source_cfg.priority << ")."
                << std::endl;
    }
    if( download_from( source_name, latitude, longitude ) )
    {
      if( debug_mode )
      {
        std::cout << "WeatherForecastDownloader::download: Forecast obtained from '" << source_name << "'." << std::endl;
      }
      if( download_from( source_name, latitude, longitude ) )
      {
        return true;
      }
      return true;
    }
  }
  std::cerr << "WeatherForecastDownloader::download: None of the configured sources produced a forecast." << std::endl;
  return false;
}

// Downloads from a single source by name (bypasses the source chain)
bool
WeatherForecastDownloader::download_from( const std::string& source, double latitude, double longitude )
{
  bool ret;
  if( !set_configured_timeout( source ) )
  {
    return false;
  }
  if( source == "noaa" )
  {
    ret = fetch_noaa( latitude, longitude );
    if( debug_mode )
    {
      // Debugging line to see the JSON data being pretty printed
      std::cout << "WeatherForecastDownloader::download_from: Pretty printing json data." << std::endl;
      if( json_data.empty() )
      {
        std::cerr << "WeatherForecastDownloader::download_from: No forecast data to pretty print." << std::endl;
        return false; // Return false if there is no data to pretty print
      }
      std::cout << json_data.dump( 4 ) << std::endl; // pretty print the json data
    }
    return ret;
  }
  std::string url;
  if( source == "dwd" )
  {
    url = dwd_url( latitude, longitude );
  }
  else if( source == "open_meteo" )
  {
    url = open_meteo_url( latitude, longitude );
  }
  else
  {
    std::cerr << "WeatherForecastDownloader::download_from: Unknown source '" << source << "'" << std::endl;
    return false;
  }
  std::string body;
  if( !http_get( url, body ) )
  {
    return false;
  }
  ret = ( source == "dwd" ) ? parse_dwd( body, latitude, longitude ) : parse_open_meteo( body, latitude, longitude );
  if( debug_mode )
  {
    // Debugging line to see the JSON data being pretty printed
    std::cout << "WeatherForecastDownloader::download_from: Pretty printing json data." << std::endl;
    if( json_data.empty() )
    {
      std::cerr << "WeatherForecastDownloader::download_from: No forecast data to pretty print." << std::endl;
      return false; // Return false if there is no data to pretty print
    }
    std::cout << json_data.dump( 4 ) << std::endl; // pretty print the json data
  }
  if( ret && !json_data.empty() )
  {
    logger->log_json( json_data ); // json_data hat nach parse "source" + "fetch_time_unix"
  }
  return ret;
}

// Parse a NOAA forecast response into the member JSON
bool
WeatherForecastDownloader::parse_noaa( const std::string& raw_json, double latitude, double longitude )
{
  nlohmann::json data;
  try
  {
    data = nlohmann::json::parse( raw_json );
  }
  catch( const nlohmann::json::exception& e )
  {
    std::cerr << "WeatherForecastDownloader::parse_noaa: JSON parse failed: " << e.what() << std::endl;
    return false;
  }

  if( !data.contains( "properties" ) || !data["properties"].contains( "periods" ) || !data["properties"]["periods"].is_array() )
  {
    std::cerr << "WeatherForecastDownloader::parse_noaa: 'properties.periods' is missing or not an array." << std::endl;
    return false;
  }

  WeatherForecast forecast;
  forecast.source           = "noaa";
  forecast.latitude         = latitude;
  forecast.longitude        = longitude;
  forecast.timezone         = "UTC";
  const double now          = static_cast<double>( std::time( nullptr ) );
  forecast.fetch_time_unix  = now;
  forecast.valid_until_unix = now + 3600.0 * 48.0;

  const nlohmann::json& periods = data["properties"]["periods"];
  const std::size_t     count   = std::min<std::size_t>( periods.size(), 48 );
  forecast.hourly.reserve( count );
  for( std::size_t i = 0; i < count; ++i )
  {
    const nlohmann::json& p        = periods[i];
    double                wind_kmh = 0.0;
    if( p.contains( "windSpeed" ) )
    {
      const std::string wind_raw = p["windSpeed"].get<std::string>();
      if( !wind_raw.empty() )
      {
        const char*  begin = wind_raw.c_str();
        char*        end   = nullptr;
        const double mph   = std::strtod( begin, &end );
        if( end != begin )
        {
          wind_kmh = mph * 1.60934;
        }
      }
    }
    double temperature_c = 0.0;
    if( p.contains( "temperature" ) )
    {
      const double      temp = p["temperature"].get<double>();
      const std::string unit = p.value( "temperatureUnit", "F" );
      temperature_c          = ( unit == "F" ) ? ( temp - 32.0 ) * 5.0 / 9.0 : temp;
    }
    double precipitation_probability = 0.0;
    if( p.contains( "probabilityOfPrecipitation" ) )
    {
      const nlohmann::json& pop = p["probabilityOfPrecipitation"];
      if( pop.is_object() && pop.contains( "value" ) )
      {
        precipitation_probability = to_double( pop["value"] );
      }
    }
    HourlyEntry entry;
    entry.time_iso                      = p.value( "startTime", "" );
    entry.temperature_c                 = round_one( temperature_c );
    entry.apparent_temperature_c        = round_one( temperature_c );
    entry.precipitation_mm              = 0.0;
    entry.precipitation_probability_pct = precipitation_probability;
    entry.wind_speed_kmh                = round_one( wind_kmh );
    entry.wind_direction_deg            = 0.0;
    entry.wind_gusts_kmh                = 0.0;
    entry.cloud_cover_pct               = 0.0;
    entry.visibility_m                  = 0.0;
    entry.weather_code                  = 0;
    entry.weather_description           = p.value( "shortForecast", "" );
    forecast.hourly.push_back( std::move( entry ) );
  }
  json_data = weather_forecast_to_json( forecast );
  return true;
}

// Parse a DWD (Bright Sky) response into the member JSON
bool
WeatherForecastDownloader::parse_dwd( const std::string& raw_json, double latitude, double longitude )
{
  nlohmann::json data;
  try
  {
    data = nlohmann::json::parse( raw_json );
  }
  catch( const nlohmann::json::type_error& e )
  {
    std::cerr << "WeatherForecastDownloader::parse_dwd: Type error (might happen if passed coordinates are outside Germany): " << e.what()
              << std::endl;
    return false;
  }
  catch( const nlohmann::json::exception& e )
  {
    std::cerr << "WeatherForecastDownloader::parse_dwd: JSON parse failed: " << e.what() << std::endl;
    return false;
  }
  catch( const std::exception& e )
  {
    std::cerr << "WeatherForecastDownloader::parse_dwd: Standard exception: " << e.what() << '\n';
    return false;
  }
  catch( ... )
  {
    std::cerr << "WeatherForecastDownloader::parse_dwd: Unknown error.";
    return false;
  }

  if( !data.contains( "weather" ) || !data["weather"].is_array() )
  {
    std::cerr << "WeatherForecastDownloader::parse_dwd: 'weather' is missing or not an array." << std::endl;
    return false;
  }

  WeatherForecast forecast;
  forecast.source    = "dwd";
  forecast.latitude  = latitude;
  forecast.longitude = longitude;

  const nlohmann::json& weather = data["weather"];
  forecast.hourly.reserve( weather.size() );
  for( const nlohmann::json& entry : weather )
  {
    try
    {
      const std::string condition = entry.value( "condition", "" );
      const std::string icon      = entry.value( "icon", "" );
      HourlyEntry       hour_entry;
      hour_entry.time_iso                      = entry.value( "timestamp", "" );
      hour_entry.temperature_c                 = to_double( entry.value( "temperature", 0.0 ) );
      hour_entry.apparent_temperature_c        = to_double( entry.value( "temperature", 0.0 ) );
      hour_entry.precipitation_mm              = to_double( entry.value( "precipitation", 0.0 ) );
      hour_entry.precipitation_probability_pct = to_double( entry.value( "precipitation_probability", 0.0 ) );
      hour_entry.wind_speed_kmh                = to_double( entry.value( "wind_speed", 0.0 ) );
      hour_entry.wind_direction_deg            = to_double( entry.value( "wind_direction", 0.0 ) );
      hour_entry.wind_gusts_kmh                = to_double( entry.value( "wind_gust_speed", 0.0 ) );
      hour_entry.cloud_cover_pct               = to_double( entry.value( "cloud_cover", 0.0 ) );
      hour_entry.visibility_m                  = to_double( entry.value( "visibility", 0.0 ) );
      hour_entry.weather_code                  = 0;
      hour_entry.weather_description           = condition.empty() ? icon : condition;
      forecast.hourly.push_back( std::move( hour_entry ) );
    }
    catch( const nlohmann::json::type_error& e )
    {
      std::cerr << "WeatherForecastDownloader::parse_dwd: Type error (might happen if passed coordinates are outside Germany): " << e.what()
                << std::endl;
      return false;
    }
    catch( const nlohmann::json::exception& e )
    {
      std::cerr << "WeatherForecastDownloader::parse_dwd: JSON parse failed: " << e.what() << std::endl;
      return false;
    }
    catch( const std::exception& e )
    {
      std::cerr << "WeatherForecastDownloader::parse_dwd: Standard exception: " << e.what() << '\n';
      return false;
    }
    catch( ... )
    {
      std::cerr << "WeatherForecastDownloader::parse_dwd: Unknown error.";
      return false;
    }
  }

  std::string timezone = "UTC";
  if( data.contains( "sources" ) && data["sources"].is_array() && !data["sources"].empty() )
  {
    const nlohmann::json& source = data["sources"][0];
    if( source.is_object() )
    {
      timezone = source.value( "timezone", "UTC" );
    }
  }
  forecast.timezone         = timezone;
  const double now          = static_cast<double>( std::time( nullptr ) );
  forecast.fetch_time_unix  = now;
  forecast.valid_until_unix = now + 3600.0 * 48.0;

  json_data = weather_forecast_to_json( forecast );
  return true;
}

// Parse an Open-Meteo response into the member JSON
bool
WeatherForecastDownloader::parse_open_meteo( const std::string& raw_json, double latitude, double longitude )
{
  nlohmann::json data;
  try
  {
    data = nlohmann::json::parse( raw_json );
  }
  catch( const nlohmann::json::exception& e )
  {
    std::cerr << "WeatherForecastDownloader::parse_open_meteo: JSON parse failed: " << e.what() << std::endl;
    return false;
  }

  if( !data.contains( "hourly" ) || !data["hourly"].is_object() )
  {
    std::cerr << "WeatherForecastDownloader::parse_open_meteo: 'hourly' is missing or not an object." << std::endl;
    return false;
  }

  WeatherForecast forecast;
  forecast.source           = "open_meteo";
  forecast.latitude         = data.value( "latitude", latitude );
  forecast.longitude        = data.value( "longitude", longitude );
  forecast.timezone         = data.value( "timezone", "UTC" );
  const double now          = static_cast<double>( std::time( nullptr ) );
  forecast.fetch_time_unix  = now;
  forecast.valid_until_unix = now + 3600.0 * 48.0;

  const nlohmann::json& hourly = data["hourly"];
  const nlohmann::json& times  = hourly.value( "time", nlohmann::json::array() );
  const std::size_t     count  = times.is_array() ? times.size() : 0;

  const auto column = [&hourly]( const std::string& key ) -> const nlohmann::json& {
    static const nlohmann::json empty;
    return hourly.contains( key ) ? hourly.at( key ) : empty;
  };
  const auto read_at = []( const nlohmann::json& arr, std::size_t i ) -> const nlohmann::json& {
    static const nlohmann::json null_value;
    return ( i < arr.size() ) ? arr[i] : null_value;
  };

  forecast.hourly.reserve( count );
  for( std::size_t i = 0; i < count; ++i )
  {
    HourlyEntry           entry;
    const nlohmann::json& time_value    = read_at( times, i );
    entry.time_iso                      = ( time_value.is_string() ) ? time_value.get<std::string>() : "";
    entry.temperature_c                 = to_double( read_at( column( "temperature_2m" ), i ) );
    entry.apparent_temperature_c        = to_double( read_at( column( "apparent_temperature" ), i ) );
    entry.precipitation_mm              = to_double( read_at( column( "precipitation" ), i ) );
    entry.precipitation_probability_pct = to_double( read_at( column( "precipitation_probability" ), i ) );
    entry.wind_speed_kmh                = to_double( read_at( column( "wind_speed_10m" ), i ) );
    entry.wind_direction_deg            = to_double( read_at( column( "wind_direction_10m" ), i ) );
    entry.wind_gusts_kmh                = to_double( read_at( column( "wind_gusts_10m" ), i ) );
    entry.cloud_cover_pct               = to_double( read_at( column( "cloud_cover" ), i ) );
    entry.visibility_m                  = to_double( read_at( column( "visibility" ), i ) );
    const nlohmann::json& codes         = column( "weather_code" );
    const nlohmann::json& code_value    = read_at( codes, i );
    entry.weather_code                  = ( code_value.is_number_integer() ) ? code_value.get<int>() : 0;
    entry.weather_description           = weather_code_description( entry.weather_code );
    forecast.hourly.push_back( std::move( entry ) );
  }

  json_data = weather_forecast_to_json( forecast );
  return true;
}

// Clears the member JSON data
void
WeatherForecastDownloader::unload()
{
  json_data.clear();
}

// Pretty prints the member JSON data
void
WeatherForecastDownloader::pretty_print() const
{
  std::cout << json_data.dump( 4 ) << std::endl;
}

// Saves the member JSON data to a file
void
WeatherForecastDownloader::save( const std::string& filename ) const
{
  JsonFileHelpers::save( json_data, filename, "WeatherForecastDownloader::save(" + filename + ")" );
}

// Loads a file into the member JSON data
void
WeatherForecastDownloader::load( const std::string& filename )
{
  JsonFileHelpers::load( filename, json_data, "WeatherForecastDownloader::load(" + filename + ")" );
}

// Sets the timeout in seconds for the whole request, as configured for the given source
bool
WeatherForecastDownloader::set_configured_timeout( const std::string& source_name )
{
  if( curl_wrapper )
  {
    const std::map<std::string, WeatherSourceConfig>& sources = cfg.get_sources();
    long                                              timeout_s;

    std::map<std::string, WeatherSourceConfig>::const_iterator pos = sources.find( source_name );
    if( pos == sources.end() )
    {
      std::cerr << "WeatherForecastDownloader::set_configured_timeout: Unknown source '" << source_name << "'" << std::endl;
      return false;
    }
    else
    {
      WeatherSourceConfig wscfg = pos->second;
      timeout_s                 = wscfg.timeout_s;
    }
    curl_wrapper->set_timeout( timeout_s );
  }
  return true;
}

// Performs the two-step NOAA request (points -> forecastHourly)
bool
WeatherForecastDownloader::fetch_noaa( double latitude, double longitude )
{
  std::string points_body;
  if( !http_get( noaa_points_url( latitude, longitude ), points_body ) )
  {
    return false;
  }
  nlohmann::json points;
  try
  {
    long http_code = 0;
    if( curl_wrapper->response_code( http_code ) != CURLE_OK )
    {
      std::cerr << "WeatherForecastDownloader::fetch_noaa: Could not retrieve HTTP response code." << std::endl;
      return false;
    }

    if( http_code == 200 ) // HTTP OK
    { 
      try
      {
        points = nlohmann::json::parse( points_body );
      }
      catch( const nlohmann::json::parse_error& e )
      {
        std::cerr << "WeatherForecastDownloader::fetch_noaa: Failed to parse points response." << std::endl;
        return false;
      }
    }
    else
    {
      std::cerr << "WeatherForecastDownloader::fetch_noaa: Bad HTTP response code (might be an invalid geoposition for this service)."
                << std::endl;
      return false;
    }
  }
  catch( const nlohmann::json::exception& e )
  {
    std::cerr << "WeatherForecastDownloader::fetch_noaa: Failed to parse points response." << std::endl;
    return false;
  }
  std::string forecast_url;
  if( !extract_forecast_url( points, forecast_url ) )
  {
    std::cerr << "WeatherForecastDownloader::fetch_noaa: No forecastHourly URL in points response." << std::endl;
    return false;
  }
  std::string forecast_body;
  if( !http_get( forecast_url, forecast_body ) )
  {
    return false;
  }
  return parse_noaa( forecast_body, latitude, longitude );
}

// Builds the NOAA points URL, rounded to 4 decimals like the Python source
std::string
WeatherForecastDownloader::noaa_points_url( double latitude, double longitude )
{
  std::ostringstream oss;
  oss << std::fixed << std::setprecision( 4 ) << "https://api.weather.gov/points/" << latitude << ',' << longitude;
  return oss.str();
}

// Builds the Bright Sky (DWD) weather URL with start/end date params
std::string
WeatherForecastDownloader::dwd_url( double latitude, double longitude )
{
  const std::time_t  now = std::time( nullptr );
  std::ostringstream oss;
  oss << "https://api.brightsky.dev/weather?lat=" << latitude << "&lon=" << longitude << "&date=" << iso_utc( now )
      << "&last_date=" << iso_utc( now + 48 * 3600 );
  return oss.str();
}

// Builds the Open-Meteo forecast URL
std::string
WeatherForecastDownloader::open_meteo_url( double latitude, double longitude )
{
  std::ostringstream oss;
  oss << "https://api.open-meteo.com/v1/forecast?latitude=" << latitude << "&longitude=" << longitude
      << "&hourly=temperature_2m,apparent_temperature,precipitation,precipitation_probability,"
         "wind_speed_10m,wind_direction_10m,wind_gusts_10m,cloud_cover,visibility,weather_code"
      << "&forecast_days=2&wind_speed_unit=kmh&timezone=UTC";
  return oss.str();
}

// Fetches a URL via cURL, returning the response body in `out_body`
bool
WeatherForecastDownloader::http_get( const std::string& url, std::string& out_body )
{
  if( !curl_wrapper )
  {
    std::cerr << "WeatherForecastDownloader::http_get: cURL wrapper is not initialized." << std::endl;
    return false;
  }
  if( curl_wrapper->download( url ) != CURLE_OK )
  {
    std::cerr << "WeatherForecastDownloader::http_get: cURL download failed for URL: " << url << std::endl;
    return false;
  }
  out_body = curl_wrapper->get_read_buffer();
  if( debug_mode )
  {
    std::cout << "WeatherForecastDownloader::http_get: Received " << out_body.size() << " bytes from " << url << std::endl;
  }
  return true;
}

} // namespace tridap
} // namespace adore
