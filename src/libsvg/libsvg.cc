/*
 * The MIT License
 *
 * Copyright (c) 2016-2026, Torsten Paul <torsten.paul@gmx.de>,
 *                          Marius Kintel <marius@kintel.net>
 *
 * Permission is hereby granted, free of charge, to any person obtaining a
 * copy of this software and associated documentation files (the "Software"),
 * to deal in the Software without restriction, including without limitation
 * the rights to use, copy, modify, merge, publish, distribute, sublicense,
 * and/or sell copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */
#include "libsvg/libsvg.h"

#include <libxml/xmlreader.h>

#include <Eigen/Core>
#include <Eigen/Geometry>
#include <boost/format.hpp>
#include <iostream>
#include <limits>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "libsvg/shape.h"
#include "libsvg/use.h"

namespace libsvg {

#define SVG_DEBUG 0

static bool in_defs = false;
static shapes_list_t stack;
static shapes_list_t *shape_list;

// Limit expansion of use elements by default, see MAX_USE_CLONED_SHAPES.
static size_t use_cloned_shape_count = 0;
// Set to lift the the use element limitation.
bool unlimited_use_cloned_shapes = false;

using shapes_defs_list_t = std::map<std::string, std::shared_ptr<shape>>;

// A <use> element that refers to an element that wasn't parsed yet, and whether it's
// inside <defs>.
struct pending_use_t {
  std::shared_ptr<shape> use_shape;
  bool in_defs;
};
using pending_uses_t = std::vector<pending_use_t>;

// Clones the element referenced by a <use> element and adds the clones to the given list.
static void expand_use(use *use_shape, shape *referenced, shapes_list_t *target_list)
{
  auto cloned_children = use_shape->set_clone_child(referenced);
  const size_t would_be_total = use_cloned_shape_count + cloned_children.size();
  const size_t limit =
    unlimited_use_cloned_shapes ? std::numeric_limits<size_t>::max() : MAX_USE_CLONED_SHAPES;
  if (would_be_total > limit) {
    throw SvgException((boost::format("<use> elements generated too many shapes (%1%, limit %2%); "
                                      "aborting the SVG import.") %
                        would_be_total % limit)
                         .str());
  }
  use_cloned_shape_count = would_be_total;
  // The clones have the <use> element as their ancestor, so they need to be
  // stored in the same list to not outlive it.
  target_list->insert(target_list->end(), cloned_children.begin(), cloned_children.end());
}

#if SVG_DEBUG
static std::string dump_stack()
{
  bool first = true;
  std::stringstream s;
  s << "[";
  for (const auto& shape : stack) {
    s << (first ? "" : "|") << shape->get_name();
    first = false;
  }
  return s.str() + "]";
}
#endif  // if SVG_DEBUG

attr_map_t read_attributes(xmlTextReaderPtr reader)
{
  attr_map_t attrs;
  int attr_count = xmlTextReaderAttributeCount(reader);
  for (int idx = 0; idx < attr_count; ++idx) {
    xmlTextReaderMoveToAttributeNo(reader, idx);
    const auto *name = reinterpret_cast<const char *>(xmlTextReaderConstName(reader));
    const auto *value = reinterpret_cast<const char *>(xmlTextReaderConstValue(reader));
    if (name) attrs[name] = value ? value : "";
  }
  return attrs;
}

void processNode(xmlTextReaderPtr reader, shapes_defs_list_t *defs_lookup_list,
                 shapes_list_t *temp_defs_storage, pending_uses_t *pending_uses, void *context)
{
  const char *name = reinterpret_cast<const char *>(xmlTextReaderConstName(reader));
  if (name == nullptr) name = "--";

  bool isEmpty;
  const xmlChar *value = xmlTextReaderConstValue(reader);
  int node_type = xmlTextReaderNodeType(reader);
  switch (node_type) {
  case XML_READER_TYPE_ELEMENT: isEmpty = xmlTextReaderIsEmptyElement(reader); {
#if SVG_DEBUG
      printf("XML_READER_TYPE_ELEMENT (%s %s): %d %d %s\n", dump_stack().c_str(), name,
             xmlTextReaderDepth(reader), xmlTextReaderNodeType(reader), value);
#endif

      if (std::string("defs") == name) {
        in_defs = true;
      }

      auto s = std::shared_ptr<shape>(shape::create_from_name(name));
      if (s) {
        attr_map_t attrs = read_attributes(reader);
        if (!stack.empty()) {
          stack.back()->add_child(s.get());
        }
        s->set_attrs(attrs, context);
        if (s->is_container()) {
          stack.push_back(s);
        }

        // handle the "use" tag
        if (use::name == s->get_name()) {
          use *currentuse = dynamic_cast<use *>(s.get());
          auto id = currentuse->get_href_id();
          if (!id.empty()) {
            const auto it = defs_lookup_list->find(id);
            if (it != defs_lookup_list->end()) {
              expand_use(currentuse, it->second.get(), in_defs ? temp_defs_storage : shape_list);
            } else {
              // Might refer to an element further down in the file
              pending_uses->push_back({s, in_defs});
            }
          }
        }

        // Any element with an id can be referenced by <use>, not only the ones in <defs>
        if (!s->get_id_or_default().empty()) {
          defs_lookup_list->insert(std::make_pair(s->get_id(), s));
        }
        if (!in_defs) {
          shape_list->push_back(s);
        } else {
          temp_defs_storage->push_back(s);
        }
      }
    }
    if (!isEmpty) {
      break;
    }
  /* fall through */
  case XML_READER_TYPE_END_ELEMENT: {
    if (std::string("defs") == name) {
      in_defs = false;
    }

    if (std::string("g") == name || std::string("svg") == name || std::string("tspan") == name ||
        std::string("text") == name) {
      stack.pop_back();
    }
#if SVG_DEBUG
    printf("XML_READER_TYPE_END_ELEMENT (%s %s): %d %d %s\n", dump_stack().c_str(), name,
           xmlTextReaderDepth(reader), xmlTextReaderNodeType(reader), value);
#endif
  } break;
  case XML_READER_TYPE_TEXT: {
    attr_map_t attrs;
    attrs["text"] = value ? reinterpret_cast<const char *>(value) : "";
    auto s = std::shared_ptr<shape>(shape::create_from_name("data"));
    if (!stack.empty()) {
      stack.back()->add_child(s.get());
    }
    s->set_attrs(attrs, context);
    if (!in_defs) {
      shape_list->push_back(s);
    } else {
      temp_defs_storage->push_back(s);
    }
  } break;
  }
}

// Never load any external entity or DTD.
static xmlParserInput *fail_external_entity_loader(const char *URL, const char *publicId,
                                                   xmlParserCtxt *context)
{
  (void)URL;
  (void)publicId;
  (void)context;
  return nullptr;
}

// Temporarily installs fail_external_entity_loader() as libxml2's external
// entity loader and restores the previous loader afterwards.  The loader is
// process-global, so it must not leak beyond a single SVG import.
class external_entity_loader_guard
{
public:
  explicit external_entity_loader_guard() : previous_loader_(xmlGetExternalEntityLoader())
  {
    xmlSetExternalEntityLoader(fail_external_entity_loader);
  }

