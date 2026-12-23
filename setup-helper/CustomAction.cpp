// Copyright (C) 2011,2012 GlavSoft LLC.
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

#include "win-system/RegistryKey.h"
#include "log-writer/SharedLogDirectories.h"
#include "MsiProperties.h"
#include "util/AnsiStringStorage.h"
#include "util/VncPassCrypt.h"
#include "server-config-lib/Configurator.h"
#include "config-lib/RegistrySettingsManager.h"
#include "tvnserver-app/NamingDefs.h"

#include <msiquery.h>
#include <shlwapi.h>
#include <algorithm>
//#include <wcautil.h>

const TCHAR SAS_REG_ENTRY[] = _T("SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Policies\\System");
const TCHAR SAS_REG_KEY[] = _T("SoftwareSASGeneration");

void allowSas()
{
  RegistryKey regKey(HKEY_LOCAL_MACHINE,
                     SAS_REG_ENTRY,
                     true);
  int sasValue = 0;
  regKey.getValueAsInt32(SAS_REG_KEY, &sasValue);
  sasValue |= 1;
  regKey.setValueAsInt32(SAS_REG_KEY, sasValue);
}

UINT __stdcall AllowSas(MSIHANDLE hInstall)
{
  allowSas();
  return ERROR_SUCCESS;
}

static void reportLogDirectory(MSIHANDLE hInstall, const wchar_t *message, DWORD error,
                               bool warning = true)
{
  if (warning) {
    SharedLogDirectories::reportFailure(message, error);
  }
  MSIHANDLE record = MsiCreateRecord(2);
  if (record != 0) {
    MsiRecordSetStringW(record, 0, error == ERROR_SUCCESS ? L"[1]." :
                         L"[1] (Windows error [2]). Server installation will continue.");
    MsiRecordSetStringW(record, 1, message);
    MsiRecordSetInteger(record, 2, error);
    MsiProcessMessage(hInstall, warning ? INSTALLMESSAGE(INSTALLMESSAGE_WARNING | MB_OK | MB_ICONWARNING)
                                        : INSTALLMESSAGE_INFO, record);
    MsiCloseHandle(record);
  }
}

UINT __stdcall PrepareSharedLogDirectories(MSIHANDLE hInstall)
{
  DWORD error = SharedLogDirectories::prepare();
  if (error != ERROR_SUCCESS) {
    reportLogDirectory(hInstall, L"Setup could not prepare the TightVNC2-Logs directories", error, false);
  }
  SharedLogDirectories::LegacyDirectoryCleanup legacy;
  error = SharedLogDirectories::cleanUpLegacyDirectory(&legacy);
  wchar_t message[MAX_PATH + 160];
  if (legacy.deletionUnconfirmed ||
      (error != ERROR_SUCCESS && error != ERROR_FILE_NOT_FOUND && error != ERROR_DIR_NOT_EMPTY)) {
    const wchar_t *reason = legacy.deletionUnconfirmed ? L"Setup could not confirm removal of" :
      error == ERROR_CANT_ACCESS_FILE ? L"Setup refused to remove a reparse point at" :
      error == ERROR_DIRECTORY ? L"Setup expected a directory at" :
      error == ERROR_ACCESS_DENIED ? L"Access denied while checking or removing" :
                                     L"Setup could not verify or remove";
    swprintf_s(message, L"%s \"%s\"", reason, legacy.path);
    reportLogDirectory(hInstall, message, error, false);
  }
  if (legacy.unsafeAccess != 0) {
    using namespace SharedLogDirectories;
    swprintf_s(message, L"Standard users retain %s%s%saccess to \"%s\"",
      (legacy.unsafeAccess & LegacyWriteAccess) != 0 ? L"write " : L"",
      (legacy.unsafeAccess & LegacyDeleteAccess) != 0 ? L"delete " : L"",
      (legacy.unsafeAccess & LegacySecurityAccess) != 0 ? L"security-control " : L"",
      legacy.path);
    reportLogDirectory(hInstall, message, legacy.accessError);
  }
  if (legacy.accessNote != 0) {
    swprintf_s(message, L"%s \"%s\"", legacy.accessNote, legacy.path);
    reportLogDirectory(hInstall, message, legacy.accessError, false);
  }
  for (unsigned int i = 0; i < SharedLogDirectories::LegacyLogCount; ++i) {
    const SharedLogDirectories::LegacyLogIssue &issue = legacy.logs[i];
    if (issue.name != 0) {
      swprintf_s(message, L"%s \"%s\\%s\"", issue.operation, legacy.path, issue.name);
      reportLogDirectory(hInstall, message, issue.error, issue.exposed);
    }
  }
  return ERROR_SUCCESS;
}

