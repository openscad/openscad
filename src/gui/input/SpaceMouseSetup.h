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
#pragma once

class QWidget;

namespace SpaceMouseSetup {

/**
 * First-run help for 3D mice (3Dconnexion SpaceMouse and similar).
 *
 * If a device supported by the HIDAPI input driver is connected, the driver is
 * still switched off, and the user has not answered before, ask whether to set
 * it up. On "Configure" the driver is enabled and started at once (no restart),
 * zoom is mapped to the cap's forward/back axis when the axis mapping is still
 * at its defaults, and a short note says where to customize. Does nothing in
 * builds without HIDAPI.
 */
void offerIfDetected(QWidget *parent);

}  // namespace SpaceMouseSetup
