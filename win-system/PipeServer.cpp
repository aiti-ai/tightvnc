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

#include "PipeServer.h"
#include "Environment.h"
#include "ProcessHandle.h"
#include <vector>
#include "SystemException.h"

DynamicLibrary* PipeServer::m_kernel32Library = 0;
pGetNamedPipeClientProcessId PipeServer::m_GetNamedPipeClientProcessId = 0;
volatile bool PipeServer::m_initialized = false;

PipeServer::PipeServer(const TCHAR *name, unsigned int bufferSize,
                       SecurityAttributes *secAttr,
                       DWORD milliseconds)
: m_stopEvent(0, true),
  m_connectEvent(0, true),
  m_milliseconds(milliseconds),
  m_secAttr(secAttr),
  m_serverPipe(INVALID_HANDLE_VALUE),
  m_bufferSize(bufferSize)
{
  if (!m_initialized) {
    initialize();
  }

  m_pipeName.format(_T("\\\\.\\pipe\\%s"), name);

  createServerPipe();
}

void PipeServer::createServerPipe()
{
  DWORD openMode = PIPE_ACCESS_DUPLEX |         // read/write access
                   FILE_FLAG_OVERLAPPED;        // overlapped mode

  DWORD pipeMode = PIPE_TYPE_BYTE |             // message type pipe
                   PIPE_READMODE_BYTE |         // message-read mode
                   PIPE_WAIT;                   // blocking mode
  if (Environment::isVistaOrLater()) {
    pipeMode |= PIPE_REJECT_REMOTE_CLIENTS;     // local only
  }
  m_serverPipe = CreateNamedPipe(m_pipeName.getString(),   // pipe name
                                 openMode,
                                 pipeMode,
                                 PIPE_UNLIMITED_INSTANCES, // max. instances
                                 m_bufferSize,             // output buffer size
                                 m_bufferSize,             // input buffer size
                                 0,                        // client time-out
                                 m_secAttr != 0 ?          // security attributes
                                 m_secAttr->getSecurityAttributes() : 0
                                 );
  if (m_serverPipe == INVALID_HANDLE_VALUE) {
    StringStorage errMess;
    errMess.format(_T("CreateNamedPipe failed, error code = %d"), GetLastError());
    throw Exception(errMess.getString());
  }
}

NamedPipe *PipeServer::accept()
{
  if (WaitForSingleObject(m_stopEvent.getHandle(), 0) == WAIT_OBJECT_0) {
    throw SystemException(_T("Pipe server stopped accepting connections"), ERROR_OPERATION_ABORTED);
  }

  if (m_serverPipe == INVALID_HANDLE_VALUE) {
    createServerPipe();
  }

  OVERLAPPED overlapped = {0};
  overlapped.hEvent = m_connectEvent.getHandle();

  if (!ConnectNamedPipe(m_serverPipe, &overlapped)) {
    DWORD error = GetLastError();
    if (error == ERROR_IO_PENDING) {
      waitForConnection(&overlapped);
    } else if (error != ERROR_PIPE_CONNECTED) {
      throwConnectError(_T("ConnectNamedPipe failed"), error);
    }
  }

  if (WaitForSingleObject(m_stopEvent.getHandle(), 0) == WAIT_OBJECT_0) {
    closeServerPipe();
    throw SystemException(_T("Pipe server stopped accepting connections"), ERROR_OPERATION_ABORTED);
  }

  if (!checkOtherSideBinaryName(m_serverPipe)) {
    closeServerPipe();
    throw ClientRejectedException();
  }

  NamedPipe *result = new NamedPipe(m_serverPipe, m_bufferSize, true);
  m_serverPipe = INVALID_HANDLE_VALUE;
  return result;
}

void PipeServer::waitForConnection(OVERLAPPED *operation)
{
  HANDLE events[] = {m_stopEvent.getHandle(), m_connectEvent.getHandle()};
  DWORD result = WaitForMultipleObjects(2, events, FALSE, m_milliseconds);
  DWORD transferred;
  if (result != WAIT_OBJECT_0 + 1) {
    DWORD error = GetLastError();
    if (result == WAIT_OBJECT_0) {
      error = ERROR_OPERATION_ABORTED;
    } else if (result == WAIT_TIMEOUT) {
      error = ERROR_TIMEOUT;
    }

    // Cancel from the thread that issued ConnectNamedPipe and keep its
    // OVERLAPPED alive until Windows completes the operation.
    CancelIo(m_serverPipe);
    GetOverlappedResult(m_serverPipe, operation, &transferred, TRUE);
    closeServerPipe();
    throw SystemException(_T("Waiting for a named pipe client ended"), error);
  }

  if (!GetOverlappedResult(m_serverPipe, operation, &transferred, FALSE)) {
    throwConnectError(_T("GetOverlappedResult failed after ConnectNamedPipe"), GetLastError());
  }
}

void PipeServer::throwConnectError(const TCHAR *message, DWORD error)
{
  if (error == ERROR_NO_DATA || error == ERROR_BROKEN_PIPE) {
    closeServerPipe();
    throw ClientRejectedException(_T("Pipe client disconnected before acceptance"));
  }
  throw SystemException(message, error);
}

void PipeServer::closeServerPipe()
{
  if (!CloseHandle(m_serverPipe)) {
    throw SystemException(_T("Cannot close the server pipe"), GetLastError());
  }
  m_serverPipe = INVALID_HANDLE_VALUE;
}

void PipeServer::close()
{
  m_stopEvent.notify();
}

PipeServer::~PipeServer()
{
  if (m_serverPipe != INVALID_HANDLE_VALUE) {
    CloseHandle(m_serverPipe);
  }
}

void PipeServer::closeConnection()
{
}

void PipeServer::waitForConnect(DWORD milliseconds)
{
}

void PipeServer::initialize()
{
  if (!Environment::isVistaOrLater()) {
    return;
  }
  try {
    m_kernel32Library = new DynamicLibrary(_T("Kernel32.dll"));
    m_GetNamedPipeClientProcessId = (pGetNamedPipeClientProcessId)m_kernel32Library->getProcAddress("GetNamedPipeClientProcessId");
  }
  catch (...) {
    return;
  }
  m_initialized = true;
}

static bool readImageName(HANDLE process, std::vector<WCHAR> &name)
{
  name.resize(MAX_PATH);
  for (;;) {
    DWORD capacity = static_cast<DWORD>(name.size());
    DWORD length = GetProcessImageFileNameW(process, &name[0], capacity);
    if (length != 0 && length < capacity) {
      name.resize(length);
      return true;
    }
    if (length == 0 && GetLastError() != ERROR_INSUFFICIENT_BUFFER) return false;
    name.resize(name.size() * 2);
  }
}

bool PipeServer::checkOtherSideBinaryName(HANDLE hPipe)
{
  if (!m_initialized)
    return true;

  ULONG pid;

  // Vista or higher
  if (!m_GetNamedPipeClientProcessId(hPipe, &pid)) { 
    return true;
  }

  ProcessHandle client;
  try {
    client.openProcess(PROCESS_QUERY_INFORMATION, FALSE, pid);
  } catch (const SystemException &) {
    return true;
  }

  std::vector<WCHAR> clientName, serverName;
  if (!readImageName(client.getHandle(), clientName) ||
      !readImageName(GetCurrentProcess(), serverName)) return true;
  return clientName == serverName;
}
