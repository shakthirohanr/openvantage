// SPDX-License-Identifier: GPL-3.0-or-later
#include "service.h"
#include "firmware.h"

#include <QCoreApplication>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QFile>
#include <QPointer>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace
{
constexpr int idle_ms = 20000;

QString
error_name (const char *reason)
{
  return QString (helper_service) + ".Error." + reason;
}

bool
write_once (const QString &path, const struct stat &identity, const QByteArray &value)
{
  // Never create a missing attribute or retry a short write.
  const int fd = ::open (QFile::encodeName (path).constData (),
                         O_WRONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
  if (fd < 0)
    return false;
  struct stat current {};
  if (::fstat (fd, &current) || current.st_dev != identity.st_dev
      || current.st_ino != identity.st_ino)
    {
      ::close (fd);
      return false;
    }
  const auto count = ::write (fd, value.constData (), value.size ());
  return ::close (fd) == 0 && count == value.size ();
}
} // namespace

FirmwareService::FirmwareService (const QString &root, Authorize authorize)
  : root (root), authorize (std::move (authorize))
{
  idle.setSingleShot (true);
  connect (&idle, &QTimer::timeout, qApp, &QCoreApplication::quit);
  idle.start (idle_ms);
}

QVariantMap
FirmwareService::GetCapabilities ()
{
  if (!pending)
    idle.start (idle_ms);
  return discover_firmware (root).capabilities ();
}

QVariantMap
FirmwareService::SetFirmwareProfile (const QString &mode)
{
  return change (mode, -1, false);
}

QVariantMap
FirmwareService::SetCpuTemperatureLimit (int degrees)
{
  return change ({}, degrees, true);
}

QVariantMap
FirmwareService::change (const QString &mode, int degrees, bool temperature)
{
  if (!calledFromDBus ())
    return {};
  const auto call = message ();
  const auto bus = connection ();
  const QString sender = call.service ();
  if (!sender.startsWith (':') || !call.isReplyRequired ())
    {
      sendErrorReply (QDBusError::AccessDenied, "Missing caller identity or reply.");
      return {};
    }
  if (pending)
    {
      sendErrorReply (error_name ("Busy"), "A request is already pending.");
      return {};
    }

  const Firmware before = discover_firmware (root);
  if (temperature ? !before.allows_limit (degrees) : !before.allows_mode (mode))
    {
      sendErrorReply (error_name ("Unsupported"), "Invalid mode, range or step.");
      return {};
    }
  if (temperature ? before.limit == degrees : before.profile == mode)
    return before.capabilities ();

  const QString path = temperature ? before.limit_dir + "current_value"
                                   : before.profile_dir + "profile";
  struct stat identity {};
  if (::lstat (QFile::encodeName (path).constData (), &identity) || !S_ISREG (identity.st_mode))
    {
      sendErrorReply (error_name ("Changed"), "Attribute unavailable.");
      return {};
    }
  const QString action = temperature ? "io.github.shakthirohanr.openvantage.set-temperature"
                                     : "io.github.shakthirohanr.openvantage.set-firmware";
  if (!call.isInteractiveAuthorizationAllowed ())
    {
      sendErrorReply (QDBusError::AccessDenied, "Interactive authorization is required.");
      return {};
    }
  setDelayedReply (true);
  pending = true;
  // A stalled authentication agent cannot retain this service indefinitely.
  idle.start (120000);
  QPointer<FirmwareService> self (this);
  authorize (sender, action, [=] (bool allowed) {
    if (!self || !self->pending)
      return;
    self->pending = false;
    self->idle.start (idle_ms);
    if (!allowed)
      {
        bus.send (call.createErrorReply (QDBusError::AccessDenied, "Authorization denied."));
        return;
      }

    // The caller may have exited or the active mode may have changed while
    // the authorization dialog was open. A unique bus name cannot be reused.
    if (!bus.isConnected () || !bus.interface ()
        || !bus.interface ()->isServiceRegistered (sender).value ())
      return;
    const auto now = discover_firmware (self->root);
    if (now.profile_dir != before.profile_dir || now.limit_dir != before.limit_dir
        || now.capabilities () != before.capabilities ())
      {
        bus.send (call.createErrorReply (error_name ("Changed"), "Firmware state changed."));
        return;
      }
    const auto value = temperature ? QByteArray::number (degrees) : mode.toLatin1 ();
    if (!write_once (path, identity, value + '\n'))
      {
        bus.send (call.createErrorReply (error_name ("WriteFailed"), "Firmware write failed."));
        return;
      }
    const auto after = discover_firmware (self->root);
    if (after.profile_dir != before.profile_dir
        || (temperature ? after.limit_dir != before.limit_dir || after.limit != degrees
                          || !after.allows_limit (degrees)
                        : after.profile != mode))
      {
        bus.send (call.createErrorReply (error_name ("Mismatch"), "Change not confirmed."));
        return;
      }
    bus.send (call.createReply (QVariant (after.capabilities ())));
  });
  return {};
}
