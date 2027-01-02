// SPDX-License-Identifier: GPL-3.0-or-later
#include "service.h"
#include "firmware.h"

#include <QCoreApplication>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QFile>
#include <QPointer>

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace
{
constexpr int idle_ms = 20000;
constexpr int settle_ms = 300;

QString
error_name (const char *reason)
{
  return QString (helper_service) + ".Error." + reason;
}

struct Attribute
{
  QString path;
  struct stat identity {};

  bool capture (const QString &file)
  {
    path = file;
    return ::lstat (QFile::encodeName (path).constData (), &identity) == 0
           && S_ISREG (identity.st_mode);
  }

  bool unchanged () const
  {
    struct stat current {};
    return ::lstat (QFile::encodeName (path).constData (), &current) == 0
           && current.st_dev == identity.st_dev && current.st_ino == identity.st_ino;
  }

  int write_once (const QByteArray &value) const;
};

// Return the original system error even if closing the attribute changes errno.
int
Attribute::write_once (const QByteArray &value) const
{
  // Never create a missing attribute or retry a short write.
  const int fd = ::open (QFile::encodeName (path).constData (),
                         O_WRONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
  if (fd < 0)
    return errno;
  int error = 0;
  struct stat current {};
  if (::fstat (fd, &current))
    error = errno;
  else if (current.st_dev != identity.st_dev || current.st_ino != identity.st_ino)
    error = ESTALE;
  else
    {
      const auto count = ::write (fd, value.constData (), value.size ());
      if (count != value.size ())
        error = count < 0 ? errno : EIO;
    }
  if (::close (fd) && !error)
    error = errno;
  return error;
}
} // namespace

struct FirmwareService::Request
{
  QDBusConnection bus;
  QDBusMessage call;
  Operation operation;
  Firmware before;
  QString mode;
  int degrees;
  Attribute profile {};
  Attribute limit {};

  bool temperature () const
  {
    return operation == Operation::SetLimit || operation == Operation::ReapplyLimit;
  }

  QString action () const
  {
    if (operation == Operation::EnterCustom)
      return "io.github.shakthirohanr.openvantage.enter-custom";
    if (temperature ())
      return "io.github.shakthirohanr.openvantage.set-temperature";
    return "io.github.shakthirohanr.openvantage.set-firmware";
  }
};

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
FirmwareService::EnterCustomMode ()
{
  // This operation never accepts a temperature from the caller.
  return change (Operation::EnterCustom, "custom", -1);
}

QVariantMap
FirmwareService::SetFirmwareProfile (const QString &mode)
{
  return change (Operation::SetMode, mode, -1);
}

QVariantMap
FirmwareService::SetCpuTemperatureLimit (int degrees)
{
  return change (Operation::SetLimit, {}, degrees);
}

QVariantMap
FirmwareService::ReapplyCpuTemperatureLimit (int expected)
{
  return change (Operation::ReapplyLimit, {}, expected);
}

QVariantMap
FirmwareService::change (Operation operation, const QString &mode, int degrees)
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
  Request request { bus, call, operation, before, mode, degrees };
  if (request.temperature () ? !before.allows_limit (degrees) : !before.allows_mode (mode))
    {
      sendErrorReply (error_name ("Unsupported"), "Invalid mode, range or step.");
      return {};
    }
  // A reapply is only allowed to write the current Custom value. Never
  // overwrite a newer setting if it changed after the client read it.
  if (operation == Operation::ReapplyLimit && before.limit != degrees)
    {
      sendErrorReply (error_name ("Changed"), "The saved limit changed.");
      return {};
    }
  if ((!request.temperature () && before.profile == mode)
      || (operation == Operation::SetLimit && before.limit == degrees))
    return before.capabilities ();

  const bool check_limit = request.temperature ()
                           || (operation == Operation::EnterCustom && !before.limit_dir.isEmpty ());
  if (!request.profile.capture (before.profile_dir + "profile")
      || (check_limit && !request.limit.capture (before.limit_dir + "current_value")))
    {
      sendErrorReply (error_name ("Changed"), "Attribute unavailable.");
      return {};
    }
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
  authorize (sender, request.action (), [self, request] (bool allowed) {
    if (!self || !self->pending)
      return;
    self->idle.stop ();
    if (!allowed)
      return self->finish (request, request.call.createErrorReply (
        QDBusError::AccessDenied, "Authorization denied."));
    self->apply (request);
  });
  return {};
}

void
FirmwareService::apply (const Request &request)
{
  // Recheck the caller and the snapshot before each write, including after
  // the mode settles. The original authorization is scoped to this request.
  const auto &bus = request.bus;
  const auto &call = request.call;
  if (!bus.isConnected () || !bus.interface ()
      || !bus.interface ()->isServiceRegistered (call.service ()).value ())
    return finish (request, {});

  const auto now = discover_firmware (root);
  const auto &before = request.before;
  if (now.profile_dir != before.profile_dir || now.limit_dir != before.limit_dir
      || now.capabilities () != before.capabilities () || !request.profile.unchanged ()
      || (request.operation == Operation::EnterCustom && !request.limit.path.isEmpty ()
          && !request.limit.unchanged ()))
    return finish (request, call.createErrorReply (error_name ("Changed"), "Firmware state changed."));

  const auto &attribute = request.temperature () ? request.limit : request.profile;
  const auto value = request.temperature () ? QByteArray::number (request.degrees)
                                            : request.mode.toLatin1 ();
  const int error = attribute.write_once (value + '\n');
  if (error)
    return finish (request, call.createErrorReply (error_name (error == ESTALE ? "Changed" : "WriteFailed"),
                                                  QString::fromLocal8Bit (std::strerror (error))));

  if (request.temperature () || request.mode == "custom")
    QTimer::singleShot (settle_ms, this, [this, request] { verify (request); });
  else
    verify (request);
}

void
FirmwareService::verify (const Request &request)
{
  const auto after = discover_firmware (root);
  const auto &call = request.call;
  if (!request.profile.unchanged () || after.profile_dir != request.before.profile_dir
      || (request.temperature () && (!request.limit.unchanged ()
                                     || after.limit_dir != request.before.limit_dir
                                     || !after.allows_limit (request.degrees))))
    return finish (request, call.createErrorReply (error_name ("Changed"), "Firmware state changed."));
  if (request.temperature () ? after.limit != request.degrees : after.profile != request.mode)
    return finish (request, call.createErrorReply (error_name ("Mismatch"), "Change not confirmed."));

  // Only EnterCustom can continue to a second write. Use the validated
  // Custom value, which can differ from the value in the previous profile.
  if (request.operation == Operation::EnterCustom && after.has_saved_limit ())
    {
      Request next { request.bus, call, Operation::ReapplyLimit, after, {}, after.limit,
                     request.profile, request.limit };
      const QString path = after.limit_dir + "current_value";
      if (next.limit.path.isEmpty () ? !next.limit.capture (path) : next.limit.path != path)
        return finish (request, call.createErrorReply (error_name ("Changed"), "Limit unavailable."));
      return apply (next);
    }

  auto result = after.capabilities ();
  if (request.operation == Operation::ReapplyLimit)
    result.insert ("LimitReapplied", true);
  finish (request, call.createReply (QVariant (result)));
}

void
FirmwareService::finish (const Request &request, const QDBusMessage &reply)
{
  pending = false;
  idle.start (idle_ms);
  if (reply.type () != QDBusMessage::InvalidMessage)
    request.bus.send (reply);
}
