"""Validate a native tool installation before including it in a BuzzSetup release."""


def validate_tool_bundle(root, *, windows):
    required = [
        "vulkan/include/vulkan/vulkan.h",
        "imgui/imgui.cpp",
        "imgui/LICENSE.txt",
    ]
    if windows:
        required += ["cmake/bin/cmake.exe", "ninja/ninja.exe", "llvm/bin/clang-cl.exe"]
    missing = [name for name in required if not (root / name).is_file()]
    if not any((root / "shader").rglob("glslang-config.cmake")):
        missing.append("shader/**/glslang-config.cmake")
    if not any((root / "shader").rglob("SPIRV-Tools-optConfig.cmake")):
        missing.append("shader/**/SPIRV-Tools-optConfig.cmake")
    if missing:
        raise ValueError(f"Incomplete native tool bundle at {root}: {', '.join(missing)}")
