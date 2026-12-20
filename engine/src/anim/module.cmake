# Rider animation: .skl sequences, the skeleton hierarchy, pose sampling/blending, the morph states and
# the leg IK.
add_library(supreme_anim STATIC
  ${CMAKE_CURRENT_LIST_DIR}/character.cpp
  ${CMAKE_CURRENT_LIST_DIR}/character.hpp
  ${CMAKE_CURRENT_LIST_DIR}/leg_ik.cpp
  ${CMAKE_CURRENT_LIST_DIR}/leg_ik.hpp
  ${CMAKE_CURRENT_LIST_DIR}/math.hpp
  ${CMAKE_CURRENT_LIST_DIR}/morph.cpp
  ${CMAKE_CURRENT_LIST_DIR}/morph.hpp
  ${CMAKE_CURRENT_LIST_DIR}/pose.cpp
  ${CMAKE_CURRENT_LIST_DIR}/pose.hpp
  ${CMAKE_CURRENT_LIST_DIR}/rider.cpp
  ${CMAKE_CURRENT_LIST_DIR}/rider.hpp
  ${CMAKE_CURRENT_LIST_DIR}/skeleton.cpp
  ${CMAKE_CURRENT_LIST_DIR}/skeleton.hpp
)
# character.* puts the rider together with its mesh, skin and board (model module).
target_link_libraries(supreme_anim PUBLIC supreme_core supreme_model)
supreme_warnings(supreme_anim)

list(APPEND SUPREME_TEST_SOURCES
  ${CMAKE_CURRENT_LIST_DIR}/../../tests/test_anim.cpp
  ${CMAKE_CURRENT_LIST_DIR}/../../tests/test_anim_data.cpp
  ${CMAKE_CURRENT_LIST_DIR}/../../tests/test_leg_ik.cpp
  ${CMAKE_CURRENT_LIST_DIR}/../../tests/test_leg_ik_data.cpp
  ${CMAKE_CURRENT_LIST_DIR}/../../tests/test_rider_data.cpp
)
list(APPEND SUPREME_TEST_LIBS supreme_anim)
