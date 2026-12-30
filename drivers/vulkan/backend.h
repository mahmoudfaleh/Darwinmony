#pragma once

namespace guest_gpu {
enum class Backend { Unsupported, Turnip, PanVK };

// Matching the composer's node is necessary but does not prove ABI support.
template<class Accessible>
Backend select(Accessible accessible) {
    if (accessible("/dev/kgsl-3d0")) return Backend::Turnip;
    if (accessible("/dev/mali0")) return Backend::PanVK;
    return Backend::Unsupported;
}
}
