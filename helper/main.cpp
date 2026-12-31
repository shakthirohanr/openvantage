// SPDX-License-Identifier: GPL-3.0-or-later
#include "firmware.h"
#include "authorization.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <unistd.h>

int
main (int argc, char **argv)
{
  if (::geteuid () != 0 || argc != 1)
    return 1;
  QCoreApplication app (argc, argv);
  FirmwareService service ("/sys", authorize);
  auto bus = QDBusConnection::systemBus ();
  if (!bus.registerObject (helper_path, &service, QDBusConnection::ExportScriptableSlots)
      || !bus.registerService (helper_service))
    return 1;
  return app.exec ();
}
