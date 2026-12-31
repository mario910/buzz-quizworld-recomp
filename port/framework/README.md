# Shared Buzz runtime

The framework lives under port so existing desktop source archives and
Android source roots can consume it. A title supplies the guest bindings.
Keep executable addresses, service policy and title-specific patches
outside these headers.

## Game adapter

Include game_adapter.h in the host hooks. Register the virtual buzzer at
the title's startup point, then call `buzz::adapter::register_media<Unhandled>`
with a diagnostic label. The shared handler tries EDGE inflate first, then
the video queue. A missed call reaches the selected title's failure handler.
The template binds it at compile time. See port/stubs.cpp for Quiz World
and games/quiztv/hooks.cpp for Quiz TV.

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
* Quiz TV uses games/quiztv/edge_decompress.cpp and video_queue.cpp.
  The existing BCES00305 executable check in port.cmake still applies.

Add a binding only after checking the descriptor layout and completion
protocol. The queue is specific to the converter ABI. Tests in tests/
exercise both bindings with synthetic memory, including cross-title
rejection, notification ordering and truncated raw DEFLATE data.

## Renderer

The renderer directory groups RSX packet processing, vertex and index
preparation, program caches, frame timing and Vulkan helpers. Both games
apply cmake/BuzzRendererFifo.cmake in the same order. Their SDK draw
engines and generated sources stay in private [builds](../../games/README.md).

## SPURS

The spurs directory holds job return, input clear and copy helpers and
execution tracing. cmake/BuzzSpursDma.cmake orders the atomic and list PUT
overlays. cmake/BuzzSpuDrain.cmake checks the SDK anchors and applies the
shared completion loop. Each game chooses eligible images and owns its
publication and completion policy.

## Native geometry

The geometry directory holds host stream, clipping, culling and index
kernels. The index decoder accepts a compile-time table resolver. Quiz
World uses its default mapping and Quiz TV supplies its own resolver.
Keep descriptor checks, guest memory bindings and fallback decisions in
the game adapters. The original port header paths remain forwarding
headers for generated sources and existing platform builds.
