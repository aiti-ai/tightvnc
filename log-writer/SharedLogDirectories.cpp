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

#ifndef _CRT_RAND_S
#define _CRT_RAND_S
#endif
#include <stdlib.h>
#include "SharedLogDirectories.h"
#include "util/UnicodeStringStorage.h"

#include <aclapi.h>
#include <sddl.h>
#include <shlobj.h>
#include <wchar.h>
#include <winternl.h>

namespace
{
  const ULONG Open = 1;                    // FILE_OPEN
  const ULONG Create = 2;                  // FILE_CREATE
  const ULONG OpenIf = 3;                  // FILE_OPEN_IF
  const ULONG DirectoryFile = 0x00000001;  // FILE_DIRECTORY_FILE
  const ULONG Synchronous = 0x00000020;    // FILE_SYNCHRONOUS_IO_NONALERT
  const ULONG NonDirectoryFile = 0x00000040; // FILE_NON_DIRECTORY_FILE
  const ULONG OpenReparse = 0x00200000;    // FILE_OPEN_REPARSE_POINT
  const unsigned int RenameFileInfo = 10; // FileRenameInformation
  const unsigned int DeleteFileInfo = 13; // FileDispositionInformation
  const ULONG ShareDirectory = FILE_SHARE_READ | FILE_SHARE_WRITE;
  const ACCESS_MASK ReadDirectory = FILE_TRAVERSE | FILE_READ_ATTRIBUTES | SYNCHRONIZE;
  const unsigned int BackupCount = 5;
  const size_t LogNameCapacity = 80;
  const size_t DirectoryPathCapacity = MAX_PATH + 300;
  const wchar_t RootName[] = L"TightVNC2-Logs";
  const wchar_t LegacyName[] = L"TightVNC";
  const wchar_t ServiceName[] = L"Service";
  const wchar_t AppsName[] = L"Apps";
  const wchar_t ServerLogName[] = L"tvnserver";

  // The masks grant directory read and traverse (0x1200a9), with
  // FILE_ADD_SUBDIRECTORY (0x4) on Apps itself only.
  const wchar_t RootSecurity[] = L"O:SYD:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;;0x1200a9;;;AU)";
  // TightVNC 4 MachineAccessProfile::RootDirectory.
  const wchar_t LegacyRootSecurity[] = L"O:BAD:P(A;;0x00160027;;;BA)(A;;0x00120027;;;SY)"
                                       L"(A;OIIO;FRFWSDWD;;;BA)(A;OIIO;FRFWSDWD;;;SY)";
  const wchar_t ServiceSecurity[] = L"O:SYD:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)"
                                    L"(A;CI;0x1200a9;;;AU)(A;OIIO;FR;;;AU)";
  const wchar_t AppsSecurity[] = L"O:SYD:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;;0x1200ad;;;AU)";
  const wchar_t ServiceFileSecurity[] = L"O:SYD:P(A;;FA;;;SY)(A;;FA;;;BA)(A;;FR;;;AU)";

  typedef NTSTATUS (NTAPI *CreateFileFn)(PHANDLE, ACCESS_MASK, POBJECT_ATTRIBUTES,
                                        PIO_STATUS_BLOCK, PLARGE_INTEGER, ULONG,
                                        ULONG, ULONG, ULONG, PVOID, ULONG);
  typedef ULONG (NTAPI *StatusToErrorFn)(NTSTATUS);
  typedef NTSTATUS (NTAPI *SetFileInfoFn)(HANDLE, PIO_STATUS_BLOCK, PVOID,
                                         ULONG, FILE_INFORMATION_CLASS);

  class ScopedHandle
  {
  public:
    ScopedHandle() : handle(INVALID_HANDLE_VALUE) {}
    ~ScopedHandle() { close(); }

    void close()
    {
      if (handle != INVALID_HANDLE_VALUE) {
        CloseHandle(handle);
        handle = INVALID_HANDLE_VALUE;
      }
    }

    HANDLE handle;

  private:
    ScopedHandle(const ScopedHandle &);
    ScopedHandle &operator=(const ScopedHandle &);
  };

