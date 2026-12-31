// SPDX-License-Identifier: GPL-3.0-or-later
#include "power.h"
#include "bus.h"

#include <QDBusArgument>
#include <QDBusReply>
#include <QRegularExpression>

bool
valid_profile (const QString &name)
{
  static const QRegularExpression pattern ("\\A[a-z][a-z0-9-]{0,63}\\z");
  return pattern.match (name).hasMatch ();
}

static void
read_provider (QObject *context, const QString &service, Discovered done)
{
  const QString path = service == profiles
    ? "/org/freedesktop/UPower/PowerProfiles" : "/net/hadess/PowerProfiles";
  send_call (context, get_properties (service, path, service),
             [context, service, path, done] (const QDBusMessage &message) {
    QDBusReply<QVariantMap> reply = message;
    if (!reply.isValid () || reply.value ().isEmpty ())
      {
        const auto error = reply.error ().type ();
        if (service == profiles
            && (reply.isValid () || error == QDBusError::ServiceUnknown
                || error == QDBusError::UnknownInterface
                || error == QDBusError::UnknownMethod
                || error == QDBusError::UnknownObject
                || message.errorName ().endsWith (".NameHasNoOwner")))
          return read_provider (context, legacy_profiles, done);
        return done ({});
      }

    const auto p = reply.value ();
    if (p.value ("Profiles").typeId () != qMetaTypeId<QDBusArgument> ())
      return done ({});
    const auto list = p.value ("Profiles").value<QDBusArgument> ();
    Setting profile;
    profile.path = path;
    profile.current = p.value ("ActiveProfile").toString ();
    if (!valid_profile (profile.current) || list.currentSignature () != "aa{sv}")
      return done ({});
    for (const auto &entry : qdbus_cast<QList<QVariantMap>> (list))
      {
        const QString name = entry.value ("Profile").toString ();
        if (valid_profile (name) && !profile.choices.contains (name))
          profile.choices << name;
      }
    profile.availability = Availability::Available;
    profile.writable = !profile.choices.isEmpty ();
    Snapshot result;
    result.service = service;
    result.settings << profile;
    result.degraded = p.value ("PerformanceDegraded").toString ().simplified ();
    read_owner (context, service, [result, done] (const QString &owner) mutable {
      result.owner = owner;
      done (owner.isEmpty () ? Snapshot {} : result);
    });
  });
}

void
read_profiles (QObject *context, Discovered done)
{
  read_provider (context, profiles, std::move (done));
}