// FIXME: Code duplication: see the ControlApplication class.
void getCryptedPassword(UINT8 cryptedPass[8], const StringStorage *plainPass)
{
  // Get a copy of the password truncated at 8 characters.
  StringStorage copyOfPlainPass;
  plainPass->getSubstring(&copyOfPlainPass, 0, 7);
  // Convert from TCHAR[] to char[].
  // FIXME: Check exception catching.
  AnsiStringStorage ansiPass(&copyOfPlainPass);

  // Convert to a byte array.
  UINT8 byteArray[8] = {0, 0, 0, 0, 0, 0, 0, 0};
  size_t len = std::min(ansiPass.getLength(), (size_t)8);
  memcpy(byteArray, ansiPass.getString(), len);

  // Encrypt with a fixed key.
  VncPassCrypt::getEncryptedPass(cryptedPass, byteArray);
}

void writePasswordToRegistry(MSIHANDLE hInstall,
                             const TCHAR *registryPath,
                             const TCHAR *entryName)
{
  MsiProperties msiProp(hInstall);
  try {
    StringStorage plainPass;
    msiProp.getString(_T("CustomActionData"), &plainPass);

    UINT8 cryptedPass[8];
    getCryptedPassword(cryptedPass, &plainPass);

    RegistrySecurityAttributes registrySA;
    SECURITY_ATTRIBUTES *sa = 0;
    sa = registrySA.getServiceSA();
    HKEY rootKey = HKEY_LOCAL_MACHINE;
    RegistrySettingsManager sm(rootKey, registryPath, sa);

    if (!sm.setBinaryData(entryName, &cryptedPass[0], 8)) {
      throw Exception(_T("Can't write to the registry."));
    }

  } catch (Exception &e) {
    AnsiStringStorage ansiStr(&StringStorage(e.getMessage()));
    //WcaLog(LOGMSG_STANDARD, ansiStr.getString());
  }
}


UINT __stdcall SetRfbPassword(MSIHANDLE hInstall)
{
  try {
    writePasswordToRegistry(hInstall,
                            RegistryPaths::SERVER_PATH, _T("Password"));
  } catch (...) {
    return ERROR_INSTALL_FAILURE;
  }
  return ERROR_SUCCESS;
}

UINT __stdcall SetViewOnlyPassword(MSIHANDLE hInstall)
{
  try {
    writePasswordToRegistry(hInstall,
                            RegistryPaths::SERVER_PATH, _T("PasswordViewOnly"));
  } catch (...) {
    return ERROR_INSTALL_FAILURE;
  }
  return ERROR_SUCCESS;
}

UINT __stdcall SetControlPassword(MSIHANDLE hInstall)
{
  try {
    writePasswordToRegistry(hInstall,
                            RegistryPaths::SERVER_PATH, _T("ControlPassword"));
  } catch (...) {
    return ERROR_INSTALL_FAILURE;
  }
  return ERROR_SUCCESS;
}

extern "C" BOOL WINAPI DllMain(
                               __in HINSTANCE hInst,
                               __in ULONG ulReason,
                               __in LPVOID
                               )
{
  return TRUE;
}
