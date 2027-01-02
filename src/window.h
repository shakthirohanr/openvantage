// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "display.h"
#include "power.h"

#include <QFrame>

class DisplayPanel;
class FirmwarePanel;
class KeyboardPanel;
class QHBoxLayout;
class QLabel;
class QMenu;
class QScrollArea;
class QSystemTrayIcon;
class QVBoxLayout;

class SettingsPanel : public QFrame
{
protected:
  SettingsPanel (const QString &title, const QString &status_name);
  void show_status (const QString &text, bool warning = false);
  QHBoxLayout *header;
  QVBoxLayout *body;
  QLabel *status;

private:
  QLabel *warning_icon;
};

class PowerWindow : public QWidget
{
  Q_OBJECT

public:
  explicit PowerWindow (bool use_tray, ReadDisplay read_screen = read_display);
  void start ();

protected:
  void closeEvent (QCloseEvent *event) override;
  void hideEvent (QHideEvent *event) override;
  bool eventFilter (QObject *object, QEvent *event) override;

private slots:
  void refresh ();
  void resume (bool sleeping);
  void show_window ();
  void tray_lost ();

private:
  void create_tray ();
  void update_menu ();
  void quit ();

  PowerSource charging { Source::Charging };
  PowerSource profile { Source::Profile };
  FirmwarePanel *firmware;
  DisplayPanel *display;
  KeyboardPanel *keyboard;
  bool quitting = false;
  QScrollArea *settings;
  int fitted_height = 0;
  QSystemTrayIcon *tray = nullptr;
  QMenu *menu = nullptr;
};

QLabel *heading (const QString &text, double scale = 1.1);
QLabel *detail_label (const QString &text = {});
QString choice_label (const QString &value);
void add_tray_choices (QMenu *menu, PowerSource &source, const QString &title);
