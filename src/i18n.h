// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QString>
#include <libintl.h>

inline QString
translate (const char *message)
{
  return QString::fromUtf8 (gettext (message));
}
