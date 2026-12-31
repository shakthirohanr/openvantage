// SPDX-License-Identifier: GPL-3.0-or-later
#include "advanced.h"
#include "bus.h"
#include "i18n.h"

#include <QDBusReply>

namespace
{
QDBusMessage
method (const QString &owner, const QString &name)
{
  return QDBusMessage::createMethodCall (owner, helper_path, helper_service, name);
}

QString
helper_error (const QDBusMessage &reply)
{
  const auto name = reply.errorName ();
  if (name.endsWith (".ServiceUnknown") || name.endsWith (".NameHasNoOwner")
      || name.endsWith (".Disconnected"))
    return translate ("The optional OpenVantage firmware helper is unavailable.");
  if (name.endsWith (".Busy"))
    return translate ("Another firmware change is in progress.");
  if (name.endsWith (".Changed") || name.endsWith (".Unsupported"))
    return translate ("The firmware settings changed or are unsupported. Refresh and check the range.");
  if (name.endsWith (".Mismatch") || name.endsWith (".WriteFailed"))
    return translate ("The firmware did not confirm this change. Refresh to check the current value.");
  return request_error (reply);
}

void
capabilities (QObject *context, const QString &service, FirmwareReply done)
{
  send_call (context, method (service, "GetCapabilities"),
             [done] (const QDBusMessage &reply) {
    const QDBusReply<QVariantMap> data = reply;
    if (!data.isValid ())
      return done ({ discover_firmware ("/sys"), helper_error (reply), false });
    if (data.value ().value ("Version") != 1)
      return done ({ discover_firmware ("/sys"),
                     translate ("This firmware helper version is incompatible."), false });
    done ({ parse_capabilities (data.value ()), {}, true });
  });
}
} // namespace

void
read_advanced (QObject *context, FirmwareReply done)
{
  capabilities (context, helper_service, std::move (done));
}

void
change_firmware (QObject *context, const QString &mode, int degrees,
                 FirmwareReply done)
{
  read_advanced (context, [=] (FirmwareResult before) {
    if (!before.connected)
      return done (before);
    const bool temperature = mode.isEmpty ();
    const auto &state = before.state;
    if (temperature && !state.allows_limit (degrees))
      before.error = state.profile == "custom"
        ? translate ("Check the CPU limit, allowed range and step in Advanced.")
        : translate ("Select Custom firmware mode before setting the CPU limit.");
    if (!temperature && !state.allows_mode (mode))
      before.error = translate ("This firmware mode is not available on this laptop.");
    if (!before.error.isEmpty () || (temperature ? state.limit == degrees : state.profile == mode))
      return done (before);

    read_owner (context, helper_service, [=] (const QString &owner) {
      if (owner.isEmpty ())
        return done ({ before.state, translate ("The firmware helper stopped. Refresh and try again.") });
      auto request = method (owner, temperature ? "SetCpuTemperatureLimit" : "SetFirmwareProfile");
      request << (temperature ? QVariant (degrees) : QVariant (mode));
      request.setInteractiveAuthorizationAllowed (true);
      send_call (context, request, [=] (const QDBusMessage &reply) {
        const QDBusReply<QVariantMap> response = reply;
        const auto observed = parse_capabilities (response.value ());
        const bool confirmed = response.isValid () && response.value ().value ("Version") == 1
          && (temperature ? observed.limit == degrees && observed.allows_limit (degrees)
                          : observed.profile == mode);
        const QString failure = response.isValid () ? QString () : helper_error (reply);
        capabilities (context, owner, [=] (FirmwareResult after) {
          if (!failure.isEmpty ())
            after.error = failure;
          else if (!confirmed || !after.connected
                   || (temperature ? after.state.limit != degrees || !after.state.allows_limit (degrees)
                                   : after.state.profile != mode))
            after.error = translate ("The firmware change could not be verified. Check the current settings.");
          done (after);
        });
      }, 125000);
    });
  });
}
