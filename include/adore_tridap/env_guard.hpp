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

#include <cstdlib>
#include <string>

namespace adore
{
namespace tridap
{

// Temporarily sets (or clears) an environment variable and restores it on destruction
struct EnvGuard
{
  const char* var;
  std::string saved;
  bool        had = false;

  explicit EnvGuard( const char* v ) :
    var( v )
  {
    if( const char* old = std::getenv( v ) )
    {
      saved = old;
      had   = true;
    }
  }

  // No copying or moving
  EnvGuard( const EnvGuard& )            = delete;
  EnvGuard& operator=( const EnvGuard& ) = delete;
  EnvGuard( EnvGuard&& )                 = delete;
  EnvGuard& operator=( EnvGuard&& )      = delete;

  static void
  set_env( const char* var, const char* value )
  {
#ifdef _WIN32
    _putenv_s( var, value );
#else
    ::setenv( var, value, 1 );
#endif
  }

  static void
  unset_env( const char* var )
  {
#ifdef _WIN32
    _putenv_s( var, "" );
#else
    ::unsetenv( var );
#endif
  }

  void
  set( const std::string& value )
  {
    set_env( var, value.c_str() );
  }

  void
  clear()
  {
    unset_env( var );
  }

  ~EnvGuard()
  {
    if( had )
      set_env( var, saved.c_str() );
    else
      unset_env( var );
  }
}; // end of EnvGuard

} // namespace tridap
} // namespace adore
