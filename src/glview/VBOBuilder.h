#pragma once

#include <array>
#include <functional>
#include <memory>
#include <cstddef>
#include <string_view>
#include <unordered_map>
#include <boost/functional/hash.hpp>
#include <utility>
#include <vector>

#include "geometry/PolySet.h"
#include "geometry/Polygon2d.h"
#include "glview/Renderer.h"
#include "glview/system-gl.h"
#include "utils/printutils.h"
#include "geometry/linalg.h"
#include "Feature.h"
#include "glview/VertexState.h"

enum ShaderAttribIndex { BARYCENTRIC_ATTRIB };

// Hash function for opengl vertex data.
template <typename T>
struct vertex_hash {
  std::size_t operator()(T const& vertex) const
  {
    // The whole vertex at once: combining byte by byte cost more than everything else in a build.
    return std::hash<std::string_view>{}(
      std::string_view(reinterpret_cast<const char *>(vertex.data()), vertex.size()));
  }
};

using ElementsMap = std::unordered_map<std::vector<GLbyte>, GLuint, vertex_hash<std::vector<GLbyte>>>;

//! The element index of an interleaved vertex, adding it as the next index if the map has not seen
//! it. Returns the index and whether it was added. Runs once for every vertex of every triangle
//! whenever a preview's buffers are built, so its cost is most of that build.
//! A template over the map only so a test can count the hashes it takes: one per vertex.
template <typename Map = ElementsMap>
inline std::pair<GLuint, bool> uniqueElementIndex(Map& map, const std::vector<GLbyte>& vertex)
{
  // One hash per vertex; the key is only copied when the vertex is new.
  const auto [entry, added] = map.try_emplace(vertex, static_cast<GLuint>(map.size()));
  return {entry->second, added};
}

// Interface class for basic attribute data that will be loaded into VBO
class IAttributeData
{
public:
  IAttributeData() = default;
  virtual ~IAttributeData() = default;

  // Return number of elements that make up one attribute
  [[nodiscard]] virtual size_t count() const = 0;
  // Return number of elements in vector
  [[nodiscard]] virtual size_t size() const = 0;
  // Return size in bytes of the element type
  [[nodiscard]] virtual size_t sizeofType() const = 0;
  // Return the total size in bytes of one attribute
  [[nodiscard]] virtual size_t sizeofAttribute() const = 0;
  // Return the total size in bytes of entire element vector
  [[nodiscard]] virtual size_t sizeInBytes() const = 0;
  // Return the OpenGL type of the element
  [[nodiscard]] virtual GLenum glType() const = 0;
  // Return pointer to the raw bytes of the element vector
  [[nodiscard]] virtual const GLbyte *toBytes() const = 0;
  // Clear the entire attribute
  virtual void clear() = 0;
  // Remove data from the end of the attribute
  virtual void remove(size_t count) = 0;

  // Add common types to element vector
  virtual void addData(GLbyte data) = 0;
  virtual void addData(GLshort data) = 0;
  virtual void addData(GLushort data) = 0;
  virtual void addData(GLint data) = 0;
  virtual void addData(GLuint data) = 0;
  virtual void addData(GLfloat data) = 0;
  virtual void addData(GLdouble data) = 0;
};

// Helper function to finish recursion in addAttributeValues call
void addAttributeValues(IAttributeData&);
// Template helper function to load multiple attribute values in one call
template <typename T, typename... Args>
void addAttributeValues(IAttributeData& attrib, T value, Args... values)
{
  attrib.addData(value);
  addAttributeValues(attrib, values...);
}

// Template helper function to load multiple copies of the same multiple attribute values in one call.
// Used to add the same normal and colors to multiple triangle points.
template <typename T, typename... Args>
void addAttributeValues(size_t copies, IAttributeData& attrib, T value, Args... values)
{
  if (copies > 0) {
    addAttributeValues(attrib, value, values...);
    addAttributeValues(copies - 1, attrib, value, values...);
  }
}

// Template class for implementing IAttributeData interface abstract class
template <typename T, size_t C, GLenum E>
class AttributeData : public IAttributeData
{
public:
  AttributeData() : data_() {}

