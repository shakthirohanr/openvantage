// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "advanced.h"
#include "window.h"

class KLed;
class QPushButton;
class QSpinBox;

class FirmwarePanel : public SettingsPanel
{
  Q_OBJECT

public:
  FirmwarePanel ();
  void refresh ();
  void clear_feedback ();
  void cancel_review ();

signals:
  void reveal (QWidget *target);

private:
  void set_expanded (bool expanded);
  void show_summary ();
  void display (const FirmwareResult &result, int attempted = -1);
  void update_input ();
  void review_restore ();
  void change (const QString &mode, int degrees = -1);

  Firmware state;
  QPushButton *toggle;
  KLed *mode_led;
  QLabel *summary;
  QWidget *controls;
  QPushButton *custom;
  QPushButton *max_power;
  QLabel *hint;
  QWidget *temperature;
  QLabel *current_limit;
  QLabel *range;
  QWidget *editor;
  QSpinBox *limit;
  QPushButton *apply;
  QPushButton *restore;
  QWidget *review;
  QLabel *question;
  QPushButton *confirm;
  QPushButton *cancel;
  int proposed = -1;
  bool connected = false;
  bool reading = false;
  bool changing = false;
  bool refresh_pending = false;
};