  DWORD checkDirectory(HANDLE directory, DWORD reparseError = ERROR_ACCESS_DENIED)
  {
    BY_HANDLE_FILE_INFORMATION info;
    if (!GetFileInformationByHandle(directory, &info)) {
      return GetLastError();
    }
    if ((info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
      return reparseError;
    }
    return (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0
           ? ERROR_SUCCESS : ERROR_DIRECTORY;
  }

  DWORD openChild(HANDLE parent, const wchar_t *name, ACCESS_MASK access, ULONG share,
                  ULONG disposition, ULONG type, const wchar_t *sddl, HANDLE *child)
  {
    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    CreateFileFn createFile = reinterpret_cast<CreateFileFn>(GetProcAddress(ntdll, "NtCreateFile"));
    StatusToErrorFn statusToError = reinterpret_cast<StatusToErrorFn>(
      GetProcAddress(ntdll, "RtlNtStatusToDosError"));
    if (createFile == 0 || statusToError == 0) {
      return ERROR_CALL_NOT_IMPLEMENTED;
    }

    PSECURITY_DESCRIPTOR security = 0;
    if (sddl != 0 && !ConvertStringSecurityDescriptorToSecurityDescriptorW(
          sddl, SDDL_REVISION_1, &security, 0)) {
      return GetLastError();
    }
    UNICODE_STRING leaf;
    leaf.Buffer = const_cast<wchar_t *>(name);
    leaf.Length = static_cast<USHORT>(wcslen(name) * sizeof(wchar_t));
    leaf.MaximumLength = leaf.Length;
    OBJECT_ATTRIBUTES attributes;
    InitializeObjectAttributes(&attributes, &leaf, OBJ_CASE_INSENSITIVE, parent, security);
    IO_STATUS_BLOCK ioStatus;
    // The handle is the starting directory object and name is a single leaf.
    // There is no intermediate path string for the filesystem to resolve.
    HANDLE handle = INVALID_HANDLE_VALUE;
    NTSTATUS status = createFile(&handle, access, &attributes, &ioStatus, 0,
                                 FILE_ATTRIBUTE_NORMAL, share, disposition,
                                 type | Synchronous | OpenReparse, 0, 0);
    if (security != 0) {
      LocalFree(security);
    }
    if (status < 0) {
      return statusToError(status);
    }
    *child = handle;
    return ERROR_SUCCESS;
  }

  DWORD checkOwner(HANDLE file, PSID user)
  {
    PSID owner = 0;
    PSECURITY_DESCRIPTOR security = 0;
    DWORD error = GetSecurityInfo(file, SE_FILE_OBJECT, OWNER_SECURITY_INFORMATION,
                                  &owner, 0, 0, 0, &security);
    if (error == ERROR_SUCCESS) {
      bool expected = owner != 0 && (user != 0 ? EqualSid(owner, user) != FALSE
        : IsWellKnownSid(owner, WinLocalSystemSid) || IsWellKnownSid(owner, WinBuiltinAdministratorsSid));
      if (!expected) {
        error = ERROR_ACCESS_DENIED;
      }
      LocalFree(security);
    }
    return error;
  }

  DWORD openDirectory(HANDLE parent, const wchar_t *name, const wchar_t *sddl,
                      bool checkOwnership, PSID user, ScopedHandle *directory)
  {
    ACCESS_MASK access = ReadDirectory | (checkOwnership ? READ_CONTROL : 0);
    // OPEN_IF applies the descriptor only to a newly created directory.
    DWORD error = openChild(parent, name, access, ShareDirectory,
                            sddl != 0 ? OpenIf : Open, DirectoryFile, sddl, &directory->handle);
    if (error == ERROR_SUCCESS) {
      error = checkDirectory(directory->handle);
    }
    if (error == ERROR_SUCCESS && checkOwnership) {
      error = checkOwner(directory->handle, user);
    }
    return error;
  }

  bool isLeafName(const wchar_t *name)
  {
    size_t length = wcslen(name);
    if (length == 0 || length > 255 || name[length - 1] == L'.' ||
        name[length - 1] == L' ' || wcspbrk(name, L"<>:\"/\\|?*") != 0) {
      return false;
    }
    for (size_t i = 0; i < length; ++i) {
      if (name[i] < L' ') {
        return false;
      }
    }
    // Windows also reserves device names before a file extension.
    const wchar_t *extension = wcschr(name, L'.');
    size_t baseLength = extension == 0 ? length : extension - name;
    while (baseLength != 0 && name[baseLength - 1] == L' ') {
      --baseLength;
    }
    if (baseLength == 3 && (_wcsnicmp(name, L"CON", 3) == 0 ||
                           _wcsnicmp(name, L"PRN", 3) == 0 ||
                           _wcsnicmp(name, L"AUX", 3) == 0 ||
                           _wcsnicmp(name, L"NUL", 3) == 0)) {
      return false;
    }
    if (baseLength == 4 && (_wcsnicmp(name, L"COM", 3) == 0 ||
                           _wcsnicmp(name, L"LPT", 3) == 0) &&
        wcschr(L"123456789\u00b9\u00b2\u00b3", name[3]) != 0) {
      return false;
    }
    if ((baseLength == 6 && _wcsnicmp(name, L"CONIN$", 6) == 0) ||
        (baseLength == 7 && _wcsnicmp(name, L"CONOUT$", 7) == 0)) {
      return false;
    }
    return true;
  }

  struct ApplicationLog
  {
    struct {
      TOKEN_USER account;
      BYTE sid[SECURITY_MAX_SID_SIZE];
    } identity;
    wchar_t directory[256];
    wchar_t stem[32];
  };

  DWORD getApplicationLog(ApplicationLog *application)
  {
    ScopedHandle token;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token.handle)) {
      return GetLastError();
    }
    DWORD size = 0, session = 0;
    if (!GetTokenInformation(token.handle, TokenUser, &application->identity,
                             sizeof(application->identity), &size) ||
        !ProcessIdToSessionId(GetCurrentProcessId(), &session)) {
      return GetLastError();
    }
    wchar_t account[256] = { 0 }, domain[256] = { 0 };
    DWORD accountLength = _countof(account), domainLength = _countof(domain);
    SID_NAME_USE kind;
    if (!LookupAccountSidW(0, application->identity.account.User.Sid, account, &accountLength,
                           domain, &domainLength, &kind)) {
      return GetLastError();
    }
    if (domain[0] == L'\0') {
      domainLength = _countof(domain);
      if (!GetComputerNameW(domain, &domainLength)) {
        return GetLastError();
      }
    }
    if (account[0] == L'\0' ||
        _snwprintf_s(application->directory, _countof(application->directory), _TRUNCATE,
                     L"%s-%s", domain, account) < 0 || !isLeafName(application->directory)) {
      return ERROR_INVALID_NAME;
    }
    _snwprintf_s(application->stem, _countof(application->stem), _TRUNCATE,
                 L"%s-%lu", ServerLogName, session);
    return ERROR_SUCCESS;
  }

  DWORD accountSecurity(PSID user, bool directory, wchar_t (&sddl)[512])
  {
    LPWSTR sid = 0;
    if (!ConvertSidToStringSidW(user, &sid)) {
      return GetLastError();
    }
    const wchar_t *pattern = directory
      ? L"O:%sD:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;FA;;;%s)"
        L"(A;CI;0x1200a9;;;AU)(A;OIIO;FR;;;AU)"
      : L"O:%sD:P(A;;FA;;;SY)(A;;FA;;;BA)(A;;FA;;;%s)(A;;FR;;;AU)";
    int result = _snwprintf_s(sddl, _countof(sddl), _TRUNCATE, pattern, sid, sid);
    LocalFree(sid);
    return result >= 0 ? ERROR_SUCCESS : ERROR_INSUFFICIENT_BUFFER;
  }

  DWORD setFileInfo(HANDLE file, unsigned int infoClass, void *data, ULONG size)
  {
    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    SetFileInfoFn setInfo = reinterpret_cast<SetFileInfoFn>(
      GetProcAddress(ntdll, "NtSetInformationFile"));
    StatusToErrorFn statusToError = reinterpret_cast<StatusToErrorFn>(
      GetProcAddress(ntdll, "RtlNtStatusToDosError"));
    if (setInfo == 0 || statusToError == 0) {
      return ERROR_CALL_NOT_IMPLEMENTED;
    }
    IO_STATUS_BLOCK ioStatus;
    NTSTATUS status = setInfo(file, &ioStatus, data, size,
                              static_cast<FILE_INFORMATION_CLASS>(infoClass));
    return status < 0 ? statusToError(status) : ERROR_SUCCESS;
  }

