# Apply the list PUT overlay to the reservation-aware channel source.
# Keep title-specific publication and completion policy at the call site.
include("${CMAKE_CURRENT_LIST_DIR}/BuzzSpuAtomicLock.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/BuzzSpuListPutLean.cmake")
