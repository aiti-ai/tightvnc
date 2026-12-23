// Copyright (C) 2008,2009,2010,2011,2012 GlavSoft LLC.
// All rights reserved.
//
//-------------------------------------------------------------------------
// This file is part of the TightVNC software.  Please visit our Web site:
//
//                       http://www.tightvnc.com/
//
// This program is free software; you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation; either version 2 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License along
// with this program; if not, write to the Free Software Foundation, Inc.,
// 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
//-------------------------------------------------------------------------
//

#ifndef _CONFIGURATOR_H_
#define _CONFIGURATOR_H_

#include "config-lib/SettingsManager.h"

#include "PortMappingContainer.h"
#include "IpAccessControl.h"
#include "ServerConfig.h"
#include "ConfigReloadListener.h"
#include "RegistrySecurityAttributes.h"

#include "util/ListenerContainer.h"

class Configurator : public ListenerContainer<ConfigReloadListener *>
{
public:
  Configurator(bool isConfiguringService);
  virtual ~Configurator();

public:

  bool getServiceFlag() { return m_isConfiguringService; }
  void setServiceFlag(bool asService) { m_isConfiguringService = asService; }

  bool load();
  bool save();

  bool isConfigLoadedPartly() { return m_isConfigLoadedPartly; }

  //
  // Get global configurator method
  //

  static Configurator *getInstance();
  static void setInstance(Configurator *conf);

  //
  // Controlled configuration (INI file + command-line overrides).
  // App mode reads/writes <exe dir>\tvnserver.ini by default instead of the
  // registry; the service keeps using HKLM unless an INI is requested.
  //

  /** Use this INI file (path != 0) or auto-detect tvnserver.ini next to the exe (path == 0). */
  static void setIniFile(const TCHAR *path);
  /** Force the registry even when an INI file exists. */
  static void setForceRegistry(bool force);
  /** Override one configuration value for this process (name as in the INI/registry). */
  static void addOverride(const TCHAR *name, const TCHAR *value);
  static void clearOverrides();

  void notifyReload();

  //
  // Protected members read methods
  //

  ServerConfig *getServerConfig() { return &m_serverConfig; }

private:

  //
  // Serialize and deserialize methods
  //

  bool savePortMappingContainer(SettingsManager *sm);
  bool loadPortMappingContainer(SettingsManager *sm, PortMappingContainer *portMapping);

  bool saveIpAccessControlContainer(SettingsManager *sm);
  bool loadIpAccessControlContainer(SettingsManager *sm,
                                    IpAccessControl *ipContainer);

  bool saveServerConfig(SettingsManager *sm);
  bool loadServerConfig(SettingsManager *sm, ServerConfig *config);

  bool saveQueryConfig(SettingsManager *sm);
  bool loadQueryConfig(SettingsManager *sm, ServerConfig *config);

  bool saveInputHandlingConfig(SettingsManager *sm);
  bool loadInputHandlingConfig(SettingsManager *sm, ServerConfig *config);

  bool saveVideoRegionConfig(SettingsManager *sm);
  bool loadVideoRegionConfig(SettingsManager *sm, ServerConfig *config);

  bool save(SettingsManager *sm);
  bool load(SettingsManager *sm);

  bool load(bool forService);
  bool save(bool forService);

  /** INI path for this mode (empty = registry). */
  static StringStorage iniFilePath(bool forService);
protected:

  //
  // Server configuration
  //

  ServerConfig m_serverConfig;

  //
  // Is this flag is set configurator think than application run as service
  //

  bool m_isConfiguringService;
  bool m_isConfigLoadedPartly;

  //
  // Registry security attributes.
  //

  RegistrySecurityAttributes *m_regSA;

  //
  // Helper members
  //

  bool m_isFirstLoad;

  //
  // Global configurator object
  //

  static Configurator *s_instance;
  static LocalMutex m_instanceMutex;
};

#endif
