// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "display.h"
#include "window.h"

#include <QTimer>

class QComboBox;
class QPushButton;

class DisplayPanel : public SettingsPanel
{
  Q_OBJECT

public:
  explicit DisplayPanel (ReadDisplay reader = read_display, int preview_ms = 15000);
  void refresh ();
  bool active () const { return stage != Idle; }
  void revert ();

signals:
  void reveal (QWidget *target);
  void settled ();

protected:
  void hideEvent (QHideEvent *event) override;

private:
  enum Stage { Idle, Checking, Applying, Preview, Restoring };
  void render (const PanelModes &state, const QString &error = {});
  void try_rate ();
  void verify (bool accepted, bool retry);
  void countdown ();
  void restore (bool retry);
  void finish (const PanelModes &state, const QString &error = {});

  const ReadDisplay read;
  Stage stage = Idle;
  unsigned generation = 0;
  bool reading = false;
  bool queued = false;
  bool cancelled = false;
  PanelModes original;
  PanelModes trial;
  QLabel *current;
  QComboBox *rates;
  QPushButton *apply;
  QPushButton *keep;
  QPushButton *undo;
  QTimer deadline;
  QTimer tick;
};
