// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "advanced.h"
#include <QDialog>

class QLabel;
class QPushButton;
class QSpinBox;

class AdvancedDialog : public QDialog
{
public:
  explicit AdvancedDialog (QWidget *parent);
  void refresh ();

private:
  void apply_limit (int value);
  void change (const QString &mode, int degrees = -1);
  void display (const FirmwareResult &result);
  void set_busy ();

  Firmware state;
  QLabel *mode_label;
  QPushButton *custom;
  QPushButton *max_power;
  QLabel *temperature_label;
  QSpinBox *limit;
  QPushButton *apply;
  QPushButton *restore;
  QLabel *feedback;
  QPushButton *reload;
  bool busy = false;
};
