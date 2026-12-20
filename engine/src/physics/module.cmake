# physics: the rider's rigid body and the per-tick forces (Player_Physics.cpp; engine/docs/physics.md).
add_library(supreme_physics STATIC
  ${CMAKE_CURRENT_LIST_DIR}/body.cpp
  ${CMAKE_CURRENT_LIST_DIR}/body.hpp
  ${CMAKE_CURRENT_LIST_DIR}/rider.cpp
  ${CMAKE_CURRENT_LIST_DIR}/rider.hpp
  ${CMAKE_CURRENT_LIST_DIR}/tuning.cpp
  ${CMAKE_CURRENT_LIST_DIR}/tuning.hpp
)
# The math types come from anim (header only); the ground from level.
target_link_libraries(supreme_physics PUBLIC supreme_core supreme_level)
supreme_warnings(supreme_physics)

list(APPEND SUPREME_TEST_SOURCES
  ${CMAKE_CURRENT_LIST_DIR}/../../tests/test_physics.cpp
  ${CMAKE_CURRENT_LIST_DIR}/../../tests/test_physics_data.cpp
)
list(APPEND SUPREME_TEST_LIBS supreme_physics)