  DWORD openBackupSource(HANDLE directory, const wchar_t *name, PSID user,
                          ScopedHandle *file)
  {
    DWORD error = openChild(directory, name, DELETE | READ_CONTROL | FILE_READ_ATTRIBUTES |
                            SYNCHRONIZE, FILE_SHARE_READ, Open, NonDirectoryFile, 0, &file->handle);
    if (error != ERROR_SUCCESS) {
      return error;
    }
    BY_HANDLE_FILE_INFORMATION info;
    if (!GetFileInformationByHandle(file->handle, &info)) {
      return GetLastError();
    }
    if ((info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) != 0 ||
        info.nNumberOfLinks != 1) {
      return ERROR_ACCESS_DENIED;
    }
    return checkOwner(file->handle, user);
  }

  struct RenameInformation
  {
    BOOLEAN replaceIfExists;
    HANDLE rootDirectory;
    ULONG nameLength;
    wchar_t name[LogNameCapacity];
  };

  DWORD renameBackup(HANDLE file, const wchar_t *name)
  {
    // FileRenameInformation, by source handle, within its original directory.
    // A simple name and a null RootDirectory select that directory directly.
    // ReplaceIfExists stays false even if the destination appears concurrently.
    RenameInformation rename = { 0 };
    rename.nameLength = static_cast<ULONG>(wcslen(name) * sizeof(wchar_t));
    memcpy(rename.name, name, rename.nameLength);
    return setFileInfo(file, RenameFileInfo, &rename, sizeof(rename));
  }

  void reportLogFailure(const wchar_t *operation, const wchar_t *directory,
                        const wchar_t *name, DWORD error)
  {
    if (directory == 0) {
      return;
    }
    wchar_t message[DirectoryPathCapacity + LogNameCapacity + 100];
    if (name != 0 && directory[0] != L'\0') {
      _snwprintf_s(message, _countof(message), _TRUNCATE, L"%s: \"%s\\%s\"",
                   operation, directory, name);
    } else if (directory[0] != L'\0') {
      _snwprintf_s(message, _countof(message), _TRUNCATE, L"%s: \"%s\"", operation, directory);
    } else {
      _snwprintf_s(message, _countof(message), _TRUNCATE, L"%s", operation);
    }
    SharedLogDirectories::reportFailure(message, error);
  }

  DWORD renameWithSuffix(HANDLE file, const wchar_t *stem, unsigned int backup,
                         wchar_t (&name)[LogNameCapacity])
  {
    unsigned int suffix;
    if (rand_s(&suffix) != 0) {
      return ERROR_GEN_FAILURE;
    }
    if (backup == 0) {
      _snwprintf_s(name, _countof(name), _TRUNCATE, L"%s.saved-%08x.log", stem, suffix);
    } else {
      _snwprintf_s(name, _countof(name), _TRUNCATE, L"%s.%u-%08x.tmp", stem, backup, suffix);
    }
    return renameBackup(file, name);
  }

  DWORD markForDeletion(HANDLE file)
  {
    BOOLEAN remove = TRUE;
    return setFileInfo(file, DeleteFileInfo, &remove, sizeof(remove));
  }

  DWORD removeCollidingBackup(HANDLE directory, const wchar_t *name, PSID user)
  {
    ScopedHandle backup;
    DWORD error = openBackupSource(directory, name, user, &backup);
    if (error == ERROR_SUCCESS) {
      return markForDeletion(backup.handle);
    }
    return error == ERROR_FILE_NOT_FOUND ? ERROR_SUCCESS : error;
  }

  DWORD createActiveLog(HANDLE directory, const wchar_t *name, const wchar_t *sddl,
                        HANDLE *log, const wchar_t *directoryPath,
                        bool previousLogMarkedForDeletion = false)
  {
    DWORD error = openChild(directory, name, GENERIC_READ | GENERIC_WRITE | SYNCHRONIZE,
                            FILE_SHARE_READ, Create, NonDirectoryFile, sddl, log);
    if (error != ERROR_SUCCESS) {
      const wchar_t *message = previousLogMarkedForDeletion
        ? L"TightVNC Server could not create the active shared log "
          L"after marking the previous log for deletion"
        : L"TightVNC Server could not create the active shared log";
      reportLogFailure(message, directoryPath, name, error);
    }
    return error;
  }

  DWORD freeActiveLogName(ScopedHandle *active, const wchar_t *stem, const wchar_t *name,
                          const wchar_t *directoryPath, bool *previousLogMarkedForDeletion)
  {
    *previousLogMarkedForDeletion = false;
    wchar_t savedName[LogNameCapacity] = { 0 };
    DWORD error = renameWithSuffix(active->handle, stem, 0, savedName);
    if (error != ERROR_SUCCESS) {
      reportLogFailure(L"TightVNC Server could not save the previous active shared log",
                       directoryPath, savedName[0] != L'\0' ? savedName : name, error);
      error = markForDeletion(active->handle);
      if (error != ERROR_SUCCESS) {
        reportLogFailure(L"TightVNC Server could not remove the previous active shared log",
                         directoryPath, name, error);
        return error;
      }
      *previousLogMarkedForDeletion = true;
    }
    active->close();
    return ERROR_SUCCESS;
  }

  struct LogFile
  {
    wchar_t name[LogNameCapacity];
    ScopedHandle file;
  };

  struct RotationResult
  {
    bool creationAttempted;
    DWORD error;
  };

