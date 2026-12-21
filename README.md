# Library for Access to the Transportation Infrastructure Data Platform (TRIDAP)

## Overview
The **TRIDAP Library** provides access to REST interfaces of the Transportation Infrastructure Data Platform (TRIDAP) of DLR-TS. It includes a module for the download of maps (completed), and a preliminary module for querying a nowcast service (work in progress). It will be extended when new services become available on TRIDAP.

---

## Features
- **Caching of downloaded or queried JSON data**:
  - A transparent, two-level RAM and disk cache helps to speed up server access, and may also help in situations without internet connection.
- **Wrapper to libcurl, the well-known client-side URL transfer library**:
  - A convenient C++ wrapper to libcurl's C API.
- **Map Downloading and Parsing**:
  - A tool for downloading and parsing maps, including Road2Simulation (R2S) format support.
- **Downloading of Weather Forecasts**:
  - A tool for downloading weather forecasts (hourly forecasts, 48h). Uses the same sources as `adore/ros2_workspace/src/adore_interfaces/weather_service_interface` (DWD via Bright Sky, NOAA, Open-Meteo). As soon as available, a TRIDAP weather API will be added as a source.
- **Downloading of Current Weather Data**:
  - A tool for downloading current weather data. Uses the same sources as `adore/ros2_workspace/src/adore_interfaces/weather_service_interface` (DWD via Bright Sky, NOAA, Open-Meteo). As soon as available, a TRIDAP weather API will be added as a source.
- **Nowcast Queries**:
  - A preliminary tool for querying a nowcast service (work in progress).


---

## Included Modules

### Bounding Box Representation
**File:** `bounding_box.hpp`
- Defines a rectangular geographical border, known as a bounding box, together with the used spatial reference system (SRS).
- Provides methods for a sanity check on the provided coordinates to ensure they form a valid bounding box, and for textual representation as required in a typical WFS/WMS query.

### Configuration
**Files:** `config.hpp`, `config_map_downloader.hpp`, `config_nowcast.hpp`
- Implements the basic configuration required for a WFS/WMS access, stored in a JSON file. Based on that, configurations for the download of maps and for querying the nowcast service are implemented.

### cURL Wrapper
**File:** `curl_wrapper.hpp`
- Implements a convenient C++ wrapper to libcurl's C API.

### JSON Cache
**File:** `json_cache.hpp`
- Implements a two-level RAM and disk cache for caching of downloaded or queried JSON data. This helps to speed up server access, and may also help in situations without internet connection.

### JSON Helpers
**File:** `json_helpers.hpp`
- Implements a small tool for handling optional values and for loading and saving JSON files.

### Test Program Helpers
**File:** `helpers.hpp`
- Implements three helper functions useful in test programs, including a function to extract the module name from the path of the executable, to modify a filename by replacing the last dot with an underscore and appending a new end with suffix, and to compare two files for identical content.

### Environment Guard
**File:** `env_guard.hpp`
- An RAII helper for temporarily modifying environment variables—ideal for unit tests. Captures the initial state of an environment variable upon construction and automatically restores it when going out of scope (destruction).

**Methods:**
  - `EnvGuard(const char* v)` – Saves the current value of the environment variable `v`.
  - `set(const std::string& value)` – Temporarily sets the variable to a new value.
  - `clear()` – Temporarily unsets or clears the variable.

### Map Downloader
**File:** `map_downloader.hpp`
- Handles the download of map data from a Web Feature Service (WFS).
- Includes support for parsing the Road2Simulation (R2S) format.

### Weather Forecast Downloader
**File:** `weather_forecast_downloader.hpp`
- A tool for downloading weather forecasts (hourly forecasts, 48h).
- Uses the same sources as `adore/ros2_workspace/src/adore_interfaces/weather_service_interface` (DWD via Bright Sky, NOAA, Open-Meteo).
- Includes logging of the downloaded weather forecasts (see `forecast_logger.hpp`)

### Current Weather Downloader
**File:** `current_weather_downloader.hpp`
- A tool for downloading current weather data.
- Uses the same sources as the weather forecast downloader, i.e., same as `adore/ros2_workspace/src/adore_interfaces/weather_service_interface` (DWD via Bright Sky, NOAA, Open-Meteo).

### Nowcast Queries
**File:** `nowcast.hpp`
- Implements a preliminary tool for querying a nowcast service (work in progress).

---
