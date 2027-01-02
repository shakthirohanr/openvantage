// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QMap>
#include <QObject>
#include <QSize>
#include <functional>

struct PanelModes
{
  QString panel;                      // Connector and panel identity, never displayed.
  QSize size;
  QMap<int, QString> modes;           // Millihertz to the desktop's opaque mode ID.
  int current = 0;

  bool same_mode (const PanelModes &other) const
  {
    return !panel.isEmpty () && panel == other.panel && size == other.size
           && current == other.current && modes.contains (current)
           && modes.value (current) == other.modes.value (current);
  }

  bool matches (const PanelModes &other) const
  {
    return same_mode (other) && modes == other.modes;
  }
};

// An apply function belongs only to the just-read desktop configuration.
// Never store it across a user interaction or reuse it for rollback.
using DisplayResult = std::function<void (bool)>;
using SetRate = std::function<void (int, DisplayResult)>;
using DisplayRead = std::function<void (PanelModes, SetRate)>;
using ReadDisplay = std::function<void (QObject *, DisplayRead)>;
void read_display (QObject *context, DisplayRead done);
