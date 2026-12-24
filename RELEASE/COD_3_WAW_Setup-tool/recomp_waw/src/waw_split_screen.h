// waw - what World at War's split-screen files share. [split-detail] 2026-12-22
#pragma once

#include "guest_memory/guest_words.h"
#include "split_screen/full_detail.h"

namespace waw::split_detail {

// The setting waw_split_screen_full_detail, as it was when the game started.
const split_screen::FullDetail& Detail();

// How many players share this screen.
int Players(const guest_memory::GuestWords& words);

}  // namespace waw::split_detail
