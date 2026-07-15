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
#include "adore_tridap/config.hpp"

namespace adore
{
namespace tridap
{

/**
 * @brief Class to handle the configuration for the nowcast, stored in a JSON file 
 */
class ConfigNowcast : public Config
{
public:

  const std::string layer_name_nowcast;

  /** @brief Parameterized constructor that initializes the configuration from a JSON file
   * @param[in] filename Path to the JSON file
   */
  ConfigNowcast( const std::string& filename );
};

} // namespace tridap
} // namespace adore