  RotationResult openAfterRotatingBackups(HANDLE directory, const wchar_t *stem, PSID user,
                                          const wchar_t *sddl, const wchar_t *directoryPath,
                                          LogFile (&files)[BackupCount + 1], HANDLE *log)
  {
    const RotationResult blocked = { false, ERROR_SUCCESS };
    // The first gap is enough. If a slot is blocked, use the oldest checked
    // slot before it, so that every higher numbered copy stays older.
    unsigned int slot = 1;
    for (; slot <= BackupCount; ++slot) {
      _snwprintf_s(files[slot].name, _countof(files[slot].name), _TRUNCATE,
                   L"%s.%u.log", stem, slot);
      DWORD error = openBackupSource(directory, files[slot].name, user, &files[slot].file);
      if (error == ERROR_FILE_NOT_FOUND) {
        break;
      }
      if (error != ERROR_SUCCESS) {
        reportLogFailure(L"TightVNC Server could not verify a shared log backup",
                         directoryPath, files[slot].name, error);
        --slot;
        break;
      }
    }
    if (slot == 0) {
      return blocked;
    }
    if (slot > BackupCount) {
      slot = BackupCount;
    }

    HANDLE oldest = files[slot].file.handle;
    wchar_t displacedName[LogNameCapacity] = { 0 };
    if (oldest != INVALID_HANDLE_VALUE) {
      DWORD error = renameWithSuffix(oldest, stem, slot, displacedName);
      if (error == ERROR_ALREADY_EXISTS || error == ERROR_FILE_EXISTS) {
        error = removeCollidingBackup(directory, displacedName, user);
        if (error == ERROR_SUCCESS) {
          error = renameBackup(oldest, displacedName);
        }
      }
      if (error != ERROR_SUCCESS) {
        reportLogFailure(L"TightVNC Server could not move the oldest usable shared log backup",
                         directoryPath, displacedName[0] != L'\0' ? displacedName : files[slot].name,
                         error);
        return blocked;
      }
    }

    unsigned int firstMoved = slot;
    while (firstMoved > 0) {
      DWORD error = renameBackup(files[firstMoved - 1].file.handle, files[firstMoved].name);
      if (error != ERROR_SUCCESS) {
        reportLogFailure(L"TightVNC Server could not shift a shared log backup to this name",
                         directoryPath, files[firstMoved].name, error);
        break;
      }
      --firstMoved;
    }

    RotationResult result = { firstMoved == 0, ERROR_SUCCESS };
    if (result.creationAttempted) {
      result.error = createActiveLog(directory, files[0].name, sddl, log, directoryPath);
      if (result.error == ERROR_SUCCESS) {
        if (oldest != INVALID_HANDLE_VALUE) {
          DWORD cleanupError = markForDeletion(oldest);
          if (cleanupError != ERROR_SUCCESS) {
            reportLogFailure(L"TightVNC Server could not remove the displaced shared log backup",
                             directoryPath, displacedName, cleanupError);
          }
        }
        return result;
      }
    }

    // Undo completed moves in reverse order, leaving any colliding name intact.
    for (unsigned int i = firstMoved; i < slot; ++i) {
      DWORD error = renameBackup(files[i].file.handle, files[i].name);
      if (error != ERROR_SUCCESS) {
        reportLogFailure(L"TightVNC Server could not restore a shared log backup name",
                         directoryPath, files[i].name, error);
      }
    }
    if (oldest != INVALID_HANDLE_VALUE) {
      DWORD error = renameBackup(oldest, files[slot].name);
      if (error != ERROR_SUCCESS) {
        reportLogFailure(L"TightVNC Server could not restore the displaced shared log backup",
                         directoryPath, files[slot].name, error);
      }
    }
    return result;
  }

  void formatLogDirectory(const wchar_t *commonData, const ApplicationLog *application,
                          wchar_t (&path)[DirectoryPathCapacity])
  {
    if (application == 0) {
      _snwprintf_s(path, _countof(path), _TRUNCATE, L"%s\\%s\\%s",
                   commonData, RootName, ServiceName);
    } else {
      _snwprintf_s(path, _countof(path), _TRUNCATE, L"%s\\%s\\%s\\%s",
                   commonData, RootName, AppsName, application->directory);
    }
  }

  struct LogRequest
  {
    const ApplicationLog *application;
    HANDLE *log;
    wchar_t directoryPath[DirectoryPathCapacity];
    bool openingLogFile;
  };

  DWORD confirmLegacyDeletion(HANDLE parent, const wchar_t *name, ScopedHandle *object)
  {
    object->close();
    DWORD error = openChild(parent, name, FILE_READ_ATTRIBUTES | SYNCHRONIZE,
                            ShareDirectory | FILE_SHARE_DELETE, Open, 0, 0, &object->handle);
    if (error == ERROR_FILE_NOT_FOUND) {
      return ERROR_SUCCESS;
    }
    return error == ERROR_SUCCESS ? ERROR_BUSY : error;
  }

  DWORD deleteLegacyDirectory(HANDLE commonData, bool *deletionUnconfirmed)
  {
    ScopedHandle directory;
    const ACCESS_MASK readAttributes = FILE_READ_ATTRIBUTES | SYNCHRONIZE;
    DWORD error = openChild(commonData, LegacyName, DELETE | readAttributes, ShareDirectory,
                            Open, DirectoryFile, 0, &directory.handle);
    if (error != ERROR_SUCCESS) {
      return error;
    }
    error = checkDirectory(directory.handle, ERROR_CANT_ACCESS_FILE);
    if (error != ERROR_SUCCESS) {
      return error;
    }

    // Windows checks for children when marking the verified directory.
    error = markForDeletion(directory.handle);
    if (error != ERROR_SUCCESS) {
      return error;
    }
    // Other handles can delay removal. This open only checks the name.
    error = confirmLegacyDeletion(commonData, LegacyName, &directory);
    *deletionUnconfirmed = error != ERROR_SUCCESS;
    return error;
  }

  const WELL_KNOWN_SID_TYPE BroadGroups[] = { WinWorldSid, WinAuthenticatedUserSid, WinBuiltinUsersSid };

  int broadGroup(PSID sid)
  {
    for (int i = 0; i < _countof(BroadGroups); ++i) {
      if (IsWellKnownSid(sid, BroadGroups[i])) {
        return i;
      }
    }
    return -1;
  }

  bool isMachineAdministrator(PSID sid)
  {
    return sid != 0 && (IsWellKnownSid(sid, WinLocalSystemSid) ||
                        IsWellKnownSid(sid, WinBuiltinAdministratorsSid));
  }

  bool isUntrustedLegacyOwner(PSID sid)
  {
    return sid != 0 && (broadGroup(sid) >= 0 || IsWellKnownSid(sid, WinBuiltinGuestsSid) ||
                        IsWellKnownSid(sid, WinAccountGuestSid));
  }

  ACCESS_MASK confirmedGroupGrant(ACCESS_MASK *rights, int group, const ACCESS_MASK *denied,
                                   ACCESS_MASK otherDenies)
  {
    *rights &= ~(denied[0] | (group >= 0 ? denied[group] : 0));
    return *rights & ~(otherDenies | denied[1] | denied[2]);
  }

