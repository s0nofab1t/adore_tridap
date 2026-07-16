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

#include "adore_tridap/config_map_downloader.hpp"

namespace adore
{
namespace tridap
{

// Parameterized constructor that initializes the configuration from a JSON file
ConfigMapDownloader::ConfigMapDownloader( const std::string& filename ) : 
  Config( filename ),
  layer_name_reference_lines( props[ "reference_lines" ] ),
  layer_name_lane_borders( props[ "laneborders" ] ),
  reference_line_filename( props[ "output" ].get<std::string>() + ".rjson" ),
  lane_border_filename( props[ "output" ].get<std::string>() + ".ljson" )
{
}

} // namespace tridap
} // namespace adore
