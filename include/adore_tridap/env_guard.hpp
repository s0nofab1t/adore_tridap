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

  void
  set( const std::string& value )
  {
#ifdef _WIN32
    _putenv_s( var, value.c_str() );
#else
    ::setenv( var, value.c_str(), 1 );
#endif
  }

  void
  clear()
  {
#ifdef _WIN32
    _putenv_s( var, "" );
#else
    ::unsetenv( var );
#endif
  }

  ~EnvGuard()
  {
    if( had )
    {
#ifdef _WIN32
      _putenv_s( var, saved.c_str() );
#else
      ::setenv( var, saved.c_str(), 1 );
#endif
    }
    else
    {
#ifdef _WIN32
      _putenv_s( var, "" );
#else
      ::unsetenv( var );
#endif
    }
  }
}; // end of EnvGuard

} // namespace tridap
} // namespace adore