  bool readAccessAce(ACE_HEADER *header, PSID *sid, ACCESS_MASK *access)
  {
    if (header->AceType == ACCESS_ALLOWED_ACE_TYPE) {
      ACCESS_ALLOWED_ACE *ace = reinterpret_cast<ACCESS_ALLOWED_ACE *>(header);
      *sid = &ace->SidStart;
      *access = ace->Mask;
    } else if (header->AceType == ACCESS_DENIED_ACE_TYPE) {
      ACCESS_DENIED_ACE *ace = reinterpret_cast<ACCESS_DENIED_ACE *>(header);
      *sid = &ace->SidStart;
      *access = ace->Mask;
    } else {
      return false;
    }
    GENERIC_MAPPING mapping = { FILE_GENERIC_READ, FILE_GENERIC_WRITE,
                                FILE_GENERIC_EXECUTE, FILE_ALL_ACCESS };
    MapGenericMask(access, &mapping);
    return true;
  }

  DWORD setLegacyRootSecurity(HANDLE directory, bool replaceOwner)
  {
    typedef NTSTATUS (NTAPI *SetSecurityFn)(HANDLE, SECURITY_INFORMATION, PSECURITY_DESCRIPTOR);
    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    SetSecurityFn setSecurity = reinterpret_cast<SetSecurityFn>(
      GetProcAddress(ntdll, "NtSetSecurityObject"));
    StatusToErrorFn statusToError = reinterpret_cast<StatusToErrorFn>(
      GetProcAddress(ntdll, "RtlNtStatusToDosError"));
    if (setSecurity == 0 || statusToError == 0) {
      return ERROR_CALL_NOT_IMPLEMENTED;
    }
    PSECURITY_DESCRIPTOR security = 0;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(
          LegacyRootSecurity, SDDL_REVISION_1, &security, 0)) {
      return GetLastError();
    }
    // Apply the descriptor to this object only, without propagating it to children.
    SECURITY_INFORMATION fields = DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION;
    if (replaceOwner) {
      fields |= OWNER_SECURITY_INFORMATION;
    }
    NTSTATUS status = setSecurity(directory, fields, security);
    LocalFree(security);
    return status < 0 ? statusToError(status) : ERROR_SUCCESS;
  }

  DWORD checkLegacyRootAccess(HANDLE directory, SharedLogDirectories::LegacyDirectoryCleanup *legacy,
                              bool repair)
  {
    using namespace SharedLogDirectories;
    const ACCESS_MASK unsafeMask = LegacyWriteAccess | LegacyDeleteAccess | LegacySecurityAccess;
    legacy->unsafeAccess = 0;
    legacy->accessNote = L"Setup could not read the owner and permissions of";
    PSID owner = 0;
    PACL dacl = 0;
    PSECURITY_DESCRIPTOR security = 0;
    DWORD error = GetSecurityInfo(directory, SE_FILE_OBJECT,
                                  OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION,
                                  &owner, 0, &dacl, 0, &security);
    if (error != ERROR_SUCCESS) {
      return error;
    }

    // Distinguish the root, immediate children, and descendants beyond one level.
    const BYTE targets[] = { 0, OBJECT_INHERIT_ACE, CONTAINER_INHERIT_ACE,
      OBJECT_INHERIT_ACE | NO_PROPAGATE_INHERIT_ACE, CONTAINER_INHERIT_ACE | NO_PROPAGATE_INHERIT_ACE };
    ACCESS_MASK groupDenies[_countof(targets)][_countof(BroadGroups)] = { 0 };
    ACCESS_MASK otherDenies[_countof(targets)] = { 0 };
    ACCESS_MASK broad = dacl == 0 ? unsafeMask : 0, uncertain = 0;
    ACCESS_MASK ownerAccess = 0, ownerDenied = 0, ownerPossibleDenial = 0, ownerUncertain = 0;
    bool ownerRights = false, unknownTrustee = false;
    for (DWORD i = 0; dacl != 0 && i < dacl->AceCount; ++i) {
      void *entry;
      if (!GetAce(dacl, i, &entry)) {
        error = GetLastError();
        break;
      }
      ACE_HEADER *header = static_cast<ACE_HEADER *>(entry);
      BYTE flags = header->AceFlags;
      bool inheritOnly = (flags & INHERIT_ONLY_ACE) != 0;
      if (inheritOnly && (flags & (OBJECT_INHERIT_ACE | CONTAINER_INHERIT_ACE)) == 0) {
        continue;
      }
      PSID sid;
      ACCESS_MASK access;
      if (!readAccessAce(header, &sid, &access)) {
        error = ERROR_NOT_SUPPORTED;
        break;
      }
      bool deny = header->AceType == ACCESS_DENIED_ACE_TYPE;
      int group = broadGroup(sid);
      bool administrator = isMachineAdministrator(sid);
      bool ownerAce = IsWellKnownSid(sid, WinCreatorOwnerRightsSid) != FALSE;
      if (!inheritOnly) {
        ownerRights |= ownerAce;
        ACCESS_MASK securityAccess = access & LegacySecurityAccess;
        bool applies = ownerAce || group == 0 || (owner != 0 && EqualSid(sid, owner));
        if (deny) {
          (applies ? ownerDenied : ownerPossibleDenial) |= securityAccess;
        } else if (applies) {
          ownerAccess |= securityAccess & ~(ownerDenied | ownerPossibleDenial);
          ownerUncertain |= securityAccess & ~ownerDenied & ownerPossibleDenial;
        }
      }
      for (size_t target = 0; target < _countof(targets); ++target) {
        BYTE inherited = flags & targets[target];
        if (target == 0 ? inheritOnly : (inherited & (OBJECT_INHERIT_ACE | CONTAINER_INHERIT_ACE)) == 0 ||
                                       (inherited & NO_PROPAGATE_INHERIT_ACE) != 0) {
          continue;
        }
        ACCESS_MASK rights = access & unsafeMask;
        if ((targets[target] & OBJECT_INHERIT_ACE) != 0) {
          rights &= ~FILE_DELETE_CHILD;
        }
        if (deny) {
          if (group >= 0) {
            groupDenies[target][group] |= rights;
          } else if (!administrator) {
            otherDenies[target] |= rights;
          }
        } else if (group >= 0) {
          ACCESS_MASK granted = confirmedGroupGrant(&rights, group, groupDenies[target],
                                                     otherDenies[target]);
          broad |= granted;
          uncertain |= rights & ~granted;
        } else if (!administrator && !ownerAce && (rights & ~groupDenies[target][0]) != 0) {
          unknownTrustee = true;
        }
      }
    }

    bool updated = false;
    if (error != ERROR_SUCCESS) {
      legacy->accessNote = L"Setup could not evaluate the permissions of";
    } else {
      legacy->unsafeAccess = broad;
      legacy->accessNote = 0;
      bool untrustedOwner = isUntrustedLegacyOwner(owner);
      bool trustedOwner = isMachineAdministrator(owner);
      if (!ownerRights) {
        ownerAccess |= WRITE_DAC;
      }
      if (untrustedOwner) {
        legacy->unsafeAccess |= ownerAccess & LegacySecurityAccess;
      } else if (!trustedOwner) {
        legacy->accessNote = L"Setup could not classify the owner of";
      }
      if (unknownTrustee && legacy->accessNote == 0) {
        legacy->accessNote = L"Setup could not classify all trustees with modifying permissions on";
      }
      if ((uncertain & ~broad) != 0 ||
          (untrustedOwner && (ownerUncertain & ~ownerAccess) != 0)) {
        legacy->accessNote = !trustedOwner && !untrustedOwner
          ? L"Setup could not classify the owner or resolve all overlapping permissions on"
          : L"Setup could not resolve overlapping allow and deny entries on";
      }
      if (legacy->unsafeAccess != 0 && repair) {
        if (!trustedOwner && !untrustedOwner && (ownerAccess & WRITE_DAC) == 0) {
          legacy->accessNote = L"Replacing the DACL could grant its unclassified owner control of";
        } else {
          error = setLegacyRootSecurity(directory, untrustedOwner);
          updated = error == ERROR_SUCCESS;
          if (!updated) {
            legacy->accessNote = L"Windows refused to set the protected root security on";
          }
        }
      }
    }
    LocalFree(security);
    // Read the applied DACL once. Verification never attempts another edit.
    return updated ? checkLegacyRootAccess(directory, legacy, false) : error;
  }

  DWORD compareLegacyLogAccess(PACL dacl, PSID owner, bool *different, bool *exposed)
  {
    using namespace SharedLogDirectories;
    if (dacl == 0) {
      *different = *exposed = true;
      return ERROR_SUCCESS;
    }
    // Compare the two trustee grants from the TightVNC 4 v4.0.2 LogsDirectory
    // profile. FILE_DELETE_CHILD is a directory right.
    const ACCESS_MASK fileRights = FILE_ALL_ACCESS & ~FILE_DELETE_CHILD;
    const ACCESS_MASK exposure = FILE_READ_DATA | LegacyWriteAccess | LegacyDeleteAccess |
                                 LegacySecurityAccess;
    ACCESS_MASK administrators = 0, system = 0;
    ACCESS_MASK groupDenies[_countof(BroadGroups)] = { 0 }, otherDenies = 0;
    bool untrustedOwner = isUntrustedLegacyOwner(owner);
    bool ownerRights = false;
    for (DWORD i = 0; i < dacl->AceCount; ++i) {
      void *entry;
      if (!GetAce(dacl, i, &entry)) {
        return GetLastError();
      }
      ACE_HEADER *header = static_cast<ACE_HEADER *>(entry);
      if ((header->AceFlags & INHERIT_ONLY_ACE) != 0) {
        continue;
      }
      PSID sid;
      ACCESS_MASK rights;
      if (!readAccessAce(header, &sid, &rights)) {
        return ERROR_NOT_SUPPORTED;
      }
      rights &= fileRights;
      bool deny = header->AceType == ACCESS_DENIED_ACE_TYPE;
      bool ownerAce = IsWellKnownSid(sid, WinCreatorOwnerRightsSid) != FALSE;
      ownerRights |= ownerAce;
      if (!deny && IsWellKnownSid(sid, WinBuiltinAdministratorsSid)) {
        administrators |= rights;
        continue;
      }
      if (!deny && IsWellKnownSid(sid, WinLocalSystemSid)) {
        system |= rights;
        continue;
      }
      *different |= rights != 0 || ownerAce;
      // Only warn about exposure that survives the preceding denials.
      int group = broadGroup(sid);
      if (deny) {
        if (group >= 0) {
          groupDenies[group] |= rights;
        } else if (!isMachineAdministrator(sid)) {
          otherDenies |= rights;
        }
      } else if (group >= 0 || isUntrustedLegacyOwner(ownerAce ? owner : sid)) {
        *exposed |= (confirmedGroupGrant(&rights, group, groupDenies, otherDenies) & exposure) != 0;
      }
    }
    *different |= administrators != fileRights || system != (0x001301BF & fileRights) || untrustedOwner;
    *exposed |= untrustedOwner && !ownerRights;
    return !*different && !isMachineAdministrator(owner) ? ERROR_NOT_SUPPORTED : ERROR_SUCCESS;
  }

  void cleanUpLegacyLogs(HANDLE root, SharedLogDirectories::LegacyLogIssue *issues)
  {
    const wchar_t *const names[SharedLogDirectories::LegacyLogCount] = {
      L"tvnserver.log", L"tvnserver.1.log", L"tvnserver.2.log",
      L"tvnserver.3.log", L"tvnserver.4.log", L"tvnserver.5.log" };
    for (size_t i = 0; i < _countof(names); ++i) {
      SharedLogDirectories::LegacyLogIssue &issue = issues[i];
      ScopedHandle file;
      issue.error = openChild(root, names[i], MAXIMUM_ALLOWED | SYNCHRONIZE,
                              ShareDirectory, Open, 0, 0, &file.handle);
      if (issue.error == ERROR_FILE_NOT_FOUND) {
        continue;
      }
      issue.name = names[i];
      issue.operation = L"Setup could not open the legacy log";
      if (issue.error != ERROR_SUCCESS) {
        continue;
      }
      BY_HANDLE_FILE_INFORMATION info;
      issue.operation = L"Setup could not verify the type of the legacy log";
      if (!GetFileInformationByHandle(file.handle, &info)) {
        issue.error = GetLastError();
        continue;
      }
      if ((info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) ==
          FILE_ATTRIBUTE_DIRECTORY) {
        issue.name = 0;
        continue;
      }
      PSID owner = 0;
      PACL dacl = 0;
      PSECURITY_DESCRIPTOR security = 0;
      issue.operation = L"Setup could not compare legacy log permissions on";
      issue.error = GetSecurityInfo(file.handle, SE_FILE_OBJECT,
                                    OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION,
                                    &owner, 0, &dacl, 0, &security);
      if (issue.error != ERROR_SUCCESS) {
        continue;
      }
      bool different = false, exposed = false;
      issue.error = compareLegacyLogAccess(dacl, owner, &different, &exposed);
      LocalFree(security);
      if (issue.error != ERROR_SUCCESS) {
        continue;
      }
      if (!different) {
        issue.name = 0;
        continue;
      }
      issue.operation = exposed ? L"Setup could not remove the exposed legacy log" :
                                  L"Setup could not remove the legacy log with different permissions at";
      issue.error = markForDeletion(file.handle);
      if (issue.error != ERROR_SUCCESS) {
        issue.exposed = exposed;
        continue;
      }
      issue.error = confirmLegacyDeletion(root, names[i], &file);
      issue.operation = L"Setup could not confirm removal of the legacy log";
      if (issue.error == ERROR_SUCCESS) {
        issue.name = 0;
      }
    }
  }

  DWORD useCommonDataDirectory(HANDLE commonData, LogRequest *request,
                                SharedLogDirectories::LegacyDirectoryCleanup *legacy)
  {
    if (legacy != 0) {
      DWORD error = deleteLegacyDirectory(commonData, &legacy->deletionUnconfirmed);
      if (error == ERROR_DIR_NOT_EMPTY || error == ERROR_ACCESS_DENIED) {
        ScopedHandle root;
        legacy->accessNote = L"Setup could not open a verified directory for the ACL check at";
        legacy->accessError = openChild(commonData, LegacyName, MAXIMUM_ALLOWED | SYNCHRONIZE,
                                        ShareDirectory, Open, DirectoryFile, 0, &root.handle);
        if (legacy->accessError == ERROR_SUCCESS) {
          legacy->accessError = checkDirectory(root.handle);
        }
        if (legacy->accessError == ERROR_SUCCESS) {
          legacy->accessError = checkLegacyRootAccess(root.handle, legacy, true);
          if (legacy->accessError == ERROR_SUCCESS && legacy->unsafeAccess == 0) {
            cleanUpLegacyLogs(root.handle, legacy->logs);
          }
        }
      }
      return error;
    }
    if (request == 0) {
      return SharedLogDirectories::prepare(commonData);
    }
    ScopedHandle root, category, personal;
    DWORD error = openDirectory(commonData, RootName, 0, true, 0, &root);
    if (error != ERROR_SUCCESS) {
      return error;
    }
    const ApplicationLog *application = request->application;
    error = openDirectory(root.handle, application == 0 ? ServiceName : AppsName,
                          0, true, 0, &category);
    if (error != ERROR_SUCCESS) {
      return error;
    }
    if (application == 0) {
      request->openingLogFile = true;
      return SharedLogDirectories::openLogFile(category.handle, ServerLogName, 0, request->log,
                                                request->directoryPath);
    }
    PSID user = application->identity.account.User.Sid;
    wchar_t sddl[512];
    error = accountSecurity(user, true, sddl);
    if (error == ERROR_SUCCESS) {
      error = openDirectory(category.handle, application->directory, sddl, true, user, &personal);
    }
    if (error != ERROR_SUCCESS) {
      return error;
    }
    request->openingLogFile = true;
    return SharedLogDirectories::openLogFile(personal.handle, application->stem, user, request->log,
                                              request->directoryPath);
  }

  DWORD walkCommonDataPath(HANDLE parent, wchar_t *component, LogRequest *request,
                           SharedLogDirectories::LegacyDirectoryCleanup *legacy)
  {
    if (*component == L'\0') {
      return useCommonDataDirectory(parent, request, legacy);
    }
    wchar_t *separator = wcschr(component, L'\\');
    if (separator != 0) {
      *separator = L'\0';
    }
    if (*component == L'\0' || wcspbrk(component, L"/:") != 0 ||
        wcscmp(component, L".") == 0 || wcscmp(component, L"..") == 0) {
      return ERROR_INVALID_NAME;
    }
    ScopedHandle directory;
    DWORD error = openDirectory(parent, component, 0, false, 0, &directory);
    if (error != ERROR_SUCCESS) {
      return error;
    }
    // Keep the entire chain open with delete sharing denied until the operation
    // finishes. No component is subsequently opened by an absolute path.
    return separator == 0 ? useCommonDataDirectory(directory.handle, request, legacy)
                          : walkCommonDataPath(directory.handle, separator + 1, request, legacy);
  }

  DWORD getCommonDataPath(wchar_t (&path)[MAX_PATH])
  {
    HRESULT result = SHGetFolderPathW(0, CSIDL_COMMON_APPDATA | CSIDL_FLAG_DONT_VERIFY,
                                     0, SHGFP_TYPE_CURRENT, path);
    if (FAILED(result)) {
      return HRESULT_FACILITY(result) == FACILITY_WIN32 ? HRESULT_CODE(result) : ERROR_PATH_NOT_FOUND;
    }
    return ERROR_SUCCESS;
  }

  DWORD useCommonData(LogRequest *request, SharedLogDirectories::LegacyDirectoryCleanup *legacy = 0)
  {
    wchar_t path[MAX_PATH] = { 0 };
    DWORD error = getCommonDataPath(path);
    if (error != ERROR_SUCCESS) {
      return error;
    }
    if (request != 0) {
      formatLogDirectory(path, request->application, request->directoryPath);
    }
    if (legacy != 0) {
      size_t length = wcslen(path);
      swprintf_s(legacy->path, L"%s%s%s", path,
                 length != 0 && path[length - 1] == L'\\' ? L"" : L"\\", LegacyName);
    }
    if (!((path[0] >= L'A' && path[0] <= L'Z') || (path[0] >= L'a' && path[0] <= L'z')) ||
        path[1] != L':' || path[2] != L'\\') {
      return ERROR_INVALID_NAME;
    }
    const wchar_t drive[] = { path[0], L':', L'\\', L'\0' };
    if (GetDriveTypeW(drive) != DRIVE_FIXED) {
      return ERROR_NOT_SUPPORTED;
    }
    DWORD fileSystemFlags = 0;
    if (!GetVolumeInformationW(drive, 0, 0, 0, 0, &fileSystemFlags, 0, 0)) {
      return GetLastError();
    }
    if ((fileSystemFlags & FILE_PERSISTENT_ACLS) == 0) {
      return ERROR_NOT_SUPPORTED;
    }
    ScopedHandle volumeRoot;
    volumeRoot.handle = CreateFileW(drive, ReadDirectory, ShareDirectory, 0, OPEN_EXISTING,
                                   FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, 0);
    if (volumeRoot.handle == INVALID_HANDLE_VALUE) {
      return GetLastError();
    }
    error = checkDirectory(volumeRoot.handle);
    return error == ERROR_SUCCESS
           ? walkCommonDataPath(volumeRoot.handle, path + 3, request, legacy) : error;
  }
}

