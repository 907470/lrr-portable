// SPDX-License-Identifier: LGPL-3.0-or-later
/* A finer copy of an image, kept beside it. See image_hires.h. */
#include "image_hires.h"

#include <unordered_map>

namespace {
struct Fine {
    void* surface;
    int scale;
};
std::unordered_map<const void*, Fine>& table()
{
    static std::unordered_map<const void*, Fine> t;
    return t;
}
} // namespace

extern "C" void image_hires_attach(const void* image, void* surface, int scale)
{
    if (!image || !surface || scale < 1) return;
    table()[image] = Fine{ surface, scale };
}

extern "C" void* image_hires_get(const void* image, int* scale)
{
    auto it = table().find(image);
    if (it == table().end()) return NULL;
    if (scale) *scale = it->second.scale;
    return it->second.surface;
}

extern "C" void* image_hires_take(const void* image)
{
    auto it = table().find(image);
    if (it == table().end()) return NULL;
    void* surface = it->second.surface;
    table().erase(it);
    return surface;
}
