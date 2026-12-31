// SPDX-License-Identifier: GPL-3.0-or-later
#include "window.h"
#include "i18n.h"

#include <QApplication>
#include <QDBusConnection>
#include <QDBusServiceWatcher>
#include <QMenu>
#include <QSystemTrayIcon>

void
add_tray_choices (QMenu *menu, PowerSource &source, const QString &title)
{
  const auto &state = source.state ();
  if (state.settings.isEmpty ())
    {
      menu->addAction (title + translate (" (unavailable)"))->setEnabled (false);
      return;
    }
  for (const auto &setting : state.settings)
    {
      auto *group = menu->addMenu (title + (setting.id.isEmpty () ? "" : " · " + setting.id));
      group->setEnabled (!source.pending () && !state.incomplete && setting.writable);
      for (const auto &token : setting.choices)
        {
          auto *action = group->addAction (choice_label (token));
          action->setCheckable (true);
          action->setChecked (token == setting.current);
          QObject::connect (action, &QAction::triggered, &source,
                            [&source, token, id = setting.id] { source.change (token, id); });
        }
    }
}

void
PowerWindow::create_tray ()
{
  menu = new QMenu (this);
  tray = new QSystemTrayIcon (windowIcon (), this);
  tray->setToolTip ("OpenVantage");
  tray->setContextMenu (menu);
  connect (tray, &QSystemTrayIcon::activated, this, [this] (auto reason) {
    if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick)
      show_window ();
  });
  for (auto *source : { &charging, &profile })
    {
      connect (source, &PowerSource::updated, this, &PowerWindow::update_menu,
               Qt::QueuedConnection);
      connect (source, &PowerSource::finished, this, [this] (bool ok, const QString &message) {
        if (!ok && !isVisible ())
          {
            showNormal ();
            raise ();
            tray->showMessage ("OpenVantage", message, QSystemTrayIcon::Warning);
          }
      });
    }

  // Recover a hidden window if the desktop drops its tray host.
  auto session = QDBusConnection::sessionBus ();
  const QString watcher = "org.kde.StatusNotifierWatcher";
  auto *service = new QDBusServiceWatcher (
    watcher, session, QDBusServiceWatcher::WatchForUnregistration, this);
  connect (service, &QDBusServiceWatcher::serviceUnregistered, this, &PowerWindow::tray_lost);
  session.connect (watcher, "/StatusNotifierWatcher", watcher,
                   "StatusNotifierHostUnregistered", this, SLOT (tray_lost ()));
  connect (menu, &QMenu::aboutToHide, this, &PowerWindow::update_menu, Qt::QueuedConnection);
  update_menu ();
  tray->show ();
}

void
PowerWindow::tray_lost ()
{
  if (tray)
    tray->hide ();
  if (!isVisible ())
    show_window ();
}

void
PowerWindow::update_menu ()
{
  if (menu->isVisible ())
    return;
  // Submenus have the menu as their parent, so release them on each rebuild.
  for (auto *sub : menu->findChildren<QMenu *> (QString (), Qt::FindDirectChildrenOnly))
    delete sub;
  menu->clear ();
  menu->addAction (translate ("Open settings"), this, &PowerWindow::show_window);
  menu->addSeparator ();
  add_tray_choices (menu, charging, translate ("Charging"));
  add_tray_choices (menu, profile, translate ("Power profile"));
  menu->addSeparator ();
  menu->addAction (translate ("Quit"), qApp, &QApplication::quit);
}
