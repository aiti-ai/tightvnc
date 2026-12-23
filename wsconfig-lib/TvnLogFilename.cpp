// Copyright (C) 2010,2011,2012 GlavSoft LLC.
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

#include "TvnLogFilename.h"

#include "win-system/Environment.h"
#include "log-writer/SharedLogDirectories.h"
#include "tvnserver-app/NamingDefs.h"

TvnLogFilename::TvnLogFilename()
{
}

void TvnLogFilename::queryLogFileDirectory(bool forService,
                                           bool shareToAll,
                                           StringStorage *logFileDirectory)
{
  if (shareToAll) {
    StringStorage fileName;
    SharedLogDirectories::describeLog(forService, logFileDirectory, &fileName);
    return;
  }
  queryPrivateLogDirectory(logFileDirectory);
}

void TvnLogFilename::queryPrivateLogDirectory(StringStorage *logFileDirectory)
{
  StringStorage specialFolder(_T(""));

  Environment::getSpecialFolderPath(Environment::APPLICATION_DATA_SPECIAL_FOLDER, &specialFolder);

  logFileDirectory->format(_T("%s\\%s"),
                           specialFolder.getString(),
                           LogNames::LOG_DIR_NAME);
}
