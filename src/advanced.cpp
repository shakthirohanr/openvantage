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
  if (name.endsWith (".UnknownMethod"))
    return translate ("Update the OpenVantage firmware helper to use this operation.");
  if (name.endsWith (".Changed") || name.endsWith (".Unsupported"))
    return translate ("The firmware settings changed or are unsupported. Refresh and check the range.");
  if (name.endsWith (".WriteFailed"))
    {
      const auto reason = reply.errorMessage ().simplified ();
      if (reason.isEmpty () || reason == "Firmware write failed.")
        return translate ("The helper could not write the firmware setting.");
      return translate ("The helper could not write the firmware setting (%1).").arg (reason);
    }
  if (name.endsWith (".Mismatch"))
    return translate ("The firmware did not confirm the requested setting.");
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

void
write_setting (QObject *context, const QString &owner, const QString &operation,
               const QVariant &value, FirmwareReply done)
{
  auto request = method (owner, operation);
  if (value.isValid ())
    request << value;
  request.setInteractiveAuthorizationAllowed (true);
  send_call (context, request, [=] (const QDBusMessage &reply) {
    const QDBusReply<QVariantMap> response = reply;
    const QString failure = response.isValid () ? QString () : helper_error (reply);
    const bool compatible = response.isValid () && response.value ().value ("Version") == 1;
    const auto reported = compatible ? parse_capabilities (response.value ()) : Firmware {};
    capabilities (context, owner, [=] (FirmwareResult after) {
      // Verify the temperature attributes only when they are active.
      const bool matches = reported.profile == after.state.profile
                           && (reported.profile != "custom"
                               || reported.capabilities () == after.state.capabilities ());
      if (!failure.isEmpty ())
        after.error = failure;
      else if (after.connected && (!compatible || !matches))
        after.error = translate ("The firmware change could not be verified.");
      else if (after.connected && operation == "EnterCustomMode" && reported.profile == "custom")
        {
          const bool reapplied = response.value ().value ("LimitReapplied").toBool ();
          if (reapplied != reported.has_saved_limit ())
            after.error = translate ("The firmware change could not be verified.");
          else
            after.reapplied = reapplied;
        }
      done (after);
    });
  }, 125000);
}

void
write_limit (QObject *context, const QString &owner, int degrees, bool reapply,
             FirmwareReply done)
{
  // Older helpers silently skip equal values. A distinct operation requires
  // an actual write and fails explicitly if the helper predates it.
  const auto operation = reapply ? "ReapplyCpuTemperatureLimit" : "SetCpuTemperatureLimit";
  write_setting (context, owner, operation, degrees, [=] (FirmwareResult after) {
    const auto &state = after.state;
    if (after.error.isEmpty () && state.limit == degrees && state.allows_limit (degrees))
      {
        after.reapplied = reapply;
        return done (after);
      }
    if (after.error.isEmpty ())
      after.error = translate ("The firmware change could not be verified.");
    if (after.connected && !state.profile.isEmpty () && state.profile != "custom")
      after.error += " " + translate ("The laptop left Custom mode.");
    if (reapply && after.connected && state.profile == "custom")
      after.error = translate ("Custom mode is active. The saved CPU limit may be inactive. %1")
                      .arg (after.error);
    if (state.limit_applicable () && (!reapply || state.limit != degrees))
      {
        if (state.limit >= 0)
          after.error += " " + translate ("Requested %1 °C. Current limit: %2 °C.")
                                 .arg (degrees).arg (state.limit);
        else
          after.error += " " + translate ("Requested %1 °C. The current limit is unavailable.")
                                 .arg (degrees);
      }
    done (after);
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
                 FirmwareReply done, const QVariantMap &reviewed)
{
  read_advanced (context, [=] (FirmwareResult before) {
    if (!before.connected)
      return done (before);
    const bool temperature = mode.isEmpty ();
    const auto &state = before.state;
    if (!reviewed.isEmpty () && state.capabilities () != reviewed)
      {
        before.error = translate ("The firmware settings changed. Review the current values and try again.");
        return done (before);
      }
    if (temperature && !state.allows_limit (degrees))
      before.error = state.profile == "custom"
        ? translate ("Check the CPU limit, allowed range and step under Lenovo firmware.")
        : translate ("Select Custom firmware mode before setting the CPU limit.");
    if (!temperature && !state.allows_mode (mode))
      before.error = translate ("This firmware mode is not available on this laptop.");
    if (!before.error.isEmpty () || (!temperature && state.profile == mode))
      return done (before);

    read_owner (context, helper_service, [=] (const QString &owner) {
      if (owner.isEmpty ())
        return done ({ before.state, translate ("The firmware helper stopped. Refresh and try again.") });
      if (temperature)
        return write_limit (context, owner, degrees, state.limit == degrees, done);
      const bool custom = mode == "custom";
      write_setting (context, owner, custom ? "EnterCustomMode" : "SetFirmwareProfile",
                     custom ? QVariant () : QVariant (mode), [=] (FirmwareResult after) {
        if (after.error.isEmpty () && after.state.profile != mode)
          after.error = translate ("The firmware change could not be verified.");
        if (custom && !after.error.isEmpty () && after.connected && after.state.profile == "custom")
          after.error = translate ("Custom mode is active. The saved CPU limit may be inactive. %1")
                          .arg (after.error);
        done (after);
      });
    });
  });
}
