// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QDBusMessage>
#include <QObject>
#include <QVariant>

class QMenu;
class QWidget;

// Helles oder dunkles Design, auf Wunsch passend zum System.
// Qt meldet das Farbschema erst ab 6.5, deshalb kommt es vom Desktop-Portal. Das geht auch im AppImage ohne Plattform-Theme.
class Theme : public QObject {
  Q_OBJECT

 public:
  enum class Mode { Auto, Light, Dark };
  Q_ENUM(Mode)

  explicit Theme(QObject *parent = nullptr);

  Mode mode() const { return mode_; }
  bool dark() const;
  void SetMode(Mode mode);
  QMenu *CreateMenu(QWidget *parent);

 private Q_SLOTS:
  void SettingChanged(const QDBusMessage &message);

 private:
  void SetSystemScheme(QVariant value);
  void Apply();

  Mode mode_ = Mode::Auto;
  bool system_dark_ = false;
};