  ~external_entity_loader_guard() { xmlSetExternalEntityLoader(previous_loader_); }

private:
  xmlExternalEntityLoader previous_loader_;
};

int streamFile(const char *filename, void *context)
{
  // The temp storage is needed for items in a def that don't have an id, but have a parent with an id
  shapes_list_t temp_defs_storage;
  shapes_defs_list_t defs_lookup_list;
  pending_uses_t pending_uses;

  in_defs = false;
  // Also freed when processNode() throws.
  const std::unique_ptr<xmlTextReader, decltype(&xmlFreeTextReader)> reader_ptr(
    xmlNewTextReaderFilename(filename), &xmlFreeTextReader);
  xmlTextReaderPtr reader = reader_ptr.get();
  if (reader != nullptr) {
    // Disable expansion of XML entities and external loading.
    xmlTextReaderSetParserProp(reader, XML_PARSER_SUBST_ENTITIES, 0);
    xmlTextReaderSetParserProp(reader, XML_PARSER_LOADDTD, 0);
    external_entity_loader_guard external_loader_guard;

    int ret = xmlTextReaderRead(reader);
    while (ret == 1) {
      processNode(reader, &defs_lookup_list, &temp_defs_storage, &pending_uses, context);
      ret = xmlTextReaderRead(reader);
    }
    if (ret != 0) {
      throw SvgException((boost::format("Error parsing file '%1%'") % filename).str());
    }
  } else {
    throw SvgException((boost::format("Can't open file '%1%'") % filename).str());
  }

  // Resolve <use> elements that refer to elements defined after them. Go backwards, so
  // that a <use> referring to a later <use> (or a group containing one) is resolved
  // after that one, and clones its result.
  for (auto it_pending = pending_uses.rbegin(); it_pending != pending_uses.rend(); ++it_pending) {
    const auto& pending = *it_pending;
    auto *pending_use = dynamic_cast<use *>(pending.use_shape.get());
    const auto it = defs_lookup_list.find(pending_use->get_href_id());
    if (it != defs_lookup_list.end()) {
      expand_use(pending_use, it->second.get(), pending.in_defs ? &temp_defs_storage : shape_list);
    }
  }

  for (const auto& shape : (*shape_list)) {
    shape->apply_transform();
  }

  return 0;
}

void dump(int idx, shape *s)
{
  for (int a = 0; a < idx; ++a) {
    std::cout << "  ";
  }
  std::cout << "=> " << s->dump() << std::endl;
  for (const auto& c : s->get_children()) {
    dump(idx + 1, c);
  }
}

shapes_list_t *libsvg_read_file(const char *filename, void *context)
{
  shape_list = new shapes_list_t();
  use_cloned_shape_count = 0;
  try {
    streamFile(filename, context);
  } catch (...) {
    delete shape_list;
    shape_list = nullptr;
    stack.clear();
    in_defs = false;
    use_cloned_shape_count = 0;
    throw;
  }

  // #ifdef DEBUG
  //	if (!shape_list->empty()) {
  //		dump(0, shape_list->front().get());
  //	}
  // #endif

  return shape_list;
}

void libsvg_free(shapes_list_t *shapes)
{
  delete shapes;
}

}  // namespace libsvg
