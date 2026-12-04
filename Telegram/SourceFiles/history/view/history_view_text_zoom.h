// Ctrl +/- size step of the message body text, sender photos and the left
// tree with its pictures, applied live.
#pragma once

#include <rpl/producer.h>

namespace HistoryView {

// Implemented in history_view_element.cpp, which knows every message view.
[[nodiscard]] int TextZoom();
[[nodiscard]] rpl::producer<int> TextZoomChanges();
void ChangeTextZoom(int delta);

} // namespace HistoryView
