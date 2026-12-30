#include "../drivers/vulkan/backend.h"
#include <cassert>
#include <cstring>

int main() {
    using guest_gpu::Backend;
    for (int mask=0; mask<4; ++mask) {
        auto result=guest_gpu::select([mask](const char* path) {
            if (!strcmp(path,"/dev/kgsl-3d0")) return mask&1;
            assert(!strcmp(path,"/dev/mali0"));
            return mask&2;
        });
        assert(result==(mask&1 ? Backend::Turnip :
                        mask&2 ? Backend::PanVK : Backend::Unsupported));
    }
}
