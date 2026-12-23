// Copyright (C) 2026 GlavSoft LLC.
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

#ifndef __SHAREDLOGDIRECTORIES_H__
#define __SHAREDLOGDIRECTORIES_H__

#include "util/winhdr.h"

class StringStorage;

namespace SharedLogDirectories
{
  const ACCESS_MASK LegacyWriteAccess = FILE_ADD_FILE | FILE_ADD_SUBDIRECTORY |
                                        FILE_WRITE_ATTRIBUTES | FILE_WRITE_EA;
  const ACCESS_MASK LegacyDeleteAccess = DELETE | FILE_DELETE_CHILD;
  const ACCESS_MASK LegacySecurityAccess = WRITE_DAC | WRITE_OWNER;

  // Reports an operation failure independently of the file logger.
  void reportFailure(const wchar_t *message, DWORD error);

  // Prepares the machine directories under the Windows common data folder.
  DWORD prepare();
  // The caller supplies a verified common data handle on a volume with ACLs.
  DWORD prepare(HANDLE commonData);

  const unsigned int LegacyLogCount = 6;
  struct LegacyLogIssue
  {
    const wchar_t *name;
    const wchar_t *operation;
    DWORD error;
    bool exposed;
  };

  struct LegacyDirectoryCleanup
  {
    wchar_t path[MAX_PATH + 9]; // Space for the separator and "TightVNC".
    bool deletionUnconfirmed;
    ACCESS_MASK unsafeAccess;
    DWORD accessError;
    const wchar_t *accessNote;
    LegacyLogIssue logs[LegacyLogCount];
  };

  // Success confirms root removal. A retained root can also have security or log issues.
  DWORD cleanUpLegacyDirectory(LegacyDirectoryCleanup *cleanup);

  // Resolves the log directory and name for display without opening any files.
  DWORD describeLog(bool forService, StringStorage *directory, StringStorage *fileName);
  // Rotates the backups and returns a newly created log handle to the caller.
  DWORD openLog(bool forService, HANDLE *log);
  // Operates within an already verified log directory. A null SID selects
  // the machine log policy, otherwise the SID owns the application log.
  DWORD openLogFile(HANDLE directory, const wchar_t *stem, PSID user, HANDLE *log,
                    const wchar_t *directoryPath = 0);
}

#endif // __SHAREDLOGDIRECTORIES_H__
