# replay: Replay_N.dat / Guide.dat, the per-tick recordings Ghost_Player plays back (milestone 4).
add_library(supreme_replay STATIC
  ${CMAKE_CURRENT_LIST_DIR}/replay.cpp
  ${CMAKE_CURRENT_LIST_DIR}/replay.hpp
)
# A frame carries the morph machine's blend pose (anim) and the playback evaluates it.
target_link_libraries(supreme_replay PUBLIC supreme_core supreme_anim)
supreme_warnings(supreme_replay)

list(APPEND SUPREME_TEST_SOURCES
  ${CMAKE_CURRENT_LIST_DIR}/../../tests/test_replay.cpp
  ${CMAKE_CURRENT_LIST_DIR}/../../tests/test_replay_data.cpp
)
list(APPEND SUPREME_TEST_LIBS supreme_replay)
