// Work in the background gives way to the game's own threads.
#pragma once

namespace texture_loading {

void LowerThisThreadsPriority();  // best effort: without it the work is the same, only less polite

}  // namespace texture_loading
