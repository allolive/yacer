/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  CServiceBroker's real header declares a global instance whose type needs
 *  the whole application to construct. AESinkFactory.cpp reaches one function
 *  of it, so this stands in for the header and the test defines that function.
 */

#pragma once

class IAE;

class CServiceBroker
{
public:
  static IAE* GetActiveAE();
};