void SharedLogDirectories::reportFailure(const wchar_t *message, DWORD error)
{
  wchar_t text[DirectoryPathCapacity + LogNameCapacity + 150];
  if (error != ERROR_SUCCESS) {
    _snwprintf_s(text, _countof(text), _TRUNCATE, L"%s (Windows error %lu).", message, error);
  } else {
    _snwprintf_s(text, _countof(text), _TRUNCATE, L"%s.", message);
  }

  // The installed tvnserver source uses MSG_WARNING_MESSAGE from
  // win-event-log/MessageProvider.mc to display a single insertion string.
  const DWORD warningMessageId = 0x00020102;
  HANDLE source = RegisterEventSourceW(0, L"tvnserver");
  if (source != 0) {
    const wchar_t *strings[] = { text };
    BOOL reported = ReportEventW(source, EVENTLOG_WARNING_TYPE, 0, warningMessageId,
                                 0, _countof(strings), 0, strings, 0);
    DeregisterEventSource(source);
    if (reported) {
      return;
    }
  }
  OutputDebugStringW(text);
  OutputDebugStringW(L"\n");
}

DWORD SharedLogDirectories::prepare()
{
  return useCommonData(0);
}

DWORD SharedLogDirectories::prepare(HANDLE commonData)
{
  ScopedHandle root;
  DWORD error = openDirectory(commonData, RootName, RootSecurity, true, 0, &root);
  if (error != ERROR_SUCCESS) {
    return error;
  }
  ScopedHandle service;
  error = openDirectory(root.handle, ServiceName, ServiceSecurity, true, 0, &service);
  if (error != ERROR_SUCCESS) {
    return error;
  }
  ScopedHandle apps;
  return openDirectory(root.handle, AppsName, AppsSecurity, true, 0, &apps);
}

