// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QDBusMessage>
#include <QObject>
#include <functional>

using Reply = std::function<void (const QDBusMessage &)>;

void send_call (QObject *context, const QDBusMessage &request, Reply done,
                int timeout_ms = 3000);
QDBusMessage get_properties (const QString &service, const QString &path,
                             const QString &interface);
QString request_error (const QDBusMessage &reply);
inline constexpr auto properties_interface = "org.freedesktop.DBus.Properties";

// Qt does not expose the sender on method returns. Resolve the provider's
// unique bus name separately after the initial (possibly activating) read.
void read_owner (QObject *context, const QString &service,
                 std::function<void (const QString &)> done);
