// SPDX-License-Identifier: GPL-3.0-or-later
#include "bus.h"
#include "i18n.h"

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

QString
request_error (const QDBusMessage &reply)
{
  const QString error = reply.errorName ().toLower ();
  if (error.contains ("cancel"))
    return translate ("Authorization was canceled.");
  if (error.contains ("denied") || error.contains ("authoriz")
      || error.contains ("permission"))
    return translate ("Permission denied. Check your session permissions.");
  if (error.endsWith (".noreply") || error.contains ("timeout")
      || error.contains ("timedout"))
    return translate ("The request timed out. Check the current setting before trying again.");
  if (error.endsWith (".unknownmethod") || error.endsWith (".unknowninterface"))
    return translate ("The installed service does not support this operation.");
  if (error.endsWith (".unknownobject"))
    return translate ("The device is no longer available.");
  return translate ("The service could not complete the request (%1).")
    .arg (reply.errorName ());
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
