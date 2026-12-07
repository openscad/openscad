/*
 *  OpenSCAD (www.openscad.org)
 *  Copyright (C) 2009-2014 Clifford Wolf <clifford@clifford.at> and
 *                          Marius Kintel <marius@kintel.net>
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  As a special exception, you have permission to link this program
 *  with the CGAL library and distribute executables, as long as you
 *  follow the requirements of the GNU GPL in regard to all of the
 *  software in the executable aside from CGAL.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program; if not, write to the Free Software
 *  Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 *
 */

#include "gui/input/SpaceMouseSetup.h"

#include <QWidget>

#ifdef ENABLE_HIDAPI
#include <QMessageBox>
#include <QPushButton>
#include <QString>
#include <string>

#include "core/Settings.h"
#include "gui/Preferences.h"
#include "gui/SettingsWriter.h"
#include "gui/input/AxisConfigWidget.h"
#include "gui/input/HidApiInputDriver.h"
#include "gui/input/InputDriverManager.h"
#include "gui/qtgettext.h"
#endif

namespace SpaceMouseSetup {

void offerIfDetected(QWidget *parent)
{
#ifdef ENABLE_HIDAPI
  using S = Settings::Settings;
  if (S::inputEnableDriverHIDAPI.value() || S::inputSpaceMouseSetupOffered.value()) {
    return;
  }
#ifdef ENABLE_SPNAV
  // The spacenavd daemon already handles the device.
  if (S::inputEnableDriverSPNAV.value()) {
    return;
  }
#endif

  const std::string device = HidApiInputDriver::findSupportedDevice();
  if (device.empty()) {
    return;
  }
  const QString deviceName = QString::fromStdString(device);

  QMessageBox ask(parent);
  ask.setIcon(QMessageBox::Question);
  ask.setWindowTitle(QString::fromUtf8(_("3D Mouse Detected")));
  ask.setText(QString::fromUtf8(_("A %1 is connected.")).arg(deviceName));
  ask.setInformativeText(
    QString::fromUtf8(_("Do you want OpenSCAD to use it to pan, rotate and zoom the 3D view?")));
  QPushButton *configure = ask.addButton(QString::fromUtf8(_("Configure")), QMessageBox::AcceptRole);
  QPushButton *notNow = ask.addButton(QString::fromUtf8(_("Not Now")), QMessageBox::RejectRole);
  ask.addButton(QString::fromUtf8(_("Don't Ask Again")), QMessageBox::DestructiveRole);
  ask.setDefaultButton(configure);
  ask.setEscapeButton(notNow);
  ask.exec();

  if (ask.clickedButton() == notNow) {
    return;  // ask again at the next start
  }
  S::inputSpaceMouseSetupOffered.setValue(true);
  if (ask.clickedButton() != configure) {
    S::visit(SettingsWriter());
    return;
  }

  // Writes all settings, including the "offered" flag set above.
  const bool mapped = GlobalPreferences::inst()->AxisConfig->applySpaceMouseDefaults();

  // Start the driver now, so no restart is needed.
  auto *driver = new HidApiInputDriver();
  InputDriverManager::instance()->registerDriver(driver);
  const bool opened = driver->open();

  QString info;
  if (opened) {
    info = QString::fromUtf8(_("OpenSCAD is now using your %1.")).arg(deviceName);
  } else {
    info = QString::fromUtf8(_("The %1 driver is enabled, but the device could not be opened yet. "
                               "OpenSCAD keeps trying in the background."))
             .arg(deviceName);
  }
  info += "\n\n";
  if (mapped) {
    info +=
      QString::fromUtf8(_("Push or pull the cap to zoom, tilt or twist it to rotate, and slide it "
                          "sideways or lift it to pan."));
  } else {
    info += QString::fromUtf8(_("Your existing axis settings were kept."));
  }
  info += "\n\n";
  info +=
    QString::fromUtf8(_("To change directions, speed or dead zones, use Preferences > Axes. "
                        "The cap's buttons can be assigned to actions in Preferences > Buttons."));

  QMessageBox::information(parent, QString::fromUtf8(_("3D Mouse Ready")), info);
#else
  (void)parent;
#endif
}

}  // namespace SpaceMouseSetup