  [[nodiscard]] inline size_t count() const override { return C; }
  [[nodiscard]] inline size_t size() const override { return data_.size(); }
  [[nodiscard]] inline size_t sizeofType() const override { return sizeof(T); }
  [[nodiscard]] inline size_t sizeofAttribute() const override { return sizeof(T) * C; }
  [[nodiscard]] inline size_t sizeInBytes() const override { return data_.size() * sizeof(T); }
  [[nodiscard]] inline GLenum glType() const override { return E; }
  void clear() override { data_.clear(); }
  void remove(size_t count) override { data_.erase(data_.end() - (count * C), data_.end()); }
  [[nodiscard]] inline const GLbyte *toBytes() const override { return (GLbyte *)(data_.data()); }

  inline void addData(GLbyte value) override { add_data((T)value); }
  inline void addData(GLshort value) override { add_data((T)value); }
  inline void addData(GLushort value) override { add_data((T)value); }
  inline void addData(GLint value) override { add_data((T)value); }
  inline void addData(GLuint value) override { add_data((T)value); }
  inline void addData(GLfloat value) override { add_data((T)value); }
  inline void addData(GLdouble value) override { add_data((T)value); }

  // Return the template type element vector
  [[nodiscard]] inline std::shared_ptr<std::vector<T>> getData() const
  {
    return std::shared_ptr<std::vector<T>>(data_);
  }

private:
  // Internal method to add data of template type to element vector
  void add_data(T value) { data_.emplace_back(value); }

  std::vector<T> data_;
};

// Storage and access class for multiple AttributeData that make up one vertex.
class VertexData
{
public:
  VertexData() : position_data_(nullptr), normal_data_(nullptr), color_data_(nullptr) {}
  virtual ~VertexData() = default;

  // Add generic attribute data to vertex vector
  void addAttributeData(std::shared_ptr<IAttributeData> data)
  {
    stride_ += data->sizeofAttribute();
    attributes_.emplace_back(data);
  }

  // Add position attribute data to vertex vector
  void addPositionData(std::shared_ptr<IAttributeData> data)
  {
    position_index_ = attributes_.size();
    stride_ += data->sizeofAttribute();
    position_data_ = attributes_.emplace_back(std::move(data));
  }
  // Add normal attribute data to vertex vector
  void addNormalData(std::shared_ptr<IAttributeData> data)
  {
    normal_index_ = attributes_.size();
    stride_ += data->sizeofAttribute();
    normal_data_ = attributes_.emplace_back(std::move(data));
  }
  // Add color attribute data to vertex vector
  void addColorData(std::shared_ptr<IAttributeData> data)
  {
    color_index_ = attributes_.size();
    stride_ += data->sizeofAttribute();
    color_data_ = attributes_.emplace_back(std::move(data));
  }

  void clear()
  {
    for (auto& a : attributes_) a->clear();
  }
  // Remove the last n interleaved vertices
  void remove(size_t count = 1);

  // Return reference to internal IAttributeData vector
  [[nodiscard]] inline const std::vector<std::shared_ptr<IAttributeData>>& attributes() const
  {
    return attributes_;
  }
  // Return reference to the last added IAttributeData. This is typically where elements data is stored.
  [[nodiscard]] inline const std::shared_ptr<IAttributeData> attributeData() const
  {
    if (attributes_.size()) return attributes_.back();
    else return nullptr;
  }
  // Return reference to position attribute data
  [[nodiscard]] inline const std::shared_ptr<IAttributeData>& positionData() const
  {
    return position_data_;
  }
  // Return reference to normal attribute data
  [[nodiscard]] inline const std::shared_ptr<IAttributeData>& normalData() const { return normal_data_; }
  // Return reference to color data
  [[nodiscard]] inline const std::shared_ptr<IAttributeData>& colorData() const { return color_data_; }
  // Check if VertexData has position data
  [[nodiscard]] inline bool hasPositionData() const { return (position_data_ != nullptr); }
  // Return position attribute data vector index
  [[nodiscard]] inline size_t positionIndex() const { return position_index_; }
  // Check if VertexData has normal data
  [[nodiscard]] inline bool hasNormalData() const { return (normal_data_ != nullptr); }
  // Return normal attribute data vector index
  [[nodiscard]] inline size_t normalIndex() const { return normal_index_; }
  // Check if VertexData has color data
  [[nodiscard]] inline bool hasColorData() const { return (color_data_ != nullptr); }
  // Return color attribute data vector index
  [[nodiscard]] inline size_t colorIndex() const { return color_index_; }
  // Return stride of VertexData
  [[nodiscard]] inline size_t stride() const { return stride_; }

