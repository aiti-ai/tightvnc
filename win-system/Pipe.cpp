// Copyright (C) 2009,2010,2011,2012 GlavSoft LLC.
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

#include "Pipe.h"
#include "util/Exception.h"
#include <crtdbg.h>
#include "win-system/Environment.h"
#include "thread/AutoLock.h"

static void throwPipeError(const TCHAR *description, DWORD errorCode)
{
  StringStorage systemError;
  SetLastError(errorCode);
  Environment::getErrStr(&systemError);

  StringStorage message;
  message.format(_T("%s (%s)"), description, systemError.getString());
  throw IOException(message.getString());
}

Pipe::Pipe(unsigned int maxPortionSize)
: m_totalRead(0),
  m_totalWrote(0),
  m_maxPortionSize(maxPortionSize)
{
}

Pipe::~Pipe()
{
}

unsigned int Pipe::getMaxPortionSize()
{
  return m_maxPortionSize;
}

size_t Pipe::writeByHandle(const void *buffer, size_t len, const HANDLE &pipeHandle)
{
  DWORD result;
  OVERLAPPED overlapped;
  memset(&overlapped, 0, sizeof(OVERLAPPED));
  overlapped.hEvent = m_writeEvent.getHandle();

  bool success;
  DWORD errCode;
  HANDLE operationHandle;
  DWORD length = (DWORD)len;
  _ASSERT(length == len);
  if (m_maxPortionSize != 0 && length > m_maxPortionSize) {
    length = m_maxPortionSize;
  }
  {
    AutoLock al(&m_hPipeMutex);
    checkPipeHandle(pipeHandle);
    operationHandle = pipeHandle;
    success = WriteFile(operationHandle, // pipe handle
                        buffer,    // message
                        length,  // message length
                        &result, // bytes written
                        &overlapped)    // overlapped
                        != 0;
    errCode = success ? ERROR_SUCCESS : GetLastError();
  }

  if (!success) {
    if (errCode == ERROR_IO_PENDING) {
      m_writeEvent.waitForEvent();
      DWORD cbRet = 0;
      AutoLock al(&m_hPipeMutex);
      checkPipeHandle(pipeHandle);
      if (GetOverlappedResult(pipeHandle, &overlapped, &cbRet, FALSE)) {
        result = cbRet;
      } else {
        throwPipeError(_T("The Pipe's write function failed after GetOverlappedResult calling"),
                       GetLastError());
      }
    } else {
      StringStorage errText;
      errText.format(_T("The Pipe's write function failed after WriteFile calling")
                     _T("(pipe handle is %p, total write %llu, try to write %u)"),
                     operationHandle, m_totalWrote, length);
      throwPipeError(errText.getString(), errCode);
    }
  } // else operation already successful has been completed

  if (result == 0) {
    throw IOException(_T("Unknown pipe error"));
  }

  m_totalWrote += result;
  return result;
}

size_t Pipe::readByHandle(void *buffer, size_t len, const HANDLE &pipeHandle)
{
  DWORD result = 0;
  OVERLAPPED overlapped;
  memset(&overlapped, 0, sizeof(OVERLAPPED));
  overlapped.hEvent = m_readEvent.getHandle();

  bool success;
  DWORD errCode;
  HANDLE operationHandle;
  DWORD length = (DWORD)len;
  _ASSERT(length == len);
  if (m_maxPortionSize != 0 && length > m_maxPortionSize) {
    length = m_maxPortionSize;
  }
  {
    AutoLock al(&m_hPipeMutex);
    checkPipeHandle(pipeHandle);
    operationHandle = pipeHandle;
    success = ReadFile(operationHandle,    // pipe handle
                       buffer,            // message
                       length,          // message length
                       &result,         // bytes read
                       &overlapped)   // overlapped
                       != 0;
    errCode = success ? ERROR_SUCCESS : GetLastError();
  }
  if (!success) {
    if (errCode == ERROR_IO_PENDING) {
      m_readEvent.waitForEvent();
      DWORD cbRet = 0;
      AutoLock al(&m_hPipeMutex);
      checkPipeHandle(pipeHandle);
      if (GetOverlappedResult(pipeHandle, &overlapped, &cbRet, FALSE)) {
        result = cbRet;
      } else {
        const DWORD completionError = GetLastError();
        StringStorage errText;
        errText.format(_T("The Pipe's read function failed after GetOverlappedResult calling (pipe handle is %p)"), pipeHandle);
        throwPipeError(errText.getString(), completionError);
      }
    } else {
      StringStorage errText;
      errText.format(_T("The Pipe's read function failed after ReadFile calling")
                     _T("(pipe handle is %p, total read %llu, try to read %u)"),
                     operationHandle, m_totalRead, length);
      throwPipeError(errText.getString(), errCode);
    }
  } // else operation already successful has been completed

  if (result == 0) {
    throw IOException(_T("Unknown pipe error"));
  }
  m_totalRead += result;
  return result;
}

void Pipe::checkPipeHandle(HANDLE pipeHandle)
{
  if (pipeHandle == INVALID_HANDLE_VALUE) {
    throw IOException(_T("Invalid pipe handle"));
  }
}
