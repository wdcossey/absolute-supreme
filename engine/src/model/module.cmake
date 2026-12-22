# Model module: .hx meshes, .skn skins, trimesh/material configs, texture resolution, object classes.
add_library(supreme_model STATIC
  ${CMAKE_CURRENT_LIST_DIR}/fence.cpp
  ${CMAKE_CURRENT_LIST_DIR}/fence.hpp
  ${CMAKE_CURRENT_LIST_DIR}/hx.cpp
  ${CMAKE_CURRENT_LIST_DIR}/hx.hpp
  ${CMAKE_CURRENT_LIST_DIR}/material.cpp
  ${CMAKE_CURRENT_LIST_DIR}/material.hpp
  ${CMAKE_CURRENT_LIST_DIR}/math.hpp
  ${CMAKE_CURRENT_LIST_DIR}/mesh.cpp
  ${CMAKE_CURRENT_LIST_DIR}/mesh.hpp
  ${CMAKE_CURRENT_LIST_DIR}/morph_mesh.cpp
  ${CMAKE_CURRENT_LIST_DIR}/morph_mesh.hpp
  ${CMAKE_CURRENT_LIST_DIR}/objects.cpp
  ${CMAKE_CURRENT_LIST_DIR}/objects.hpp
  ${CMAKE_CURRENT_LIST_DIR}/skin.cpp
  ${CMAKE_CURRENT_LIST_DIR}/skin.hpp
  ${CMAKE_CURRENT_LIST_DIR}/texture.cpp
  ${CMAKE_CURRENT_LIST_DIR}/texture.hpp
  ${CMAKE_CURRENT_LIST_DIR}/trimesh.cpp
  ${CMAKE_CURRENT_LIST_DIR}/trimesh.hpp
)
target_link_libraries(supreme_model PUBLIC supreme_core)
supreme_warnings(supreme_model)

list(APPEND SUPREME_TEST_SOURCES
  ${CMAKE_CURRENT_LIST_DIR}/../../tests/test_fence.cpp
  ${CMAKE_CURRENT_LIST_DIR}/../../tests/test_fence_data.cpp
  ${CMAKE_CURRENT_LIST_DIR}/../../tests/test_model.cpp
  ${CMAKE_CURRENT_LIST_DIR}/../../tests/test_model_data.cpp
)
list(APPEND SUPREME_TEST_LIBS supreme_model)
