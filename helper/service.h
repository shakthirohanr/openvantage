// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QDBusContext>
#include <QObject>
#include <QTimer>
#include <QVariantMap>
#include <functional>

using AuthorizationReply = std::function<void (bool)>;
using Authorize = std::function<void (const QString &sender, const QString &action,
                                      AuthorizationReply done)>;

class FirmwareService : public QObject, protected QDBusContext
{
  Q_OBJECT
  Q_CLASSINFO ("D-Bus Interface", "io.github.shakthirohanr.openvantage.Firmware1")

public:
  FirmwareService (const QString &root, Authorize authorize);

public slots:
  Q_SCRIPTABLE QVariantMap GetCapabilities ();
  Q_SCRIPTABLE QVariantMap EnterCustomMode ();
  Q_SCRIPTABLE QVariantMap SetFirmwareProfile (const QString &mode);
  Q_SCRIPTABLE QVariantMap SetCpuTemperatureLimit (int degrees);
  Q_SCRIPTABLE QVariantMap ReapplyCpuTemperatureLimit (int expected);

private:
  enum class Operation { SetMode, EnterCustom, SetLimit, ReapplyLimit };
  struct Request;
  QVariantMap change (Operation operation, const QString &mode, int degrees);
  void apply (const Request &request);
  void verify (const Request &request);
  void finish (const Request &request, const QDBusMessage &reply);
  const QString root;
  const Authorize authorize;
  bool pending = false;
  QTimer idle;
};
