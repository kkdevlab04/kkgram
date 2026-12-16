#pragma once

#include "history/view/history_view_text_zoom.h"
#include "data/data_drafts.h"
#include "data/data_peer_id.h"
#include "data/data_thread.h"
#include "dialogs/dialogs_common.h"
#include "history/history.h"
#include "styles/style_dialogs.h"

namespace Dialogs::Tree {

// Plain pixel values, passed through Scaled() to follow the interface scale.
constexpr auto kRowHeight = 30;
constexpr auto kMinRowHeight = 16; // Letters still fit.
constexpr auto kIndent = 14;
constexpr auto kPadding = 12;
constexpr auto kToggleWidth = 14;
constexpr auto kBadgeHeight = 15;
constexpr auto kIconWidth = 22;
constexpr auto kPillSkip = 6;
constexpr auto kPillRadius = 7;
constexpr auto kSectionGap = 10;
constexpr auto kRoomGap = 14; // Between rooms, a line in its middle.
constexpr auto kTabsSkip = 8; // Beside the filter.
inline const auto kArchiveKey = u"a:archive"_q; // Present while unfolded.
constexpr auto kHoverDuration = crl::time(150);
constexpr auto kSlideDuration = crl::time(220);
constexpr auto kAutoScrollInterval = crl::time(30);
constexpr auto kBotFatherId = BareId(93372553);
constexpr auto kDraftWidth = 18;
constexpr auto kTopicCellWidth = 56; // The narrowest topic column.
constexpr auto kTopicRightMargin = 24; // Free space after the columns.
constexpr auto kRowUnits = 840; // Splits evenly into 2 to 8 columns.
constexpr auto kTopicNameLength = 6;

[[nodiscard]] inline int Scaled(int value) {
	return style::ConvertScale(value);
}

[[nodiscard]] inline int RowHeight() {
	return Scaled(std::max(
		kRowHeight
			+ 2 * HistoryView::TextZoom()
			+ HistoryView::RowSpacing(),
		kMinRowHeight));
}

[[nodiscard]] inline int FilterHeight() {
	return st::dialogsTreeFilter.heightMin + Scaled(8);
}

[[nodiscard]] inline int BadgeHeight() {
	return Scaled(kBadgeHeight + HistoryView::TextZoom());
}

[[nodiscard]] inline style::font Zoomed(const style::font &font) {
	const auto zoom = HistoryView::TextZoom();
	return zoom
		? style::font(
			font->size() + Scaled(zoom),
			font->flags(),
			font->family())
		: font;
}

[[nodiscard]] inline style::font BadgeFont() {
	const auto font = Zoomed(st::dialogsUnreadFont);
	return style::font(
		font->size() - Scaled(2),
		font->flags(),
		font->family());
}

// Width of a badge with the gap before it, nothing without a label.
[[nodiscard]] inline int BadgeSpace(const QString &label) {
	return label.isEmpty()
		? 0
		: Scaled(3) + std::max(
			BadgeHeight(),
			BadgeFont()->width(label) + BadgeHeight() / 2);
}

// Width of a topic's mark with the gap before it.
[[nodiscard]] inline int MarkSpace(const QString &mark) {
	return mark.isEmpty()
		? 0
		: BadgeFont()->width(mark) + Scaled(6);
}

// Something typed there and not sent yet.
[[nodiscard]] inline bool HasDraft(not_null<Data::Thread*> thread) {
	const auto history = thread->owningHistory();
	const auto rootId = thread->topicRootId();
	return !Data::DraftIsNull(history->cloudDraft(rootId, PeerId()))
		|| !Data::DraftIsNull(history->localDraft(rootId, PeerId()));
}

// Profile photo of a chat row, or the emoji picked instead of it.
[[nodiscard]] inline int AvatarSize() {
	// Follows the text size, shrinks only when a row gets too low for it.
	return std::min(
		Scaled(kRowHeight - 8 + 2 * HistoryView::TextZoom()),
		RowHeight() - Scaled(2));
}

// How far the text size step stretches pictures of a fixed pixel size.
[[nodiscard]] inline float64 IconScale() {
	return AvatarSize() / float64(Scaled(kRowHeight - 8));
}

[[nodiscard]] inline int AvatarLeft(int nameLeft) {
	return nameLeft - Scaled(6) - AvatarSize();
}

// Picture, name and, when there is something to tell, a note under them.
[[nodiscard]] inline int StackedHeight(bool note) {
	return Scaled(4)
		+ AvatarSize()
		+ Zoomed(st::semiboldFont)->height
		+ (note ? BadgeFont()->height : 0);
}

// A topic cell drops the spaces and keeps the first characters only.
[[nodiscard]] inline QString TopicLabel(const QString &title) {
	const auto joined = title.simplified().remove(QChar(' '));
	auto end = 0;
	for (auto i = 0; i != kTopicNameLength && end < joined.size(); ++i) {
		end += joined.at(end).isHighSurrogate() ? 2 : 1;
	}
	return joined.left(end);
}

[[nodiscard]] inline QString ExpandKey(FilterId filterId, PeerId peerId) {
	return u"x:%1:%2"_q.arg(filterId).arg(peerId.value);
}

[[nodiscard]] inline QString OrderPrefix(PeerId peerId) {
	return u"r:%1="_q.arg(peerId.value);
}

[[nodiscard]] inline QString RoomOrderPrefix(FilterId filterId) {
	return u"rooms:%1="_q.arg(filterId);
}

[[nodiscard]] inline QString SectionKey(FilterId filterId, const char *kind) {
	return u"%1:%2"_q.arg(kind).arg(filterId);
}

// Sits at the right end of the own bots header.
inline const auto kNewBotLabel = u"+ 새 봇 만들기"_q;

[[nodiscard]] inline int NewBotLeft(int width) {
	return width
		- Scaled(kPadding)
		- Zoomed(st::normalFont)->width(kNewBotLabel);
}

} // namespace Dialogs::Tree
