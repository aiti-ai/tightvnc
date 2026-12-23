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

#include "IpAccessControl.h"

void IpAccessControl::serialize(DataOutputStream *output)
{
  _ASSERT((unsigned int)size() == size());
  unsigned int count = (unsigned int)size();
  output->writeUInt32(count);

  StringStorage string;

  for (size_t i = 0; i < count; i++) {
    IpAccessRule *rule = at(i);

    rule->toString(&string);

    output->writeUTF8(string.getString());
  }
}

void IpAccessControl::deserialize(DataInputStream *input)
{
  size_t count = input->readUInt32();
  vector<IpAccessRule *> rules(count, static_cast<IpAccessRule *>(0));
  try {
    StringStorage string;
    for (size_t i = 0; i < count; ++i) {
      input->readUTF8(&string);
      rules[i] = new IpAccessRule();
      if (!IpAccessRule::parse(string.getString(), rules[i])) {
        throw Exception(_T("Parsing of ip access rule is failed."));
      }
    }
  } catch (...) {
    for (size_t i = 0; i < rules.size(); ++i) {
      delete rules[i];
    }
    throw;
  }

  swap(rules);
  for (size_t i = 0; i < rules.size(); ++i) {
    delete rules[i];
  }
}
