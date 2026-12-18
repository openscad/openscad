#ifdef ENABLE_OCCT

#include "geometry/nurbs/NurbsBRep.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include <BRepAdaptor_Surface.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepBuilderAPI_MakeSolid.hxx>
#include <BRepBuilderAPI_Sewing.hxx>
#include <BRepCheck_Analyzer.hxx>
#include <BRepGProp.hxx>
#include <BRep_Builder.hxx>
#include <BRep_Tool.hxx>
#include <GProp_GProps.hxx>
#include <BRepTools.hxx>
#include <Geom_BSplineSurface.hxx>
#include <Geom_Plane.hxx>
#include <GeomLib_IsPlanarSurface.hxx>
#include <ShapeUpgrade_UnifySameDomain.hxx>
#include <ShapeFix_Shell.hxx>
#include <Standard_Failure.hxx>
#include <TColStd_Array1OfInteger.hxx>
#include <TColStd_Array1OfReal.hxx>
#include <TColStd_Array2OfReal.hxx>
#include <TColgp_Array2OfPnt.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Compound.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Shell.hxx>
#include <TopoDS_Solid.hxx>

namespace nurbs {

namespace {

// Distinct knot values with their multiplicities
void splitKnots(const std::vector<double>& knots, std::vector<double>& values, std::vector<int>& mults)
{
  for (double k : knots) {
    if (!values.empty() && k == values.back()) mults.back()++;
    else {
      values.push_back(k);
      mults.push_back(1);
    }
  }
}

}  // namespace

TopoDS_Face brepFace(const NurbsPatch& p)
{
  try {
    const int n = static_cast<int>(p.ctrl.size());
    const int m = static_cast<int>(p.ctrl[0].size());
    TColgp_Array2OfPnt poles(1, n, 1, m);
    TColStd_Array2OfReal weights(1, n, 1, m);
    bool rational = false;
    for (int i = 0; i < n; i++) {
      for (int j = 0; j < m; j++) {
        const Vector3d& c = p.ctrl[i][j];
        poles.SetValue(i + 1, j + 1, gp_Pnt(c[0], c[1], c[2]));
        weights.SetValue(i + 1, j + 1, p.weights[i][j]);
        rational = rational || p.weights[i][j] != p.weights[0][0];
      }
    }
    std::vector<double> ku, kv;
    std::vector<int> mu, mv;
    splitKnots(p.knots_u, ku, mu);
    splitKnots(p.knots_v, kv, mv);
    TColStd_Array1OfReal uknots(1, static_cast<int>(ku.size())), vknots(1, static_cast<int>(kv.size()));
    TColStd_Array1OfInteger umults(1, static_cast<int>(mu.size())),
      vmults(1, static_cast<int>(mv.size()));
    for (size_t k = 0; k < ku.size(); k++) {
      uknots.SetValue(static_cast<int>(k) + 1, ku[k]);
      umults.SetValue(static_cast<int>(k) + 1, mu[k]);
    }
    for (size_t k = 0; k < kv.size(); k++) {
      vknots.SetValue(static_cast<int>(k) + 1, kv[k]);
      vmults.SetValue(static_cast<int>(k) + 1, mv[k]);
    }
    Handle(Geom_BSplineSurface) surface =
      rational
        ? new Geom_BSplineSurface(poles, weights, uknots, vknots, umults, vmults, p.degree_u, p.degree_v)
        : new Geom_BSplineSurface(poles, uknots, vknots, umults, vmults, p.degree_u, p.degree_v);
    // A patch that closes on itself (torus, tube) becomes periodic, so the
    // face gets proper seam edges and can bound a solid on its own.
    try {
      if (surface->IsUClosed() && !surface->IsUPeriodic()) surface->SetUPeriodic();
      if (surface->IsVClosed() && !surface->IsVPeriodic()) surface->SetVPeriodic();
    } catch (const Standard_Failure&) {
      // keep the non periodic surface
    }
    BRepBuilderAPI_MakeFace face(surface, 1e-7);
    if (!face.IsDone()) return {};
    // Flat patches (e.g. the sides of a sharp box) become planar faces with the
    // same borders, so brepSew() can merge them into one plane per side.
    GeomLib_IsPlanarSurface planarity(surface, 1e-7);
    if (planarity.IsPlanar()) {
      BRepBuilderAPI_MakeFace planar(new Geom_Plane(planarity.Plan()),
                                     BRepTools::OuterWire(face.Face()));
      if (planar.IsDone()) {
        TopoDS_Face f = planar.Face();
        // keep the orientation of the patch
        BRepAdaptor_Surface a(face.Face()), b(f);
        gp_Pnt p0;
        gp_Vec du, dv, eu, ev;
        a.D1((a.FirstUParameter() + a.LastUParameter()) / 2,
             (a.FirstVParameter() + a.LastVParameter()) / 2, p0, du, dv);
        b.D1((b.FirstUParameter() + b.LastUParameter()) / 2,
             (b.FirstVParameter() + b.LastVParameter()) / 2, p0, eu, ev);
        if (du.Crossed(dv).Dot(eu.Crossed(ev)) < 0) f.Reverse();
        return f;
      }
    }
    return face.Face();
  } catch (const Standard_Failure&) {
    return {};
  }
}

double brepTolerance(const std::vector<NurbsPatch>& patches)
{
  double size = 1;
  for (const auto& p : patches) {
    for (const auto& row : p.ctrl) {
      for (const auto& c : row) size = std::max(size, c.cwiseAbs().maxCoeff());
    }
  }
  return 1e-6 * size;
}

TopoDS_Shape brepSew(const std::vector<TopoDS_Face>& faces, double tolerance)
{
  try {
    BRepBuilderAPI_Sewing sewing(tolerance);
    int added = 0;
    for (const auto& f : faces) {
      if (f.IsNull()) continue;
      sewing.Add(f);
      added++;
    }
    if (added == 0) return {};
    sewing.Perform();
    const TopoDS_Shape sewn = sewing.SewedShape();
    if (sewn.IsNull()) return {};

    // Closed shells become solids, the rest stays as it is (open surfaces).
    std::vector<TopoDS_Shape> parts;
    bool allSolid = true;
    for (TopExp_Explorer ex(sewn, TopAbs_SHELL); ex.More(); ex.Next()) {
      TopoDS_Shell shell = TopoDS::Shell(ex.Current());
      if (BRep_Tool::IsClosed(shell)) {
        ShapeFix_Shell fix(shell);
        fix.Perform();
        shell = fix.Shell();
        BRepBuilderAPI_MakeSolid solid(shell);
        if (solid.IsDone()) {
          TopoDS_Shape s = solid.Solid();
          GProp_GProps props;
          BRepGProp::VolumeProperties(s, props);
          if (props.Mass() < 0) s.Reverse();
          if (BRepCheck_Analyzer(s).IsValid()) {
            // merge neighbouring faces on the same plane (B-spline faces stay apart)
            ShapeUpgrade_UnifySameDomain unify(s, /*UnifyEdges*/ true, /*UnifyFaces*/ true,
                                               /*ConcatBSplines*/ false);
            unify.Build();
            const TopoDS_Shape merged = unify.Shape();
            parts.push_back(!merged.IsNull() && BRepCheck_Analyzer(merged).IsValid() ? merged : s);
            continue;
          }
        }
      }
      allSolid = false;
      parts.push_back(shell);
    }
    if (parts.empty()) {
      // Sewing returns a lone face as it is: wrap it into a shell, which is
      // closed if the face closes on itself (periodic in u and v).
      for (TopExp_Explorer ex(sewn, TopAbs_FACE); ex.More(); ex.Next()) {
        TopoDS_Shell shell;
        BRep_Builder builder;
        builder.MakeShell(shell);
        builder.Add(shell, ex.Current());
        shell.Closed(BRep_Tool::IsClosed(shell));
        if (shell.Closed()) {
          BRepBuilderAPI_MakeSolid solid(shell);
          if (solid.IsDone()) {
            TopoDS_Shape s = solid.Solid();
            GProp_GProps props;
            BRepGProp::VolumeProperties(s, props);
            if (props.Mass() < 0) s.Reverse();
            if (BRepCheck_Analyzer(s).IsValid()) {
              parts.push_back(s);
              continue;
            }
          }
        }
        allSolid = false;
        parts.push_back(ex.Current());
      }
    }
    (void)allSolid;
    if (parts.size() == 1) return parts.front();
    TopoDS_Compound compound;
    BRep_Builder builder;
    builder.MakeCompound(compound);
    for (const auto& s : parts) builder.Add(compound, s);
    return compound;
  } catch (const Standard_Failure&) {
    return {};
  }
}

}  // namespace nurbs

#endif  // ENABLE_OCCT
