// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "power.h"

#include <QWidget>

class QMenu;
class QSystemTrayIcon;

class PowerWindow : public QWidget
{
  Q_OBJECT

public:
  explicit PowerWindow (bool use_tray);
  void start ();

protected:
  void closeEvent (QCloseEvent *event) override;

private slots:
  void refresh ();
  void resume (bool sleeping);
  void show_window ();
  void tray_lost ();

private:
  void create_tray ();
  void update_menu ();

  PowerSource charging { Source::Charging };
  PowerSource profile { Source::Profile };
  QSystemTrayIcon *tray = nullptr;
  QMenu *menu = nullptr;
};

QString choice_label (const QString &value);
void add_tray_choices (QMenu *menu, PowerSource &source, const QString &title);
