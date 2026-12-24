// The renderer: the one object that owns every part of it.
//
// The parts are being turned into classes one by one (docs/MODULE-MAP.md). A part that is a class is a member
// here; the parts that are not yet are still the functions and the `vk` block in src/parts/.
#pragma once

#include "device/pipeline_cache_file.h"
#include "device/startup_log.h"

namespace {  // private to the renderer's one object file (docs/MODULE-MAP.md, "One object file, as today")

class Renderer {
public:
    StartupLog startup_log;
    PipelineCacheFile pipeline_cache;
};

}  // namespace
