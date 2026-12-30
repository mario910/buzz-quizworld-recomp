# Licensing and third-party notices

The root MIT license covers this project's port code, generators, tests and
documentation, including scaffolding adapted from ps3recomp. It does **not**
license Buzz! Quiz World, Sony firmware, locally generated translations of
either, or the following separately licensed components.

| Component | License / retained notice | Use |
|---|---|---|
| [ps3recomp](https://github.com/sp00nznet/ps3recomp), Ned Heller / sp00nznet and contributors | `ps3recomp/LICENSE` (MIT), except separately licensed components | Runtime, lifters, port scaffolding; our normal fork `master` is pinned as a submodule; inherited-history caveat in `docs/publication.md` |
| zlib, Jean-loup Gailly and Mark Adler | `third_party/zlib/LICENSE` (zlib) | Native decompression |
| Qt Base 6.8.3, The Qt Company and contributors | LGPL-3.0 for the shared Qt libraries used by BuzzPrepare. See the matching `qtbase-everywhere-src-6.8.3.tar.xz` release asset. | BuzzPrepare and Android preparation engine |
| Qt Multimedia 6.8.3, The Qt Company and contributors | LGPL-3.0 for the shared playback libraries. See `licenses/QtMultimedia/` and the matching `qtmultimedia-everywhere-src-6.8.3.tar.xz` archive. | Question Studio on Windows and macOS |
| FFmpeg ATRAC3/ATRAC3plus decoders, extracted via PPSSPP | `ps3recomp/third_party/at3_standalone/COPYING.LGPLv2.1`, per-file notices and `README.txt` (LGPL-2.1-or-later; some shims have their own notices) | SDK codec component; compiled into the runtime |
| stb_image, Sean Barrett and contributors | license text inside `ps3recomp/libs/codec/stb_image.h` (MIT or public domain) | SDK image decoding |
| stb_truetype, Sean Barrett and contributors | license text inside `ps3recomp/libs/font/stb_truetype.h` (MIT or public domain) | SDK font support |
| pycdlib, Chris Lalancette and contributors | LGPL-2.1-only; [upstream license](https://github.com/clalancette/pycdlib/blob/master/COPYING), also installed with the pip distribution | ISO/Joliet/UDF import tool, not vendored source |
| [SDL2](https://github.com/libsdl-org/SDL/tree/release-2.32.10), SDL contributors | zlib; see the SDL source's `LICENSE.txt` | Android activity and native input, window and audio runtime |
| [LLVM 21.1.8](https://github.com/llvm/llvm-project/tree/llvmorg-21.1.8) and the [Android NDK](https://developer.android.com/ndk), their respective contributors | See `licenses/llvm/` and `licenses/android-ndk/` in the Android module kit. | On-device Clang/LLD, compiler runtime and Android sysroot |
| [libucontext](https://github.com/kaniini/libucontext/tree/49e671dd52ff6791295d8161ad3b6da7dc5f6f9d), Ariadne Conill and contributors | ISC; see the pinned source's `LICENSE` | Android ARM64 fiber context switching |
| Dear ImGui, Omar Cornut and contributors | MIT; pinned source `LICENSE.txt`, installed as `licenses/ImGui.txt` | In-game PC settings overlay |
| cpp-httplib, Yuji Hirose and contributors, v0.18.7 | MIT; `third_party/cpp-httplib/LICENSE` | Embedded local HTTP phone-controller server |
| QR Code generator, Project Nayuki, v1.8.0 | MIT notice in each file in `third_party/qrcodegen` | In-game phone pairing QR code |
| AMD FidelityFX Super Resolution 1.0 algorithm, Advanced Micro Devices | MIT; notice retained in `ps3recomp/libs/video/rsx_fsr1.h` | Optional FSR 1 presentation upscaler (EASU + RCAS port) |

Other notices in upstream files remain in place. Tool dependencies installed
by pip have their own licenses; they are not vendored by this repository.

## Optional OmniVoice narration

| Component | License and attribution |
| --- | --- |
| OmniVoice 0.2.1 Python package, Han Zhu and the k2-fsa contributors | Apache-2.0. See the [published package](https://pypi.org/project/omnivoice/0.2.1/) and [upstream source license](https://github.com/k2-fsa/OmniVoice/blob/master/LICENSE). |
| Pretrained `k2-fsa/OmniVoice` weights, Han Zhu and the k2-fsa contributors | CC BY-NC for noncommercial use. The [pinned model card](https://huggingface.co/k2-fsa/OmniVoice/blob/3fc979d1cd72492cd679c5ac2611e0d7ac047ba1/README.md#license) does not specify a CC license version. See the [maintainer's clarification](https://huggingface.co/k2-fsa/OmniVoice/discussions/37). |
| Higgs Audio 2 tokenizer, Boson AI USA, Inc. | [Boson Higgs Audio 2 Community License Agreement](https://huggingface.co/k2-fsa/OmniVoice/blob/3fc979d1cd72492cd679c5ac2611e0d7ac047ba1/audio_tokenizer/LICENSE), incorporating the [Meta Llama 3 Community License](https://www.llama.com/llama3/license/) and [acceptable use policy](https://www.llama.com/llama3/use-policy/). Section 2 of the Boson agreement requires expanded permission above its 100,000 annual active user threshold. |

OmniVoice is an opt-in download from upstream. BuzzSetup and the Studio
distributions contain the integration code. Users obtain the Python package,
model and tokenizer in their own local environment, with the upstream tokenizer
license in the model snapshot. Use the downloaded model for noncommercial
narration and clone only voices you have permission to use.

Built with Higgs Materials licensed from Boson AI USA, Inc., Copyright Boson AI
USA, Inc., All Rights Reserved and Meta Llama 3 licensed under the Meta Llama 3
Community License, Copyright Meta Platforms, Inc., All Rights Reserved.
Built with Meta Llama 3.

## Other optional dependencies

Question Studio can download the [Real-ESRGAN ncnn Vulkan release](https://github.com/xinntao/Real-ESRGAN/releases/tag/v0.2.5.0)
by Xintao Wang and contributors. See the [MIT license for the ncnn implementation](https://github.com/xinntao/Real-ESRGAN-ncnn-vulkan/blob/master/LICENSE)
and the [Real-ESRGAN project license](https://github.com/xinntao/Real-ESRGAN/blob/master/LICENSE).
The optional RealBasicVSR integration downloads the published checkpoint and
pinned architecture definitions from [OpenMMLab MMagic](https://github.com/open-mmlab/mmagic/tree/0a560bba9b79ebe78574e1d4cbbdd0e798e63568/configs/real_basicvsr).
The [MMagic source is Apache-2.0](https://github.com/open-mmlab/mmagic/blob/0a560bba9b79ebe78574e1d4cbbdd0e798e63568/LICENSE).
The engines and model weights are fetched on demand from upstream.

The built-in PS3 importer uses PyCryptodome (BSD/public-domain components;
[upstream license](https://www.pycryptodome.org/src/license)) for AES, Python's
standard library for hashing/TAR/zlib, and the MIT SDK's existing PKG keystream
implementation. SELF/PUP parsing is implemented from public file-format
descriptions linked in `docs/game-import.md`; no RPCS3/scetool code or key
database is included. Those external programs are not needed for preparation.

The optional Vulkan build additionally fetches pinned Khronos sources:
Vulkan-Headers (Apache-2.0 OR MIT; see its `LICENSE.md`), glslang (the component
licenses collected in its `LICENSE.txt`), SPIRV-Headers (MIT) and SPIRV-Tools
(Apache-2.0). Versions/archive hashes are recorded in the SDK's
`cmake/VulkanDependencies.cmake`; the SPIR-V pair matches glslang's known-good
revision list. Their shader libraries are linked into experimental binaries,
not downloaded or launched while playing. Preserve their upstream notices
when packaging a binary.

## Source publication, not a redistributable game build

No game, update, firmware, decryption keys, generated PPU/SPU translations,
captured game jobs, textures, music, fonts, quiz data or native game EXE are
part of this source release. Generators require locally supplied inputs and
write derived output into ignored directories. Native kernels and adapters
are hand-written compatibility/optimization implementations; this is not a
claim of a legally reviewed clean-room development process.

Do not upload your `build-windows`, `port/recompiled`, `port/spu`, `analysis`,
`runtime`, game/firmware folders or logs as a release. A built EXE contains
translated game/firmware code, not just this project's MIT source. In addition,
distributing a binary linked to the LGPL decoder requires a separate LGPL
compliance review, including the applicable source/relinking requirements.
Source publication is not authorization to redistribute game-derived builds.

Owning a disc is not a blanket exception to copyright or anti-circumvention
law. Use files you are entitled to use, follow the rules in your jurisdiction,
and obtain legal advice if you need a legal opinion. This project does not
supply game/update/firmware downloads or fetch per-disc/license keys. The
wizard can fetch shared system keysets from the pinned sources listed in
[the import guide](docs/game-import.md). It imports locally supplied
firmware/update files and prepares a local executable in-process; this does not change the
rights associated with those inputs or the generated output.

Buzz!, PlayStation and other product names belong to their respective owners.
This is an unofficial project, not endorsed by Sony, Relentless Software or
the ps3recomp upstream maintainers.

Android custom GPU loading uses [libadrenotools](https://github.com/bylaws/libadrenotools)
at `8fae8ce254dfc1344527e05301e43f37dea2df80`, including its pinned
liblinkernsbypass submodule (`aa3975893d83ef1bc84c321ec60c65fbf1287887`).
Both use the BSD 2-Clause license, copyright (c) 2021 Billy Laws.
Their complete license is included in the Android application's assets as
`licenses/libadrenotools.txt`. Imported GPU drivers are separate packages
and retain their respective licenses.

## Synthetic round announcements

The separate audio bank in mods/classic-rounds/rounds.adpcm contains 338 synthetic
announcements and 416 event reactions for thirteen rounds in 26 language variants. BuzzRecomp contributors
designed an original presenter with ElevenLabs Voice Design and rendered
the localized scripts with Eleven v4 under a paid subscription. See the
[ElevenLabs terms](https://elevenlabs.io/terms-of-use-eu).
No game actor's recordings were used to design this voice. The bank contains
only the finished audio, normalized and encoded as mono 24 kHz IMA ADPCM.
OmniVoice is an optional tool in Question Studio and was not used for this bank.

This project distributes the bank for noncommercial use
with attribution. To the extent the contributors hold rights in the bank,
they offer it under [CC BY-NC 4.0](https://creativecommons.org/licenses/by-nc/4.0/).
Retain this credit and indicate changes. The MIT license for the source code
does not cover this asset. To omit the recordings from an executable,
configure Question Studio with -DBUZZ_ROUND_VOICES=OFF. Omit the bank itself
from any source distribution that cannot include noncommercial material.

## Globetrotter map and destination names

The mesh in mods/classic-rounds/scene.txt uses the public domain
[Natural Earth 1:110m Admin 0 countries](https://www.naturalearthdata.com/about/terms-of-use/).
The destination lookup includes Unicode CLDR territory names via Babel.
The generator is tools/questions/build_globe.py.

UNICODE LICENSE V3

COPYRIGHT AND PERMISSION NOTICE

Copyright © 1991-2026 Unicode, Inc.

NOTICE TO USER: Carefully read the following legal agreement. BY
DOWNLOADING, INSTALLING, COPYING OR OTHERWISE USING DATA FILES, AND/OR
SOFTWARE, YOU UNEQUIVOCALLY ACCEPT, AND AGREE TO BE BOUND BY, ALL OF THE
TERMS AND CONDITIONS OF THIS AGREEMENT. IF YOU DO NOT AGREE, DO NOT
DOWNLOAD, INSTALL, COPY, DISTRIBUTE OR USE THE DATA FILES OR SOFTWARE.

Permission is hereby granted, free of charge, to any person obtaining a
copy of data files and any associated documentation (the "Data Files") or
software and any associated documentation (the "Software") to deal in the
Data Files or Software without restriction, including without limitation
the rights to use, copy, modify, merge, publish, distribute, and/or sell
copies of the Data Files or Software, and to permit persons to whom the
Data Files or Software are furnished to do so, provided that either (a)
this copyright and permission notice appear with all copies of the Data
Files or Software, or (b) this copyright and permission notice appear in
associated Documentation.

THE DATA FILES AND SOFTWARE ARE PROVIDED "AS IS", WITHOUT WARRANTY OF ANY
KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT OF
THIRD PARTY RIGHTS.

IN NO EVENT SHALL THE COPYRIGHT HOLDER OR HOLDERS INCLUDED IN THIS NOTICE
BE LIABLE FOR ANY CLAIM, OR ANY SPECIAL INDIRECT OR CONSEQUENTIAL DAMAGES,
OR ANY DAMAGES WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS,
WHETHER IN AN ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION,
ARISING OUT OF OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THE DATA
FILES OR SOFTWARE.

Except as contained in this notice, the name of a copyright holder shall
not be used in advertising or otherwise to promote the sale, use or other
dealings in these Data Files or Software without prior written
authorization of the copyright holder.

The miniature flags are rasterized from [flag-icons 7.3.2](https://github.com/lipis/flag-icons).

The MIT License (MIT)

Copyright (c) 2013 Panayiotis Lipiridis

Permission is hereby granted, free of charge, to any person obtaining a copy of
this software and associated documentation files (the "Software"), to deal in
the Software without restriction, including without limitation the rights to
use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies
of the Software, and to permit persons to whom the Software is furnished to do
so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.

## BuzzQWMods

The [gameplay mods](https://github.com/mario910/buzz-mods) and their host adapters adapt Pie Fight scoring from 8-Player Rounds 0.16 and No Answer = Wrong Answer by eftsev.

The SPU command buffer correction follows eftsev’s 8P Pie Fight Fix. The host sets the larger size in the reviewed configuration function during code generation.

Question Studio and the built-in Lua policies adapt RoundFix, Multiple Categories + No Repeats, Big Packs and the quiz pack player selector from 8-Player Rounds in [BuzzQWMods](https://github.com/eftsev/BuzzQWMods).

Question Studio supports the Character Roster Expansion 1.0 recipe by eftsev. The local exporter adapts its roster, camera mappings and event aliases. Game data and the recipe are not bundled.

The Studio question PKG writer adapts PKG Option for Build Pack by eftsev.

Studio audio editing and clip exchange adapt Refined Media + Import-Export by eftsev.

The native Host Voice integration adapts eftsev’s BuzzQWMods bridge for HandyLemons’ external BuzzToolkit.

```
MIT License

Copyright (c) 2026 eftsev

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

## Lua 5.4.8 (Question Studio)

Copyright (C) 1994-2025 Lua.org, PUC-Rio.

Permission is hereby granted, free of charge, to any person obtaining
a copy of this software and associated documentation files (the
"Software"), to deal in the Software without restriction, including
without limitation the rights to use, copy, modify, merge, publish,
distribute, sublicense, and/or sell copies of the Software, and to
permit persons to whom the Software is furnished to do so, subject to
the following conditions:

The above copyright notice and this permission notice shall be
included in all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.
IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY
CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,
TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE
SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.


## WebAssembly Micro Runtime (WAMR), Question Studio

https://github.com/bytecodealliance/wasm-micro-runtime/tree/8c18e3f68b16c4bcaf05996b2636f6ed2b4cf629

```text
                                 Apache License
                           Version 2.0, January 2004
                        http://www.apache.org/licenses/

   TERMS AND CONDITIONS FOR USE, REPRODUCTION, AND DISTRIBUTION

   1. Definitions.

      "License" shall mean the terms and conditions for use, reproduction,
      and distribution as defined by Sections 1 through 9 of this document.

      "Licensor" shall mean the copyright owner or entity authorized by
      the copyright owner that is granting the License.

      "Legal Entity" shall mean the union of the acting entity and all
      other entities that control, are controlled by, or are under common
      control with that entity. For the purposes of this definition,
      "control" means (i) the power, direct or indirect, to cause the
      direction or management of such entity, whether by contract or
      otherwise, or (ii) ownership of fifty percent (50%) or more of the
      outstanding shares, or (iii) beneficial ownership of such entity.

      "You" (or "Your") shall mean an individual or Legal Entity
      exercising permissions granted by this License.

      "Source" form shall mean the preferred form for making modifications,
      including but not limited to software source code, documentation
      source, and configuration files.

      "Object" form shall mean any form resulting from mechanical
      transformation or translation of a Source form, including but
      not limited to compiled object code, generated documentation,
      and conversions to other media types.

      "Work" shall mean the work of authorship, whether in Source or
      Object form, made available under the License, as indicated by a
      copyright notice that is included in or attached to the work
      (an example is provided in the Appendix below).

      "Derivative Works" shall mean any work, whether in Source or Object
      form, that is based on (or derived from) the Work and for which the
      editorial revisions, annotations, elaborations, or other modifications
      represent, as a whole, an original work of authorship. For the purposes
      of this License, Derivative Works shall not include works that remain
      separable from, or merely link (or bind by name) to the interfaces of,
      the Work and Derivative Works thereof.

      "Contribution" shall mean any work of authorship, including
      the original version of the Work and any modifications or additions
      to that Work or Derivative Works thereof, that is intentionally
      submitted to Licensor for inclusion in the Work by the copyright owner
      or by an individual or Legal Entity authorized to submit on behalf of
      the copyright owner. For the purposes of this definition, "submitted"
      means any form of electronic, verbal, or written communication sent
      to the Licensor or its representatives, including but not limited to
      communication on electronic mailing lists, source code control systems,
      and issue tracking systems that are managed by, or on behalf of, the
      Licensor for the purpose of discussing and improving the Work, but
      excluding communication that is conspicuously marked or otherwise
      designated in writing by the copyright owner as "Not a Contribution."

      "Contributor" shall mean Licensor and any individual or Legal Entity
      on behalf of whom a Contribution has been received by Licensor and
      subsequently incorporated within the Work.

   2. Grant of Copyright License. Subject to the terms and conditions of
      this License, each Contributor hereby grants to You a perpetual,
      worldwide, non-exclusive, no-charge, royalty-free, irrevocable
      copyright license to reproduce, prepare Derivative Works of,
      publicly display, publicly perform, sublicense, and distribute the
      Work and such Derivative Works in Source or Object form.

   3. Grant of Patent License. Subject to the terms and conditions of
      this License, each Contributor hereby grants to You a perpetual,
      worldwide, non-exclusive, no-charge, royalty-free, irrevocable
      (except as stated in this section) patent license to make, have made,
      use, offer to sell, sell, import, and otherwise transfer the Work,
      where such license applies only to those patent claims licensable
      by such Contributor that are necessarily infringed by their
      Contribution(s) alone or by combination of their Contribution(s)
      with the Work to which such Contribution(s) was submitted. If You
      institute patent litigation against any entity (including a
      cross-claim or counterclaim in a lawsuit) alleging that the Work
      or a Contribution incorporated within the Work constitutes direct
      or contributory patent infringement, then any patent licenses
      granted to You under this License for that Work shall terminate
      as of the date such litigation is filed.

   4. Redistribution. You may reproduce and distribute copies of the
      Work or Derivative Works thereof in any medium, with or without
      modifications, and in Source or Object form, provided that You
      meet the following conditions:

      (a) You must give any other recipients of the Work or
          Derivative Works a copy of this License; and

      (b) You must cause any modified files to carry prominent notices
          stating that You changed the files; and

      (c) You must retain, in the Source form of any Derivative Works
          that You distribute, all copyright, patent, trademark, and
          attribution notices from the Source form of the Work,
          excluding those notices that do not pertain to any part of
          the Derivative Works; and

      (d) If the Work includes a "NOTICE" text file as part of its
          distribution, then any Derivative Works that You distribute must
          include a readable copy of the attribution notices contained
          within such NOTICE file, excluding those notices that do not
          pertain to any part of the Derivative Works, in at least one
          of the following places: within a NOTICE text file distributed
          as part of the Derivative Works; within the Source form or
          documentation, if provided along with the Derivative Works; or,
          within a display generated by the Derivative Works, if and
          wherever such third-party notices normally appear. The contents
          of the NOTICE file are for informational purposes only and
          do not modify the License. You may add Your own attribution
          notices within Derivative Works that You distribute, alongside
          or as an addendum to the NOTICE text from the Work, provided
          that such additional attribution notices cannot be construed
          as modifying the License.

      You may add Your own copyright statement to Your modifications and
      may provide additional or different license terms and conditions
      for use, reproduction, or distribution of Your modifications, or
      for any such Derivative Works as a whole, provided Your use,
      reproduction, and distribution of the Work otherwise complies with
      the conditions stated in this License.

   5. Submission of Contributions. Unless You explicitly state otherwise,
      any Contribution intentionally submitted for inclusion in the Work
      by You to the Licensor shall be under the terms and conditions of
      this License, without any additional terms or conditions.
      Notwithstanding the above, nothing herein shall supersede or modify
      the terms of any separate license agreement you may have executed
      with Licensor regarding such Contributions.

   6. Trademarks. This License does not grant permission to use the trade
      names, trademarks, service marks, or product names of the Licensor,
      except as required for reasonable and customary use in describing the
      origin of the Work and reproducing the content of the NOTICE file.

   7. Disclaimer of Warranty. Unless required by applicable law or
      agreed to in writing, Licensor provides the Work (and each
      Contributor provides its Contributions) on an "AS IS" BASIS,
      WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or
      implied, including, without limitation, any warranties or conditions
      of TITLE, NON-INFRINGEMENT, MERCHANTABILITY, or FITNESS FOR A
      PARTICULAR PURPOSE. You are solely responsible for determining the
      appropriateness of using or redistributing the Work and assume any
      risks associated with Your exercise of permissions under this License.

   8. Limitation of Liability. In no event and under no legal theory,
      whether in tort (including negligence), contract, or otherwise,
      unless required by applicable law (such as deliberate and grossly
      negligent acts) or agreed to in writing, shall any Contributor be
      liable to You for damages, including any direct, indirect, special,
      incidental, or consequential damages of any character arising as a
      result of this License or out of the use or inability to use the
      Work (including but not limited to damages for loss of goodwill,
      work stoppage, computer failure or malfunction, or any and all
      other commercial damages or losses), even if such Contributor
      has been advised of the possibility of such damages.

   9. Accepting Warranty or Additional Liability. While redistributing
      the Work or Derivative Works thereof, You may choose to offer,
      and charge a fee for, acceptance of support, warranty, indemnity,
      or other liability obligations and/or rights consistent with this
      License. However, in accepting such obligations, You may act only
      on Your own behalf and on Your sole responsibility, not on behalf
      of any other Contributor, and only if You agree to indemnify,
      defend, and hold each Contributor harmless for any liability
      incurred by, or claims asserted against, such Contributor by reason
      of your accepting any such warranty or additional liability.

   END OF TERMS AND CONDITIONS

   APPENDIX: How to apply the Apache License to your work.

      To apply the Apache License to your work, attach the following
      boilerplate notice, with the fields enclosed by brackets "[]"
      replaced with your own identifying information. (Don't include
      the brackets!)  The text should be enclosed in the appropriate
      comment syntax for the file format. We also recommend that a
      file or class name and description of purpose be included on the
      same "printed page" as the copyright notice for easier
      identification within third-party archives.

   Copyright [yyyy] [name of copyright owner]

   Licensed under the Apache License, Version 2.0 (the "License");
   you may not use this file except in compliance with the License.
   You may obtain a copy of the License at

       http://www.apache.org/licenses/LICENSE-2.0

   Unless required by applicable law or agreed to in writing, software
   distributed under the License is distributed on an "AS IS" BASIS,
   WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
   See the License for the specific language governing permissions and
   limitations under the License.


--- LLVM Exceptions to the Apache 2.0 License ----

As an exception, if, as a result of your compiling your source code, portions
of this Software are embedded into an Object form of such source code, you
may redistribute such embedded portions in such Object form without complying
with the conditions of Sections 4(a), 4(b) and 4(d) of the License.

In addition, if you combine or link compiled forms of this Software with
software that is licensed under the GPLv2 ("Combined Software") and if a
court of competent jurisdiction determines that the patent provision (Section
3), the indemnity provision (Section 9) or other Section of the License
conflicts with the conditions of the GPLv2, you may retroactively and
prospectively choose to deem waived or otherwise exclude such Section(s) of
the License, but only in their entirety and only with respect to the Combined
Software.
```

## Desktop question narrator

BuzzNarrator runs [Piper 1.9.2](https://github.com/OHF-Voice/piper1-gpl/tree/v1.9.2)
(GPL-3.0-or-later) in a separate process. See native-tools/licenses/BuzzNarrator
in the setup bundle for dependency notices. The build recipe and helper source
are under tools/ in this release. Voice models are downloaded separately
with consent. See [model sources](docs/dynamic-narrator.md#voice-selection).
