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

#ifdef __linux__
#include <unistd.h>
#endif
#endif

namespace SpaceMouseSetup {

#ifdef ENABLE_HIDAPI
namespace {

// On Linux, hidapi's hidraw backend lists devices from sysfs, but the /dev/hidraw* node
// itself is root-only unless a udev rule grants access.
bool lacksDeviceAccess(const std::string& path)
{
#ifdef __linux__
  return path.rfind("/dev/", 0) == 0 && access(path.c_str(), R_OK | W_OK) != 0;
#else
  (void)path;
  return false;
#endif
}

// Shell commands that install a udev rule giving the logged-in user access to the device.
QString udevRuleCommands(int vendorId, int productId)
{
  const QString rule =
    QStringLiteral(R"(KERNEL=="hidraw*", ATTRS{idVendor}=="%1", ATTRS{idProduct}=="%2", TAG+="uaccess")")
      .arg(vendorId, 4, 16, QChar('0'))
      .arg(productId, 4, 16, QChar('0'));
  return QStringLiteral(
           "echo '%1' | sudo tee /etc/udev/rules.d/70-openscad-3dmouse.rules\n"
           "sudo udevadm control --reload-rules\n"
           "sudo udevadm trigger")
    .arg(rule);
}

}  // namespace
#endif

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

  const HidApiInputDriver::DetectedDevice device = HidApiInputDriver::findSupportedDevice();
  if (device.name.empty()) {
    return;
  }
  const QString deviceName = QString::fromStdString(device.name);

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
  const bool needsUdevRule = !opened && lacksDeviceAccess(device.path);

  QString info;
  if (opened) {
    info = QString::fromUtf8(_("OpenSCAD is now using your %1.")).arg(deviceName);
  } else if (needsUdevRule) {
    info = QString::fromUtf8(_("The %1 driver is enabled, but OpenSCAD is not allowed to open %2. "
                               "On Linux, only root can read this device until a udev rule "
                               "grants access. Run the commands under \"Show Details\" in a "
                               "terminal; OpenSCAD then picks up the device within about ten "
                               "seconds, with no restart."))
             .arg(deviceName, QString::fromStdString(device.path));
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

  QMessageBox done(parent);
  done.setIcon(needsUdevRule ? QMessageBox::Warning : QMessageBox::Information);
  done.setWindowTitle(needsUdevRule ? QString::fromUtf8(_("3D Mouse Needs Permission"))
                                    : QString::fromUtf8(_("3D Mouse Ready")));
  done.setText(info);
  if (needsUdevRule) {
    done.setDetailedText(udevRuleCommands(device.vendor_id, device.product_id));
  }
  done.exec();
#else
  (void)parent;
#endif
}

}  // namespace SpaceMouseSetup
