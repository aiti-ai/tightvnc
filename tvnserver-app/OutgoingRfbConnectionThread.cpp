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

#include "OutgoingRfbConnectionThread.h"

OutgoingRfbConnectionThread::OutgoingRfbConnectionThread(const TCHAR *connectHost,
                                                         unsigned int connectPort,
                                                         bool viewOnly,
                                                         RfbClientManager *clientManager,
                                                         LogWriter *log)
: m_connectHost(connectHost), m_connectPort(connectPort), m_viewOnly(viewOnly),
  m_clientManager(clientManager),
  m_log(log)
{
}

OutgoingRfbConnectionThread::~OutgoingRfbConnectionThread()
{
  
}

void OutgoingRfbConnectionThread::execute()
{
  SocketIPv4 *socket = 0;

  try {
    socket = new SocketIPv4();
    socket->connect(m_connectHost.getString(), m_connectPort);
  } catch (Exception &someEx) {
    m_log->error(_T("Failed to connect to %s:%d with reason: '%s'"),
               m_connectHost.getString(), m_connectPort, someEx.getMessage());
    delete socket;
    return ;
  } catch (...) {
    delete socket;
    m_log->error(_T("Failed to create an outgoing RFB connection"));
    return;
  }

  try {
    ViewPortState viewPort;
    SocketIPv4 *clientSocket = socket;
    socket = 0; // The manager owns the socket from this point.
    m_clientManager->addNewConnection(clientSocket, &viewPort, m_viewOnly, true);
  } catch (Exception &error) {
    delete socket;
    m_log->error(_T("Failed to start an outgoing RFB client: %s"), error.getMessage());
  } catch (...) {
    delete socket;
    m_log->error(_T("Failed to start an outgoing RFB client"));
  }
}
