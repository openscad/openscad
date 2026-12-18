#pragma once

#include <cmath>
#include <cstddef>
#include <deque>
#include <memory>
#include <ostream>
#include <string>
#include <utility>
#include <vector>

#include "core/AST.h"
#include "core/BaseVisitable.h"
#include "core/DragResult.h"
#include "core/ModuleInstantiation.h"
#include "geometry/linalg.h"
#include "geometry/Geometry.h"

extern int progress_report_count;
extern void (*progress_report_f)(const std::shared_ptr<const AbstractNode>&, void *, int);
extern void *progress_report_vp;

void progress_report_prep(const std::shared_ptr<AbstractNode>& root,
                          void (*f)(const std::shared_ptr<const AbstractNode>& node, void *vp, int mark),
                          void *vp);
void progress_report_fin();
/*!

   The node tree is the result of evaluation of a module instantiation
   tree.  Both the module tree and the node tree are regenerated from
   scratch for each compile.

 */
class AbstractNode : public BaseVisitable, public std::enable_shared_from_this<AbstractNode>
{
  // FIXME: the idx_counter/idx is mostly (only?) for debugging.
  // We can hash on pointer value or smth. else.
  //  -> remove and
  // use smth. else to display node identifier in CSG tree output?
  static size_t idx_counter;  // Node instantiation index
public:
  VISITABLE();
  AbstractNode(std::shared_ptr<const ModuleInstantiation> mi);
  virtual std::string toString() const;
  /*! Extra text for the geometry cache key only (not shown in dumps or CSG output).
      Use it for state that changes the geometry but has no place in toString(). */
  virtual std::string cacheKeySuffix() const { return {}; }
  /*! The 'OpenSCAD name' of this node, defaults to classname, but can be
      overloaded to provide specialization for e.g. CSG nodes, primitive nodes etc.
      Used for human-readable output. */
  virtual std::string name() const = 0;

  /*| When a more specific name for user interaction shall be used, such as module names,
      the verbose name shall be overloaded. */
  virtual std::string verbose_name() const { return this->name(); }

  const std::vector<std::shared_ptr<AbstractNode>>& getChildren() const { return this->children; }
  int index() const { return this->idx; }

  static void resetIndexCounter() { idx_counter = 1; }

  // FIXME: Make protected
  std::vector<std::shared_ptr<AbstractNode>> children;
  std::shared_ptr<const ModuleInstantiation> modinst;

  // progress_mark is a running number used for progress indication
  // FIXME: Make all progress handling external, put it in the traverser class?
  int progress_mark{0};
  void progress_prepare();
  void progress_report() const;

  int idx;  // Node index (unique per tree)

  std::shared_ptr<const AbstractNode> getNodeByID(
    int idx, std::deque<std::shared_ptr<const AbstractNode>>& path) const;

  // returns the precise source code location associated with the node
  void getCodeLocation(int currentLevel, int includeLevel, int *firstLine, int *firstColumn,
                       int *lastLine, int *lastColumn, int nestedModuleDepth) const;

  void findNodesWithSameMod(const std::shared_ptr<const AbstractNode>& node_mod,
                            std::vector<std::shared_ptr<const AbstractNode>>& nodes) const;

  std::shared_ptr<AbstractNode> clone(void);
  void dump_counts(int indent, int use_cnt);
  /// Line of the python script statement which created this node (0 = unknown).
  /// Lets the drag code patch exactly this call, not the first look-alike.
  int py_line = 0;
#ifdef ENABLE_PYTHON
  std::string py_name;
  void setPyName(const std::string& name);
  std::string getPyName(void);
#endif
  /*! Called once at the start of every interactive drag gesture, before the
      first dragPoint(). Nodes snapshot their pre-drag state here so that a
      second drag on the same (not re-evaluated) tree compares against the
      current values instead of the values of the very first drag.
      The default implementation just forwards to all children. */
  virtual void dragBegin()
  {
    for (auto& child : children) child->dragBegin();
  }

  /*! Default: pass the drag through to all children, so that draggable
      primitives inside wrapper nodes (color(), render(), ...) still react.
      Nodes which change coordinates (transforms) or own parameters override this. */
  virtual std::shared_ptr<const Geometry> dragPoint(const Vector3d& pt, const Vector3d& newpt,
                                                    const Vector3d& dir, DragResult& result)
  {
    return dragPointChildren(pt, newpt, dir, result);
  }

  /*! Forward a drag to all children and return their vertices collected in one
      PolySet (only vertices are needed by the callers for hit testing). */
  std::shared_ptr<const Geometry> dragPointChildren(const Vector3d& pt, const Vector3d& newpt,
                                                    const Vector3d& dir, DragResult& result);
};

/*! Snap a dragged length/angle to a grid, so the live view and the value
    written back into the source agree and no 12.300000000000001 appears. */
inline double dragSnap(double value, double step)
{
  if (step <= 0) return value;
  return std::round(value / step) * step;
}

class AbstractIntersectionNode : public AbstractNode
{
public:
  VISITABLE();
  AbstractIntersectionNode(std::shared_ptr<const ModuleInstantiation> mi) : AbstractNode(std::move(mi))
  {
  }
  std::string toString() const override;
  std::string name() const override;
};

class AbstractPolyNode : public AbstractNode
{
public:
  VISITABLE();
  AbstractPolyNode(std::shared_ptr<const ModuleInstantiation> mi) : AbstractNode(std::move(mi)) {}

  enum class render_mode_e { RENDER_CGAL, RENDER_OPENCSG };
};

/*!
   Used for organizing objects into lists which should not be grouped but merely
   unpacked by the parent node.
 */
class ListNode : public AbstractNode
{
public:
  VISITABLE();
  ListNode(std::shared_ptr<const ModuleInstantiation> mi) : AbstractNode(std::move(mi)) {}
  std::string name() const override;
};

/*!
   Logically groups objects together. Used as a way of passing
   objects around without having to perform unions on them.
 */
class GroupNode : public AbstractNode
{
public:
  VISITABLE();
  GroupNode(std::shared_ptr<const ModuleInstantiation> mi, std::string name = "")
    : AbstractNode(std::move(mi)), _name(std::move(name))
  {
  }
  std::string name() const override;
  std::string verbose_name() const override;

  void setImpliedUnion(bool val) { _impliedUnion = val; };
  bool getImpliedUnion() { return _impliedUnion; }

private:
  const std::string _name;
  // To maintain back-compat, GroupNode might perform an implied UNION of its children.
  bool _impliedUnion{true};
};

/*!
   Only instantiated once, for the top-level file.
 */
class RootNode : public GroupNode
{
public:
  VISITABLE();
  RootNode() : GroupNode(std::make_shared<ModuleInstantiation>("group")) {}
  std::string name() const override;
};

class LeafNode : public AbstractPolyNode
{
public:
  VISITABLE();
  LeafNode(std::shared_ptr<const ModuleInstantiation> mi) : AbstractPolyNode(std::move(mi)) {}
  virtual std::unique_ptr<const class Geometry> createGeometry() const = 0;
};

std::ostream& operator<<(std::ostream& stream, const AbstractNode& node);
std::shared_ptr<AbstractNode> find_root_tag(const std::shared_ptr<AbstractNode>& node,
                                            const Location **nextLocation = nullptr);
