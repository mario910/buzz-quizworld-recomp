# Apply after the title has configured the draw engine. The later FIFO
# adapters consume the sources emitted by the earlier ones.
include("${CMAKE_CURRENT_LIST_DIR}/BuzzRendererStatePackets.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/BuzzFifoReady.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/BuzzFifoParkWake.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/BuzzFifoMethods.cmake")
