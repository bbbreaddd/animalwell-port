add_library(animalwell-recovered STATIC
  geometry_pack.c
  geometry_alloc.c
  geometry_emit.c
  room_tiles.cpp
  atlas.c
  frame_renderer.cpp
  geometry_primitives.c
  presentation_queries.cpp
  render_state.c
  light_queue.cpp
  light_geometry.cpp
  radial_geometry.cpp
  shadow_geometry.cpp
  light_environment.cpp
  light_render.cpp
  frame_uniforms.cpp
  frame_update_state.cpp
  graphics_wrappers.cpp
  frame_update.cpp
  font_runtime.cpp
  collision_displacement.cpp
  vine_environment.cpp
  vine_simulation.cpp
  segment_rectangle.cpp
  tile_sweep.cpp
  particle_contact_idle.cpp
)
target_include_directories(animalwell-recovered PUBLIC "${PROJECT_SOURCE_DIR}/include")
target_compile_features(animalwell-recovered PUBLIC c_std_11 cxx_std_20)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  set_source_files_properties(
    collision_displacement.cpp
    frame_uniforms.cpp
    frame_update.cpp
    frame_update_state.cpp
    particle_contact_idle.cpp
    presentation_queries.cpp
    segment_rectangle.cpp
    shadow_geometry.cpp
    tile_sweep.cpp
    vine_environment.cpp
    vine_simulation.cpp
    PROPERTIES COMPILE_OPTIONS "-ffp-contract=off"
  )
endif()
