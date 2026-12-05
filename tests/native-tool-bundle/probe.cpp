#include <glslang/Public/ShaderLang.h>
#include <spirv-tools/optimizer.hpp>

int main() {
    if (!glslang::InitializeProcess())
        return 1;
    spvtools::Optimizer optimizer(SPV_ENV_VULKAN_1_0);
    optimizer.RegisterPerformancePasses();
    glslang::FinalizeProcess();
}