DWORD SharedLogDirectories::cleanUpLegacyDirectory(LegacyDirectoryCleanup *cleanup)
{
  LegacyDirectoryCleanup initial = { 0 };
  *cleanup = initial;
  wcscpy_s(cleanup->path, L"%ProgramData%\\TightVNC");
  return useCommonData(0, cleanup);
}

DWORD SharedLogDirectories::describeLog(bool forService, StringStorage *directory,
                                         StringStorage *fileName)
{
  directory->setString(_T(""));
  fileName->setString(_T(""));
  wchar_t commonData[MAX_PATH] = { 0 };
  DWORD error = getCommonDataPath(commonData);
  if (error != ERROR_SUCCESS) {
    return error;
  }
  ApplicationLog application;
  if (!forService) {
    error = getApplicationLog(&application);
    if (error != ERROR_SUCCESS) {
      return error;
    }
  }
  wchar_t path[DirectoryPathCapacity];
  formatLogDirectory(commonData, forService ? 0 : &application, path);
  UnicodeStringStorage(path).toStringStorage(directory);
  UnicodeStringStorage(forService ? ServerLogName : application.stem).toStringStorage(fileName);
  return ERROR_SUCCESS;
}

DWORD SharedLogDirectories::openLog(bool forService, HANDLE *log)
{
  ApplicationLog application;
  if (!forService) {
    DWORD error = getApplicationLog(&application);
    if (error != ERROR_SUCCESS) {
      reportFailure(L"TightVNC Server could not resolve the shared log account or session", error);
      return error;
    }
  }
  LogRequest request = { forService ? 0 : &application, log, { 0 }, false };
  DWORD error = useCommonData(&request);
  if (error != ERROR_SUCCESS && !request.openingLogFile) {
    reportLogFailure(L"TightVNC Server could not open the shared log directory",
                     request.directoryPath, 0, error);
  }
  return error;
}

