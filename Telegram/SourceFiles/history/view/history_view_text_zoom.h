// Text size and spacing of the message list and the left tree, kept in
// tdata/kk_text_zoom and tdata/kk_spacing.
#pragma once

#include <rpl/producer.h>

namespace HistoryView {

inline constexpr auto kTextZoomMin = -4;
inline constexpr auto kTextZoomMax = 8;
inline constexpr auto kLineSpacingMin = -3;
inline constexpr auto kLineSpacingMax = 12;
inline constexpr auto kRowSpacingMin = -6;
inline constexpr auto kRowSpacingMax = 12;

// Implemented in history_view_element.cpp, which knows every message view.
[[nodiscard]] int TextZoom();
void ChangeTextZoom(int delta); // Ctrl +/-, applied live.

// Extra pixels between message lines and between left tree rows, live.
[[nodiscard]] int LineSpacing();
void SetLineSpacing(int value);
[[nodiscard]] int RowSpacing();
void SetRowSpacing(int value);

// Fires after the text size or a spacing changed.
[[nodiscard]] rpl::producer<> TypographyChanges();

} // namespace HistoryView
