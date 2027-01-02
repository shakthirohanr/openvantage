// SPDX-License-Identifier: GPL-3.0-or-later
#include "status.h"

#include "firmware.h"
#include "keyboard.h"

void
append_status (Report &report, Source source, const Snapshot &state)
{
  report.readable |= state.readable ();
  if (source == Source::Profile)
    {
      const auto *profile = state.find ({});
      if (!profile)
        report.lines << "profile=unavailable";
      else
        {
          report.lines << "profile.active=" + profile->current
                       << "profile.choices=" + profile->choices.join (',');
          if (!state.degraded.isEmpty ())
            report.lines << "profile.degraded=" + state.degraded;
        }
      return;
    }

  if (state.incomplete || !state.readable ())
    report.lines << "battery=unavailable";
  else if (state.settings.isEmpty ())
    report.lines << "battery=unsupported";
  for (const auto &battery : state.settings)
    {
      const QString key = "battery." + battery.id + ".";
      if (battery.availability != Availability::Available)
        report.lines << key + "charge=" + (battery.availability == Availability::Unsupported
                                             ? "unsupported" : "unavailable");
      else
        report.lines << key + "charge=" + battery.current
                     << key + "choices=" + battery.choices.join (',');
      const auto &health = battery.health;
      if (health.capacity > 0)
        report.lines << key + "health-percent=" + QString::number (health.capacity);
      if (health.cycles >= 0)
        report.lines << key + "cycles=" + QString::number (health.cycles);
      if (health.full_wh > 0)
        report.lines << key + "full-wh=" + QString::number (health.full_wh);
      if (health.design_wh > 0)
        report.lines << key + "design-wh=" + QString::number (health.design_wh);
    }
}

void
read_keyboard (Report &report, const QString &root)
{
  const auto light = read_led (root, KeyboardControl::Backlight);
  const auto lock = read_led (root, KeyboardControl::FnLock);
  if (light.available ())
    report.lines << QString ("keyboard.backlight=%1").arg (light.level)
                 << QString ("keyboard.backlight.max=%1").arg (light.maximum);
  if (lock.available ())
    report.lines << QString ("keyboard.fn-lock=%1").arg (lock.level ? "on" : "off");
  report.readable |= light.available () || lock.available ();
}

void
read_firmware (Report &report, const QString &sysfs_root)
{
  const auto state = discover_firmware (sysfs_root);
  if (state.profile.isEmpty ())
    report.lines << (state.profile_present ? "firmware.profile=unavailable"
                                           : "firmware.profile=unsupported");
  else
    {
      report.readable = true;
      report.lines << "firmware.profile=" + state.profile
                   << "firmware.choices=" + state.choices.join (',');
    }
  if (!state.limit_applicable ())
    return;
  if (state.limit < 0)
    report.lines << (state.limit_present ? "cpu.temperature-limit=unavailable"
                                         : "cpu.temperature-limit=unsupported");
  else
    {
      report.readable = true;
      report.lines << QString ("cpu.temperature-limit=%1").arg (state.limit);
      if (state.minimum >= 0 && state.maximum >= state.minimum)
        report.lines << QString ("cpu.temperature-limit.range=%1-%2")
                          .arg (state.minimum).arg (state.maximum);
      else
        report.lines << "cpu.temperature-limit.range=unavailable";
    }
}