  // Calculate the offset of interleaved attribute data based on VertexData index
  [[nodiscard]] size_t interleavedOffset(size_t index) const
  {
    if (index && attributes_.size()) {
      --index;
      return (attributes_[index]->sizeofAttribute() + interleavedOffset(index));
    }
    return 0;
  }
  // Calculate the total size of the buffer in bytes
  [[nodiscard]] size_t sizeInBytes() const
  {
    size_t size = 0;
    for (const auto& data : attributes_) size += data->sizeInBytes();
    return size;
  }
  // Calculate the total number of items in buffer
  [[nodiscard]] inline size_t size() const
  {
    if (stride_) {
      return sizeInBytes() / stride();
    } else {
      size_t size = 0;
      for (const auto& data : attributes_) size += data->size();
      return size;
    }
  }
  [[nodiscard]] inline bool empty() const { return attributes_.empty(); }

  void allocateBuffers(size_t num_vertices);

  // Get the last interleaved vertex
  void getLastVertex(std::vector<GLbyte>& interleaved_buffer) const;
  // Create an interleaved buffer in the provided vbo.
  // If the vbo does not exist it will be created and returned.
  // void createInterleavedVBO(GLuint& vbo) const;

private:
  std::vector<std::shared_ptr<IAttributeData>> attributes_;
  size_t position_index_{0};
  std::shared_ptr<IAttributeData> position_data_;
  size_t normal_index_{0};
  std::shared_ptr<IAttributeData> normal_data_;
  size_t color_index_{0};
  std::shared_ptr<IAttributeData> color_data_;
  size_t stride_{0};
};

// Combine vertex data with vertex states. Creates VBOs.
class VBOBuilder
{
public:
  VBOBuilder(std::unique_ptr<VertexStateFactory> factory, VertexStateContainer& vertex_state_container)
    : factory_(std::move(factory)), vertex_state_container_(vertex_state_container)
  {
  }

