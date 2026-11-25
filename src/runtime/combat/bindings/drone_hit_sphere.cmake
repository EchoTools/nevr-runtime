# The PC binding of the drone's server hit sphere (drone_hit_sphere.cpp, seam D6). Nothing installs it: the binding's source is
# compiled into nevr_runtime with no call from the tree, so it adds no behaviour until its cutover seam calls it.
nevr_runtime_binding("${CMAKE_CURRENT_LIST_DIR}/drone_hit_sphere.cpp")
