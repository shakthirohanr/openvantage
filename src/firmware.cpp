// SPDX-License-Identifier: GPL-3.0-or-later
#include "firmware.h"

#include <QDir>
#include <QFile>
#include <QRegularExpression>

namespace
{
QString
read_line (const QString &path)
{
  QFile file (path);
  if (!file.open (QIODevice::ReadOnly))
    return {};
  return QString::fromUtf8 (file.readLine (1024)).trimmed ();
}

int
number (const QVariant &value)
{
  bool valid = false;
  const int result = value.toInt (&valid);
  return valid && result >= 0 ? result : -1;
}

QStringList
profiles_in (const QString &text)
{
  static const QRegularExpression token ("\\A[a-z][a-z0-9-]*\\z");
  const auto result = text.simplified ().split (' ', Qt::SkipEmptyParts);
  for (const auto &word : result)
    if (!token.match (word).hasMatch ())
      return {};
  return result;
}
} // namespace

Firmware
discover_firmware (const QString &root)
{
  Firmware state;
  QStringList profiles;
  const QDir devices (root + "/class/platform-profile");
  for (const auto &entry : devices.entryList (QDir::Dirs | QDir::NoDotAndDotDot))
    {
      const QString dir = devices.filePath (entry) + "/";
      if (read_line (dir + "name") == "lenovo-wmi-gamezone")
        profiles << dir;
    }
  state.profile_present = !profiles.isEmpty ();
  if (profiles.size () == 1)
    {
      state.profile_dir = profiles.first ();
      const auto current = profiles_in (read_line (state.profile_dir + "profile"));
      if (current.size () == 1)
        state.profile = current.first ();
      state.choices = profiles_in (read_line (state.profile_dir + "choices"));
    }

  // These classes have no shared numeric index. Never guess between devices.
  const QDir drivers (root + "/class/firmware-attributes");
  const auto candidates = drivers.entryList (
    { "lenovo-wmi-other", "lenovo-wmi-other-*" }, QDir::Dirs | QDir::NoDotAndDotDot);
  if (candidates.size () != 1)
    {
      state.limit_present = !candidates.isEmpty ();
      return state;
    }
  const QString dir = drivers.filePath (candidates.first ()) + "/attributes/cpu_temp/";
  if (!QFileInfo::exists (dir + "current_value"))
    return state;
  state.limit_present = true;
  state.limit_dir = dir;
  state.limit = number (read_line (dir + "current_value"));
  state.minimum = number (read_line (dir + "min_value"));
  state.maximum = number (read_line (dir + "max_value"));
  if (read_line (dir + "type") == "integer")
    state.step = number (read_line (dir + "scalar_increment"));
  state.default_limit = number (read_line (dir + "default_value"));
  return state;
}

bool
Firmware::allows_mode (const QString &mode) const
{
  return (mode == "custom" || mode == "max-power")
         && choices.contains (mode) && choices.contains (profile);
}

bool
Firmware::limit_applicable () const
{
  // Max Power can report the saved Custom limit without enforcing it.
  return profile != "max-power";
}

bool
Firmware::allows_limit (int degrees) const
{
  return profile == "custom" && allows_mode ("custom") && minimum > 0
         && maximum >= minimum && step > 0 && limit >= minimum && limit <= maximum
         && (limit - minimum) % step == 0
         && degrees >= minimum && degrees <= maximum && (degrees - minimum) % step == 0;
}

bool
Firmware::has_saved_limit () const
{
  return limit != default_limit && allows_limit (limit);
}

QVariantMap
Firmware::capabilities () const
{
  return { { "Version", 1 }, { "Profile", profile }, { "Choices", choices },
           { "Limit", limit }, { "Minimum", minimum }, { "Maximum", maximum },
           { "Step", step }, { "Default", default_limit } };
}

Firmware
parse_capabilities (const QVariantMap &data)
{
  Firmware state;
  state.profile = data.value ("Profile").toString ();
  state.choices = data.value ("Choices").toStringList ();
  state.limit = number (data.value ("Limit"));
  state.minimum = number (data.value ("Minimum"));
  state.maximum = number (data.value ("Maximum"));
  state.step = number (data.value ("Step"));
  state.default_limit = number (data.value ("Default"));
  return state;
}
