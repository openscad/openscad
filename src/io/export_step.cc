/*
 *  OpenSCAD (www.openscad.org)
 *  Copyright (C) 2021      Konstantin Podsvirov <konstantin@podsvirov.pro>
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

#include "export.h"
#include "StepKernel.h"
#include "src/geometry/PolySet.h"
#include "src/geometry/cgal/cgalutils.h"
#include "src/geometry/PolySetUtils.h"
#include <unordered_map>
#include "src/utils/boost-utils.h"
#include <src/utils/hash.h>
#include <src/geometry/PolySetUtils.h>
#include <src/geometry/GeometryEvaluator.h>
#ifdef ENABLE_OCCT
#include "geometry/brep/BRepGeometry.h"
#endif

void export_step(const std::shared_ptr<const Geometry>& geom, std::ostream& output,
                 const ExportInfo& exportInfo)
{
#ifdef ENABLE_OCCT
  // Exact path: if the model consists only of B-Rep geometry, write analytic surfaces.
  if (BRepUtils::exportStepExact(geom, output, exportInfo)) return;
#endif
  auto ps = PolySetUtils::getGeometryAsPolySet(geom);
  if (ps == nullptr) return;

  //	printf("export curves: %zu\n",ps->curves.size());
  //	printf("export surfaces: %zu\n",ps->surfaces.size());
  std::vector<int> faceParents;
  std::vector<Vector4d> normals, newNormals;

  std::vector<IndexedFace> indicesNew;
  normals = calcTriangleNormals(ps->vertices, ps->indices);
  indicesNew = mergeTriangles(ps->indices, normals, newNormals, faceParents, ps->vertices);

  StepKernel sk;

  sk.build_tri_body(exportInfo.title.c_str(), ps->vertices, indicesNew, faceParents, 1e-5);

  std::string hint;
#ifdef ENABLE_OCCT
  if (!BRepUtils::enabled()) hint = " (enable the experimental feature \"occt\" for exact geometry)";
#endif
  LOG("STEP export: segmented (PolySet): %1$d face%2$s%3$s", indicesNew.size(),
      indicesNew.size() == 1 ? "" : "s", hint);
  std::time_t tt = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
  struct std::tm *ptm = std::localtime(&tt);
  std::stringstream iso_time;
  iso_time << std::put_time(ptm, "%FT%T");

  std::string author = "slugdev";
  std::string org = "org";
  // header info
  output << "ISO-10303-21;\n";
  output << "HEADER;\n";
  output << "FILE_DESCRIPTION(('PythonSCAD Model'),'2;1');\n";
  output << "FILE_NAME('" << exportInfo.sourceFilePath << "','" << iso_time.str() << "',('" << author
         << "'),('" << org << "'),' ','pythonscad',' ');\n";
  // AP214: matches the PRODUCT_CONTEXT / PRODUCT_DEFINITION_CONTEXT entities written by StepKernel
  output << "FILE_SCHEMA(('AUTOMOTIVE_DESIGN { 1 0 10303 214 1 1 1 1 }'));\n";
  output << "ENDSEC; \n";

  // data section
  output << "DATA;\n";

  for (auto e : sk.entities) e->serialize(output);
  // create the base csys
  output << "ENDSEC;\n";
  output << "END-ISO-10303-21;\n";
}
