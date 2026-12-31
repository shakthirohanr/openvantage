// SPDX-License-Identifier: GPL-3.0-or-later
#include "authorization.h"

#include <PolkitQt1/Authority>
#include <PolkitQt1/Subject>
#include <QCoreApplication>

void
authorize (const QString &sender, const QString &action, AuthorizationReply done)
{
  using Authority = PolkitQt1::Authority;
  auto *authority = Authority::instance ();
  if (!authority || authority->hasError ())
    return done (false);
  // The service accepts only one pending request at a time.
  QObject::connect (authority, &Authority::checkAuthorizationFinished, qApp,
                    [authority, done] (Authority::Result result) {
                      done (!authority->hasError () && result == Authority::Yes);
                    }, Qt::SingleShotConnection);
  authority->checkAuthorization (action, PolkitQt1::SystemBusNameSubject (sender),
                                  Authority::AllowUserInteraction);
}
