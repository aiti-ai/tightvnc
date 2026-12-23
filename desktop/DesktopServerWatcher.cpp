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

#define _CRT_RAND_S  // BEFORE <stdlib.h>
#include <stdlib.h>
#include "DesktopServerWatcher.h"
#include "win-system/Environment.h"
#include "util/Exception.h"
#include "server-config-lib/Configurator.h"
#include "win-system/CurrentConsoleProcess.h"
#include "win-system/AnonymousPipeFactory.h"
#include "win-system/EmulatedAnonymousPipeFactory.h"
#include "win-system/WTS.h"
#include "win-system/WinStaLibrary.h"
#include "win-system/WinHandles.h"
#include "win-system/SharedMemory.h"

DesktopServerWatcher::DesktopServerWatcher(ReconnectionListener *recListener, LogWriter *log,
                                           HANDLE commandFailure, HANDLE notificationFailure)
: m_recListener(recListener),
  m_process(0),
  m_log(log),
  m_commandFailure(commandFailure), m_notificationFailure(notificationFailure)
{
  // Desktop server folder.
  StringStorage currentModulePath;
  Environment::getCurrentModulePath(&currentModulePath);

  // Path to desktop server application.
  StringStorage path;
  // FIXME: To think: is quotes needed?
  path.format(_T("\"%s\""), currentModulePath.getString());

  try {
    bool connectRdpSession = Configurator::getInstance()->getServerConfig()->getConnectToRdpFlag();
    m_process = new CurrentConsoleProcess(m_log, connectRdpSession, path.getString());
  } catch (...) {
    if (m_process) delete m_process;
    throw;
  }
}

DesktopServerWatcher::~DesktopServerWatcher()
{
  terminate();
  wait();
  delete m_process;
}

