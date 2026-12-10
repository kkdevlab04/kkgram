// Text size and spacing of the message list and the left tree, kept in
// tdata/kk_text_zoom and tdata/kk_spacing.
#pragma once

#include <rpl/producer.h>

namespace HistoryView {

inline constexpr auto kTextZoomMin = -4;
inline constexpr auto kTextZoomMax = 8;
inline constexpr auto kLineSpacingMin = -6;
inline constexpr auto kLineSpacingMax = 12;
inline constexpr auto kRowSpacingMin = -12;
inline constexpr auto kRowSpacingMax = 12;
inline constexpr auto kLetterSpacingMin = -8; // Quarters of a pixel.
inline constexpr auto kLetterSpacingMax = 8;

// Implemented in history_view_element.cpp, which knows every message view.
[[nodiscard]] int TextZoom();
void ChangeTextZoom(int delta); // Ctrl +/-, applied live.

// Extra pixels between message lines and between left tree rows, live.
[[nodiscard]] int LineSpacing();
void SetLineSpacing(int value);
[[nodiscard]] int RowSpacing();
void SetRowSpacing(int value);

// Quarter pixels between letters, fonts read it once at the next start.
[[nodiscard]] int LetterSpacing();
void SetLetterSpacing(int value);

// Fires after the text size or a live spacing changed.
[[nodiscard]] rpl::producer<> TypographyChanges();

} // namespace HistoryView
