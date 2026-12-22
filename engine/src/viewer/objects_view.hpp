#pragma once
// Draws a level's placed objects (buildings, trees, lamps, banners...) with their real meshes and
// textures: Object_Data placement + Object_Classes mesh parts + .hx meshes + material lists.
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "core/vfs.hpp"
#include "level/level.hpp"
#include "model/objects.hpp"
#include "render/gl.hpp"
#include "render/math.hpp"
#include "render/shader.hpp"

namespace supreme::viewer {

class ObjectsView {
 public:
  ObjectsView(const GameFs& fs, const level::Level& level);
  ~ObjectsView();
  ObjectsView(const ObjectsView&) = delete;
  ObjectsView& operator=(const ObjectsView&) = delete;

  struct Lighting {
    render::Vec3 ambient, sun, sunDir, eye;
    float exposure = 1;
  };
  void draw(const render::Mat4& viewProj, const Lighting& light) const;

  int typesLoaded() const { return typesLoaded_; }
  int typesMissing() const { return typesMissing_; }
  int typesEditorOnly() const { return typesEditorOnly_; }
  int instances() const { return instances_; }
  // Types with placed objects that could not be drawn (no mesh, or files missing).
  const std::vector<std::string>& missingTypes() const { return missingTypes_; }
  // Fences drawn (Object_Data `Fence` segments without safety_spline) and their pieces.
  int fences() const { return fences_; }
  int fencePieces() const { return fencePieces_; }

 private:
  struct Group {
    gl::GLuint texture = 0;
    gl::GLsizei first = 0, count = 0;  // index range in the type's IBO
    bool transparent = false, additive = false, alphaTest = false, twoSided = false;
  };
  struct Part {
    gl::GLuint vao = 0, vbo = 0, ibo = 0;
    std::vector<Group> groups;
  };
  struct Type {
    std::vector<Part> parts;
    std::vector<render::Mat4> instances;  // game model matrix converted to the renderer frame
  };
  gl::GLuint texture(const std::string& configuredPath);
  // Uploads a mesh; a non-zero textureOverride replaces every group's texture.
  Part upload(const model::Mesh& mesh, const model::MaterialList& materials, bool twoSided, bool transparent,
              gl::GLuint textureOverride);
  void addFences(const level::Level& level, const model::ObjectClasses& classes, model::ModelLoader& loader);
  void addAnimatedType(const std::vector<model::AnimatedPart>& parts,
                       const std::vector<const level::PlacedObject*>& objects,
                       const std::map<int, std::string>& textures);

  std::unique_ptr<struct TextureLoader> textures_;
  std::map<std::string, gl::GLuint> textureCache_;
  gl::GLuint white_ = 0;
  std::vector<Type> types_;
  render::Program program_;
  int typesLoaded_ = 0, typesMissing_ = 0, typesEditorOnly_ = 0, instances_ = 0;
  std::vector<std::string> missingTypes_;
  int fences_ = 0, fencePieces_ = 0;
};

}  // namespace supreme::viewer