void DesktopServerWatcher::execute()
{
  AnonymousPipeFactory pipeFactory(512 * 1024, m_log);

  const char charset[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
  const size_t charset_len = sizeof(charset) - 1;

  while (!isTerminating()) {
    AnonymousPipe *ownSidePipeChanTo = 0, *otherSidePipeChanTo = 0,
                  *ownSidePipeChanFrom = 0, *otherSidePipeChanFrom = 0;
    try {
      StringStorage shMemName(_T("Global\\"));
      for (int i = 0; i < 20; i++) {
        unsigned int random;
        rand_s(&random);
        shMemName.appendChar(charset[random % charset_len]);
      }
      SharedMemory sharedMemory(shMemName.getString(), 72);
      UINT64 *mem = (UINT64 *)sharedMemory.getMemPointer();

      // Sets memory ready flag to false.
      mem[0] = 0;

      pipeFactory.generatePipes(&ownSidePipeChanTo, false,
                                &otherSidePipeChanTo, false);
      pipeFactory.generatePipes(&ownSidePipeChanFrom, false,
                                &otherSidePipeChanFrom, false);

      // Arguments that must be passed to desktop server application.
      StringStorage args;
      args.format(_T("-desktopserver -shmemname %s"), shMemName.getString());

      m_process->setArguments(args.getString());
      start();

      // Prepare other side pipe handles for other side
      m_log->debug(_T("DesktopServerWatcher::execute(): assigning handles"));
      otherSidePipeChanTo->assignHandlesFor(m_process->getProcessHandle(), false);
      otherSidePipeChanFrom->assignHandlesFor(m_process->getProcessHandle(), false);

      // Transfer other side handles by the memory channel
      mem[1] = (UINT64)otherSidePipeChanTo->getWriteHandle();
      mem[2] = (UINT64)otherSidePipeChanTo->getReadHandle();
      mem[3] = (UINT64)otherSidePipeChanTo->getMaxPortionSize();
      mem[4] = (UINT64)otherSidePipeChanFrom->getWriteHandle();
      mem[5] = (UINT64)otherSidePipeChanFrom->getReadHandle();
      mem[6] = (UINT64)otherSidePipeChanFrom->getMaxPortionSize();

      // Sets memory ready flag to true.
      mem[0] = 1;

      // Destroying other side objects
      delete otherSidePipeChanTo;
      otherSidePipeChanTo = 0;
      m_log->debug(_T("DesktopServerWatcher::execute(): Destroyed otherSidePipeChanTo"));
      delete otherSidePipeChanFrom;
      otherSidePipeChanFrom = 0;
      m_log->debug(_T("DesktopServerWatcher::execute(): Destroyed otherSidePipeChanFrom"));

      m_log->debug(_T("DesktopServerWatcher::execute(): Try to call onReconnect()"));
      m_recListener->onReconnect(ownSidePipeChanTo, ownSidePipeChanFrom);
      ownSidePipeChanTo = ownSidePipeChanFrom = 0;

      waitForDesktopExit();

    } catch (Exception &e) {
      if (ownSidePipeChanTo) delete ownSidePipeChanTo;
      if (otherSidePipeChanTo) delete otherSidePipeChanTo;
      if (ownSidePipeChanFrom) delete ownSidePipeChanFrom;
      if (otherSidePipeChanFrom) delete otherSidePipeChanFrom;
      m_log->error(_T("DesktopServerWatcher has failed with error: %s"), e.getMessage());
      if (!isTerminating()) m_retryEvent.waitForEvent(1000);
    } catch (...) {
      if (ownSidePipeChanTo) delete ownSidePipeChanTo;
      if (otherSidePipeChanTo) delete otherSidePipeChanTo;
      if (ownSidePipeChanFrom) delete ownSidePipeChanFrom;
      if (otherSidePipeChanFrom) delete otherSidePipeChanFrom;
      m_log->error(_T("DesktopServerWatcher failed while preparing the desktop connection"));
      if (!isTerminating()) m_retryEvent.waitForEvent(1000);
    }
  }
}

void DesktopServerWatcher::waitForDesktopExit()
{
  HANDLE events[] = {m_process->getProcessHandle(), m_retryEvent.getHandle(),
                     m_commandFailure, m_notificationFailure};
  DWORD result = WaitForMultipleObjects(4, events, FALSE, INFINITE);
  if (result == WAIT_OBJECT_0 || result == WAIT_OBJECT_0 + 1) return;
  if (result == WAIT_OBJECT_0 + 2 || result == WAIT_OBJECT_0 + 3) {
    // The helper normally exits on its own after closing its pipes.
    if (WaitForMultipleObjects(2, events, FALSE, 2000) == WAIT_TIMEOUT && !isTerminating()) {
      try {
        m_log->warning(_T("Terminating desktop process after its IPC channel failed"));
        m_process->kill();
      } catch (Exception &e) {
        m_log->error(_T("Cannot terminate desktop process: %s"), e.getMessage());
      }
    }
  }
  // Only start a replacement after the previous process exits or this watcher stops.
  m_process->waitForExit();
}

void DesktopServerWatcher::onTerminate()
{
  m_retryEvent.notify();
  m_process->stopWait();
}

void DesktopServerWatcher::start()
{
  int pipeNotConnectedErrorCount = 0;

  for (int i = 0; i < 5; i++) {
    if (isTerminating()) {
      throw Exception(_T("Desktop process startup cancelled"));
    }
    try {
      m_process->start();
      return;
    } catch (SystemException &sysEx) {
      // It can be XP specific error.
      if (sysEx.getErrorCode() == 233 || sysEx.getErrorCode() == 87) {
        pipeNotConnectedErrorCount++;

        DWORD sessionId = WTS::getActiveConsoleSessionId(m_log);

        bool isXPFamily = Environment::isWinXP() || Environment::isWin2003Server();
        bool needXPTrick = (isXPFamily) && (sessionId > 0) && (pipeNotConnectedErrorCount >= 3);

        // Try start as current user with xp trick.
        if (needXPTrick) {
          if (isTerminating()) {
            throw Exception(_T("Desktop process startup cancelled"));
          }
          doXPTrick();
          if (isTerminating()) {
            throw Exception(_T("Desktop process startup cancelled"));
          }
          m_process->start();
          return;
        }
      } else {
        throw;
      }
    }
    m_retryEvent.waitForEvent(3000);
  } // for 
  throw Exception(_T("Failed to start the desktop process after five attempts"));
}

void DesktopServerWatcher::doXPTrick()
{
  m_log->info(_T("Trying to do WindowsXP trick to start process on separate session"));

  try {
    WinStaLibrary winSta;

    WCHAR password[1];
    memset(password, 0, sizeof(password));

    if (winSta.WinStationConnectW(NULL, 0, WTS::getActiveConsoleSessionId(m_log),
      password, 0) == FALSE) {
      throw SystemException(_T("Failed to call WinStationConnectW"));
    }

    // Get path to tvnserver binary.
    StringStorage pathToBinary;
    Environment::getCurrentModulePath(&pathToBinary);

     // Start current console process that will lock workstation (not using Xp Trick).
    CurrentConsoleProcess lockWorkstation(m_log, false, pathToBinary.getString(),
      _T("-lockworkstation"));
    lockWorkstation.start();
    lockWorkstation.waitForExit();

     // Check exit code (exit code is GetLastError() value in case of system error,
     // LockWorkstation() in child process failed, or 0 if workstation is locked).
    DWORD exitCode = lockWorkstation.getExitCode();

    if (exitCode != 0) {
      throw SystemException(exitCode);
    }
  } catch (SystemException &ex) {
    m_log->error(ex.getMessage());
    throw;
  }
}
