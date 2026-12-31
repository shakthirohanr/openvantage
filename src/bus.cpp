// SPDX-License-Identifier: GPL-3.0-or-later
#include "bus.h"

#include <QDBusConnection>
#include <QDBusReply>
#include <QDBusPendingCallWatcher>
#include <QTimer>

void
send_call (QObject *context, const QDBusMessage &request, Reply done,
           int timeout_ms)
{
  const auto bus = QDBusConnection::systemBus ();
  if (!bus.isConnected ())
    {
      QTimer::singleShot (0, context, [done] {
        done (QDBusMessage::createError (QDBusError::Disconnected, {}));
      });
      return;
    }

  auto *watcher = new QDBusPendingCallWatcher (
    bus.asyncCall (request, timeout_ms), context);
  QObject::connect (watcher, &QDBusPendingCallWatcher::finished, context,
                    [watcher, done] {
                      watcher->deleteLater ();
                      done (watcher->reply ());
                    });
}

QDBusMessage
get_properties (const QString &service, const QString &path,
                const QString &interface)
{
  auto request = QDBusMessage::createMethodCall (service, path,
                                                properties_interface, "GetAll");
  request << interface;
  return request;
}

void
read_owner (QObject *context, const QString &service,
            std::function<void (const QString &)> done)
{
  auto request = QDBusMessage::createMethodCall (
    "org.freedesktop.DBus", "/org/freedesktop/DBus",
    "org.freedesktop.DBus", "GetNameOwner");
  request << service;
  send_call (context, request, [done] (const QDBusMessage &reply) {
    done (QDBusReply<QString> (reply).value ());
  });
}