DWORD SharedLogDirectories::openLogFile(HANDLE directory, const wchar_t *stem,
                                        PSID user, HANDLE *log, const wchar_t *directoryPath)
{
  if (!isLeafName(stem) || wcslen(stem) > 54) {
    reportLogFailure(L"TightVNC Server received an invalid shared log name",
                     directoryPath, 0, ERROR_INVALID_NAME);
    return ERROR_INVALID_NAME;
  }
  LogFile files[BackupCount + 1];
  LogFile &active = files[0];
  _snwprintf_s(active.name, _countof(active.name), _TRUNCATE, L"%s.log", stem);
  wchar_t fileSecurity[512];
  if (user != 0) {
    DWORD error = accountSecurity(user, false, fileSecurity);
    if (error != ERROR_SUCCESS) {
      reportLogFailure(L"TightVNC Server could not prepare shared log permissions",
                       directoryPath, active.name, error);
      return error;
    }
  }
  const wchar_t *sddl = user != 0 ? fileSecurity : ServiceFileSecurity;
  DWORD error = openBackupSource(directory, active.name, user, &active.file);
  if (error == ERROR_FILE_NOT_FOUND) {
    return createActiveLog(directory, active.name, sddl, log, directoryPath);
  }
  if (error != ERROR_SUCCESS) {
    reportLogFailure(L"TightVNC Server could not verify the previous active shared log",
                     directoryPath, active.name, error);
    return error;
  }

  RotationResult rotation = openAfterRotatingBackups(directory, stem, user, sddl, directoryPath,
                                                      files, log);
  if (rotation.creationAttempted) {
    return rotation.error;
  }

  bool previousLogMarkedForDeletion;
  error = freeActiveLogName(&active.file, stem, active.name, directoryPath,
                            &previousLogMarkedForDeletion);
  if (error != ERROR_SUCCESS) {
    return error;
  }
  return createActiveLog(directory, active.name, sddl, log, directoryPath,
                         previousLogMarkedForDeletion);
}