  virtual ~VBOBuilder()
  {
    if (Feature::ExperimentalVxORenderersIndexing.is_enabled()) {
      GL_TRACE0("glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0)");
      GL_CHECKD(glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0));
    }
    GL_TRACE0("glBindBuffer(GL_ARRAY_BUFFER, 0)");
    GL_CHECKD(glBindBuffer(GL_ARRAY_BUFFER, 0));
  };

  // Add common surface data vertex layout PNC
  void addSurfaceData();
  // Add common edge data vertex layout PC
  void addEdgeData();
  // Add elements data to VertexArray
  void addElementsData(std::shared_ptr<IAttributeData> data)
  {
    elements_.addAttributeData(std::move(data));
  }

  // Clear all data from the VertexArray
  void clear()
  {
    for (auto& v : vertices_) v->clear();
  }

  // Create a single vertex in the VertexArray
  // The method parameters provide a common interface to pass all data
  // necessary to create a complete vertex
  void createVertex(const std::array<Vector3d, 3>& points, const std::array<Vector3d, 3>& normals,
                    const Color4f& color, size_t active_point_index = 0, size_t primitive_index = 0,
                    size_t shape_size = 0, bool outlines = false, bool mirror = false);

  // Return reference to the VertexStates
  inline std::vector<std::shared_ptr<VertexState>>& states() { return vertex_state_container_.states(); }
  // Return reference to VertexData at current internal write index
  inline std::shared_ptr<VertexData> data() { return vertices_[write_index_]; }
  // Return reference to elements
  inline VertexData& elements() { return elements_; }
  // Return reference to elements data if it exists
  inline std::shared_ptr<IAttributeData> elementsData() { return elements_.attributeData(); }
  // Return the number of VertexData in the array
  inline size_t size() const { return vertices_.size(); }
  // Calculate the total size of the buffer in bytes
  inline size_t sizeInBytes() const
  {
    size_t size = 0;
    for (const auto& data : vertices_) size += data->sizeInBytes();
    return size;
  }
  // Return the current internal write index
  inline size_t writeIndex() const { return write_index_; }
  // Set the internal write index to the surface index
  inline void writeSurface() { write_index_ = surface_index_; }
  // Set the internal write index to the edge index
  inline void writeEdge() { write_index_ = edge_index_; }
  // Return the total stride for all buffers
  inline size_t stride() const
  {
    size_t stride = 0;
    for (const auto& v : vertices_) {
      stride += v->stride();
    }
    return stride;
  }

  // Calculate and return the offset in bytes of a given index
  size_t indexOffset(size_t index) const
  {
    if (index) {
      --index;
      return vertices_[index]->sizeInBytes() + indexOffset(index);
    }
    return 0;
  }

  // Use VertexStateFactory to create a new VertexState object
  std::shared_ptr<VertexState> createVertexState(GLenum draw_mode, size_t draw_size, GLenum draw_type,
                                                 size_t draw_offset, size_t element_offset) const
  {
    return factory_->createVertexState(draw_mode, draw_size, draw_type, draw_offset, element_offset,
                                       vertex_state_container_.verticesVBO(),
                                       vertex_state_container_.elementsVBO());
  }

  void allocateBuffers(size_t num_vertices);

  // Create an interleaved VBO from the VertexData in the array.
  void createInterleavedVBOs();

  // Method adds begin/end states that enable and point to the VertexData in the array
  void addAttributePointers(size_t start_offset = 0);

  inline GLuint verticesVBO() const { return vertex_state_container_.verticesVBO(); }
  inline size_t verticesOffset() const { return vertices_offset_; }

  // Return whether this Vertex Array uses elements (indexed rendering)
  inline bool useElements() const { return vertex_state_container_.elementsVBO() != 0; }
  inline GLuint elementsVBO() const { return vertex_state_container_.elementsVBO(); }
  inline size_t elementsOffset() const { return elements_offset_; }
  inline void setElementsOffset(size_t offset) { elements_offset_ = offset; }

  // Return the internal unique vertex/element map
  inline ElementsMap& elementsMap() { return elements_map_; }

  size_t shader_attributes_index_{0};
  void addShaderData();

  enum class AlphaFilter {
    ALL,
    OPAQUE_ONLY,
    TRANSPARENT_ONLY,
  };

  void add_barycentric_attribute(size_t active_point_index, size_t primitive_index, size_t shape_size,
                                 bool outlines);
  void create_triangle(const Color4f& color, const Vector3d& p0, const Vector3d& p1, const Vector3d& p2,
                       size_t primitive_index, size_t shape_size, bool outlines, bool enable_barycentric,
                       bool mirror);
  void create_surface(const PolySet& ps, const Transform3d& m, const Color4f& default_color,
                      bool enable_barycentric, bool force_default_color = false,
                      AlphaFilter alpha_filter = AlphaFilter::ALL);
  void create_edges(const Polygon2d& polygon, const Transform3d& m, const Color4f& color);
  void create_polygons(const PolySet& ps, const Transform3d& m, const Color4f& color);

private:
  inline void setElementsSize(size_t elements_size) { elements_size_ = elements_size; }

  std::unique_ptr<VertexStateFactory> factory_;
  VertexStateContainer& vertex_state_container_;
  size_t write_index_{0};
  size_t surface_index_{0};
  size_t edge_index_{0};
  std::vector<std::shared_ptr<VertexData>> vertices_;
  std::vector<GLbyte> interleaved_buffer_;

  // Vertex VBO
  size_t vertices_offset_{0};

  // Element VBO
  // Allocated size of vertex VBO
  size_t elements_size_{0};
  size_t elements_offset_{0};

  VertexData elements_;
  ElementsMap elements_map_;
};
