// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QStringList>
#include <QVariantMap>

inline constexpr auto helper_service = "io.github.shakthirohanr.openvantage.Firmware1";
inline constexpr auto helper_path = "/io/github/shakthirohanr/openvantage/Firmware1";

struct Firmware
{
  // Paths are only used inside the process doing discovery, never sent over D-Bus.
  QString profile_dir;
  QString limit_dir;
  bool profile_present = false;
  bool limit_present = false;
  QString profile;
  QStringList choices;
  int limit = -1;
  int minimum = -1;
  int maximum = -1;
  int step = -1;
  int default_limit = -1;

  bool allows_mode (const QString &mode) const;
  bool limit_applicable () const;
  bool allows_limit (int degrees) const;
  bool has_saved_limit () const;
  QVariantMap capabilities () const;
};

Firmware discover_firmware (const QString &root);
Firmware parse_capabilities (const QVariantMap &data);
