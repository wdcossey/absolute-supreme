# level: Level_Data / Resource_Config chain, terrain (B-spline ground), shadow and material maps,
# land materials, objects, AI paths (docs/research/formats-levels.md).
add_library(supreme_level STATIC
  ${CMAKE_CURRENT_LIST_DIR}/ai_paths.cpp
  ${CMAKE_CURRENT_LIST_DIR}/ai_paths.hpp
  ${CMAKE_CURRENT_LIST_DIR}/discovery.cpp
  ${CMAKE_CURRENT_LIST_DIR}/discovery.hpp
  ${CMAKE_CURRENT_LIST_DIR}/files.hpp
  ${CMAKE_CURRENT_LIST_DIR}/level.cpp
  ${CMAKE_CURRENT_LIST_DIR}/level.hpp
  ${CMAKE_CURRENT_LIST_DIR}/materials.cpp
  ${CMAKE_CURRENT_LIST_DIR}/materials.hpp
  ${CMAKE_CURRENT_LIST_DIR}/objects.cpp
  ${CMAKE_CURRENT_LIST_DIR}/objects.hpp
  ${CMAKE_CURRENT_LIST_DIR}/settings.cpp
  ${CMAKE_CURRENT_LIST_DIR}/settings.hpp
  ${CMAKE_CURRENT_LIST_DIR}/shadow.cpp
  ${CMAKE_CURRENT_LIST_DIR}/shadow.hpp
  ${CMAKE_CURRENT_LIST_DIR}/terrain.cpp
  ${CMAKE_CURRENT_LIST_DIR}/terrain.hpp
  ${CMAKE_CURRENT_LIST_DIR}/types.cpp
  ${CMAKE_CURRENT_LIST_DIR}/types.hpp
)
target_link_libraries(supreme_level PUBLIC supreme_core)
supreme_warnings(supreme_level)

list(APPEND SUPREME_TEST_SOURCES
  ${CMAKE_CURRENT_LIST_DIR}/../../tests/test_level.cpp
  ${CMAKE_CURRENT_LIST_DIR}/../../tests/test_level_data.cpp
)
list(APPEND SUPREME_TEST_LIBS supreme_level)
