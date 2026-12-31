# Shared Buzz runtime

The framework lives under port so existing desktop source archives and
Android source roots can consume it. A title supplies the guest bindings.
Keep executable addresses, service policy and title-specific patches
outside these headers.

## Input

The input directory implements handset routing, provider state, input
reports, LED state and the scripted test mailbox. Existing port headers
forward to it for compatibility. The host input API and Quiz World online
character selection guard remain in port/buzzer_input.h. Quiz TV continues
to supply its own host hooks.

## Media

The media directory implements the EDGE inflate operation and serialized
PPU producer for the CRI converter queue. Supply the verified return PCs
as template arguments in the title translation units. A caller outside
the selected profile must fall back to the original guest path.

* Quiz World uses port/edge_decompress.cpp and port/video_queue.cpp.
  Disc preparation rebinds the literals in these small files for EU
  and US executables. Keep those anchors unique.
* Quiz TV uses experiments/quiztv/edge_decompress.cpp and video_queue.cpp.
  The existing BCES00305 executable check in port.cmake still applies.

Add a binding only after checking the descriptor layout and completion
protocol. The queue is specific to the converter ABI. Tests in tests/
exercise both bindings with synthetic memory, including cross-title
rejection, notification ordering and truncated raw DEFLATE data.
