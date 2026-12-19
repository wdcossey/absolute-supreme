# render: OpenGL 3.3 core loader, math, shaders, camera. No SDL dependency (the GL loader takes a
# lookup function), so it builds and its math tests run without a window.
add_library(supreme_render STATIC
  ${CMAKE_CURRENT_LIST_DIR}/gl.cpp
  ${CMAKE_CURRENT_LIST_DIR}/gl.hpp
  ${CMAKE_CURRENT_LIST_DIR}/math.hpp
  ${CMAKE_CURRENT_LIST_DIR}/shader.cpp
  ${CMAKE_CURRENT_LIST_DIR}/shader.hpp
)
target_link_libraries(supreme_render PUBLIC supreme_core)
supreme_warnings(supreme_render)

list(APPEND SUPREME_TEST_SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_render_math.cpp)
list(APPEND SUPREME_TEST_LIBS supreme_render)
