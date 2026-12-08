// Left-column folder tree: folder sections, BOT subsections, forum topics.
#include "dialogs/dialogs_tree_widget.h"
#include "dialogs/dialogs_view_options.h"

#include "apiwrap.h"
#include "boxes/choose_filter_box.h"
#include "boxes/filters/edit_filter_box.h"
#include "boxes/peers/edit_contact_box.h"
#include "boxes/peers/edit_forum_topic_box.h"
#include "boxes/premium_limits_box.h"
#include "chat_helpers/compose/compose_show.h"
#include "data/data_drafts.h"
#include "data/data_changes.h"
#include "data/data_channel.h"
#include "data/data_chat.h"
#include "data/data_chat_filters.h"
#include "data/data_folder.h"
#include "data/data_user.h"
#include "history/view/history_view_text_zoom.h"
#include "data/data_forum.h"
#include "data/data_forum_topic.h"
#include "history/history.h"
#include "data/data_peer.h"
#include "data/data_thread.h"
#include "data/data_session.h"
#include "dialogs/dialogs_entry.h"
#include "dialogs/dialogs_indexed_list.h"
#include "dialogs/dialogs_main_list.h"
#include "dialogs/dialogs_row.h"
#include "dialogs/dialogs_key.h"
#include "dialogs/ui/dialogs_layout.h"
#include "main/main_session.h"
#include "lang/lang_keys.h"
#include "main/main_session_settings.h"
#include "mainwindow.h"
#include "menu/menu_mark_as_read.h"
#include "settings.h"
#include "ui/effects/animation_value.h"
#include "ui/effects/ripple_animation.h"
#include "ui/empty_userpic.h"
#include "ui/layers/generic_box.h"
#include "ui/painter.h"
#include "ui/text/text_utilities.h"
#include "ui/toast/toast.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/menu/menu_add_action_callback_factory.h"
#include "ui/widgets/popup_menu.h"
#include "window/window_peer_menu.h"
#include "window/window_separate_id.h"
#include "window/window_session_controller.h"
#include "styles/style_chat.h" // popupMenuExpandedSeparator
#include "styles/style_dialogs.h"
#include "styles/style_menu_icons.h"

#include <QtCore/QFile>
#include <QtGui/QContextMenuEvent>
#include <QtGui/QKeyEvent>
#include <QtGui/QCursor>
#include <QtGui/QGuiApplication>
#include <QtGui/QInputMethod>
#include <QtGui/QInputMethodEvent>
#include <QtGui/QMouseEvent>
#include <QtWidgets/QApplication>
#include <QtWidgets/QTextEdit>

#include <algorithm>
#include <array>

namespace Dialogs {
namespace {

// Plain pixel values, passed through Scaled() to follow the interface scale.
constexpr auto kRowHeight = 30;
constexpr auto kIndent = 14;
constexpr auto kPadding = 12;
constexpr auto kToggleWidth = 14;
constexpr auto kBadgeHeight = 15;
constexpr auto kIconWidth = 22;
constexpr auto kPillSkip = 6;
constexpr auto kPillRadius = 7;
constexpr auto kSectionGap = 10;
constexpr auto kTabsSkip = 8;
const auto kUnreadTabKey = u"t:unread"_q;
const auto kArchiveKey = u"a:archive"_q; // Present while unfolded.
const auto kPinAllKey = u"p:all"_q;
const auto kPinUnreadKey = u"p:unread"_q;
constexpr auto kHoverDuration = crl::time(150);
constexpr auto kSlideDuration = crl::time(220);
constexpr auto kAutoScrollInterval = crl::time(30);
constexpr auto kBotFatherId = BareId(93372553);
constexpr auto kDraftWidth = 18;
constexpr auto kTopicCellWidth = 56; // The narrowest topic column.
constexpr auto kTopicRightMargin = 24; // Free space after the columns.
constexpr auto kRowSixths = 6; // A topic takes a third or a half.

[[nodiscard]] int Scaled(int value) {
	return style::ConvertScale(value);
}

[[nodiscard]] int RowHeight() {
	return Scaled(kRowHeight
		+ 2 * HistoryView::TextZoom()
		+ HistoryView::RowSpacing());
}

[[nodiscard]] int FilterHeight() {
	return st::dialogsTreeFilter.heightMin + Scaled(8);
}

[[nodiscard]] int BadgeHeight() {
	return Scaled(kBadgeHeight + HistoryView::TextZoom());
}

[[nodiscard]] style::font Zoomed(const style::font &font) {
	const auto zoom = HistoryView::TextZoom();
	return zoom
		? style::font(
			font->size() + Scaled(zoom),
			font->flags(),
			font->family())
		: font;
}

[[nodiscard]] style::font BadgeFont() {
	const auto font = Zoomed(st::dialogsUnreadFont);
	return style::font(
		font->size() - Scaled(2),
		font->flags(),
		font->family());
}

// Width of a badge with the gap before it, nothing without a label.
[[nodiscard]] int BadgeSpace(const QString &label) {
	return label.isEmpty()
		? 0
		: Scaled(3) + std::max(
			BadgeHeight(),
			BadgeFont()->width(label) + BadgeHeight() / 2);
}

// Draws the badge after x, centered in the given height, returns its end.
int PaintBadge(
		QPainter &p,
		int x,
		int top,
		int height,
		const QString &label,
		const QColor &bg,
		const QColor &fg) {
	if (label.isEmpty()) {
		return x;
	}
	const auto space = BadgeSpace(label);
	const auto badge = QRect(
		x + Scaled(3),
		top + (height - BadgeHeight()) / 2,
		space - Scaled(3),
		BadgeHeight());
	p.setPen(Qt::NoPen);
	p.setBrush(bg);
	p.drawRoundedRect(badge, BadgeHeight() / 2., BadgeHeight() / 2.);
	p.setFont(BadgeFont());
	p.setPen(fg);
	p.drawText(badge, Qt::AlignCenter, label);
	return x + space;
}

// Profile photo of a chat row, or the emoji picked instead of it.
[[nodiscard]] int AvatarSize() {
	// Follows the text size only, row spacing just moves rows apart.
	return Scaled(kRowHeight - 8 + 2 * HistoryView::TextZoom());
}

// How far the text size step stretches pictures of a fixed pixel size.
[[nodiscard]] float64 IconScale() {
	return AvatarSize() / float64(Scaled(kRowHeight - 8));
}

[[nodiscard]] int AvatarLeft(int nameLeft) {
	return nameLeft - Scaled(6) - AvatarSize();
}

// The opened chat: filled pill with an accent bar on its left edge.
void PaintSelection(QPainter &p, QRect pill) {
	const auto radius = Scaled(kPillRadius);
	const auto bar = Scaled(3);
	p.setPen(Qt::NoPen);
	p.setBrush(st::dialogsBgActive);
	p.drawRoundedRect(pill, radius, radius);
	p.setBrush(st::windowActiveTextFg);
	p.drawRoundedRect(
		QRect(pill.x(), pill.y() + Scaled(6), bar, pill.height() - Scaled(12)),
		bar / 2.,
		bar / 2.);
}

// Points right when closed (open == 0), down when open (open == 1).
void PaintChevron(
		QPainter &p,
		QPointF center,
		float64 open,
		const QColor &color) {
	const auto size = Scaled(4) * IconScale();
	const auto points = std::array{
		QPointF(-size, -size / 2.),
		QPointF(0., size / 2.),
		QPointF(size, -size / 2.),
	};
	p.save();
	p.setPen(QPen(
		color,
		Scaled(16) / 10.,
		Qt::SolidLine,
		Qt::RoundCap,
		Qt::RoundJoin));
	p.translate(center);
	p.rotate((open - 1.) * 90.);
	p.drawPolyline(points.data(), int(points.size()));
	p.restore();
}

// Icons a folder section can be marked with, picked from its header.
const auto kIcons = QStringList{
	u"📁"_q, u"💼"_q, u"🏠"_q, u"🤖"_q, u"📌"_q, u"⭐"_q,
	u"📢"_q, u"💬"_q, u"🔔"_q, u"🗂"_q, u"✅"_q, u"🔒"_q,
};

[[nodiscard]] QString ExpandKey(FilterId filterId, PeerId peerId) {
	return u"x:%1:%2"_q.arg(filterId).arg(peerId.value);
}

[[nodiscard]] QString OrderPrefix(PeerId peerId) {
	return u"r:%1="_q.arg(peerId.value);
}

[[nodiscard]] QString SectionKey(FilterId filterId, const char *kind) {
	return u"%1:%2"_q.arg(kind).arg(filterId);
}

struct ViewOptions {
	bool folderTabs = false;
	bool topicTabs = false;
};

[[nodiscard]] QString ViewOptionsPath() {
	return cWorkingDir() + u"tdata/kk_view_options"_q;
}

// Two flags as "0"/"1", both strips are hidden until switched on.
[[nodiscard]] ViewOptions &CurrentViewOptions() {
	static auto result = [] {
		auto file = QFile(ViewOptionsPath());
		const auto bytes = file.open(QIODevice::ReadOnly)
			? file.readAll()
			: QByteArray();
		return ViewOptions{
			.folderTabs = (bytes.size() > 0) && (bytes[0] == '1'),
			.topicTabs = (bytes.size() > 1) && (bytes[1] == '1'),
		};
	}();
	return result;
}

[[nodiscard]] rpl::event_stream<> &ViewOptionsStream() {
	static auto result = rpl::event_stream<>();
	return result;
}

void SaveViewOptions() {
	const auto &options = CurrentViewOptions();
	auto file = QFile(ViewOptionsPath());
	if (file.open(QIODevice::WriteOnly)) {
		const char bytes[] = {
			options.folderTabs ? '1' : '0',
			options.topicTabs ? '1' : '0',
		};
		file.write(bytes, sizeof(bytes));
	}
	ViewOptionsStream().fire({});
}

// Something typed there and not sent yet.
[[nodiscard]] bool HasDraft(not_null<Data::Thread*> thread) {
	const auto history = thread->owningHistory();
	const auto rootId = thread->topicRootId();
	return !Data::DraftIsNull(history->cloudDraft(rootId, PeerId()))
		|| !Data::DraftIsNull(history->localDraft(rootId, PeerId()));
}

} // namespace

bool FolderTabsShown() {
	return CurrentViewOptions().folderTabs;
}

bool TopicTabsShown() {
	return CurrentViewOptions().topicTabs;
}

void SetFolderTabsShown(bool shown) {
	CurrentViewOptions().folderTabs = shown;
	SaveViewOptions();
}

void SetTopicTabsShown(bool shown) {
	CurrentViewOptions().topicTabs = shown;
	SaveViewOptions();
}

rpl::producer<> ViewOptionsChanges() {
	return ViewOptionsStream().events();
}

TreeWidget::TreeWidget(
	QWidget *parent,
	not_null<Window::SessionController*> controller)
: Ui::RpWidget(parent)
, _controller(controller)
, _host(parent) {
	setMouseTracking(true);
	_collapsed = _controller->session().settings().treeCollapsed();
	if (isCollapsed(kPinUnreadKey) && !isCollapsed(kUnreadTabKey)) {
		_collapsed.push_back(kUnreadTabKey);
	} else if (isCollapsed(kPinAllKey)) {
		_collapsed.removeAll(kUnreadTabKey);
	}
	_tabs = Ui::CreateChild<Ui::RpWidget>(_host);
	_tabs->setContextMenuPolicy(Qt::PreventContextMenu);
	_tabs->setCursor(style::cur_pointer);
	_tabs->hide();
	_tabs->paintRequest() | rpl::on_next([=] {
		paintTabs();
	}, lifetime());
	_tabs->events() | rpl::on_next([=](not_null<QEvent*> e) {
		if (e->type() == QEvent::MouseButtonPress) {
			const auto mouse = static_cast<QMouseEvent*>(e.get());
			const auto unread = (mouse->pos().x() >= _tabs->width() / 2);
			if (mouse->button() == Qt::LeftButton) {
				clearQuery(); // A tab shows its whole list.
				setUnreadTab(unread);
			} else if (mouse->button() == Qt::RightButton) {
				openTabsMenu(unread, mouse->globalPos());
			}
		}
	}, lifetime());
	setupFilter();
	HistoryView::TypographyChanges(
	) | rpl::on_next([=] {
		rebuild();
	}, lifetime());
	rebuild();
	requestOwnBots();
	_controller->activeChatEntryValue(
	) | rpl::on_next([=](const RowDescriptor &row) {
		const auto thread = row.key.thread();
		const auto was = _active.get();
		if (thread == was) {
			return;
		}
		// A bot may have just been created there.
		const auto left = was ? was->asHistory() : nullptr;
		if (left && left->peer->id == peerFromUser(UserId(kBotFatherId))) {
			requestOwnBots();
		}
		_active = base::make_weak(thread);
		rebuild(); // The unread tab keeps the opened topic.
		selectActive();
	}, lifetime());
	_autoScroll.setCallback([=] {
		_scrollRequests.fire(_scrollDirection * (RowHeight() / 3));
		updateDrag(mapFromGlobal(QCursor::pos()));
	});
	// Photos arrive after the row was first painted, and may change later.
	rpl::merge(
		_controller->session().downloaderTaskFinished(),
		_controller->session().changes().peerUpdates(
			Data::PeerUpdate::Flag::Photo) | rpl::to_empty
	) | rpl::on_next([=] {
		update();
	}, lifetime());
}

TreeWidget::~TreeWidget() = default;

void TreeWidget::setupFilter() {
	_filterBar = Ui::CreateChild<Ui::RpWidget>(_host);
	_filterBar->paintRequest() | rpl::on_next([=] {
		QPainter(_filterBar).fillRect(_filterBar->rect(), st::dialogsBg);
	}, lifetime());
	_filter = Ui::CreateChild<Ui::InputField>(
		_filterBar,
		st::dialogsTreeFilter,
		rpl::single(u"목록에서 거르기"_q));
	_cancelFilter = Ui::CreateChild<Ui::CrossButton>(
		_filterBar,
		st::dialogsTreeCancelSearch);
	_cancelFilter->setClickedCallback([=] {
		clearQuery();
		_filter->setFocus();
	});
	_filterInput = _filter->rawTextEdit().get();
	_filterInput->installEventFilter(this);
	_filter->changes() | rpl::on_next([=] {
		crl::on_main(this, [=] { applyQuery(); });
	}, lifetime());
}

void TreeWidget::applyQuery() {
	auto text = _filter->getLastText();
	if (!_preedit.isEmpty()) {
		// Korean is searched while its last syllable is still composed.
		const auto at = _filter->rawTextEdit()->textCursor().position();
		text.insert(std::clamp(at, 0, int(text.size())), _preedit);
	}
	_cancelFilter->toggle(!text.isEmpty(), anim::type::normal);
	const auto query = text.trimmed();
	if (query == _query) {
		return;
	}
	_query = query;
	_slide.stop();
	_selectedId = LineId();
	rebuild();
	if (!_query.isEmpty()) {
		// Enter opens the first match.
		for (auto i = 0; i != int(_lines.size()); ++i) {
			if (_lines[i].kind != Kind::Section && !_lines[i].expandable) {
				setSelected(i);
				break;
			}
		}
	}
	_glide.stop();
	_scrollRequests.fire(-QWIDGETSIZE_MAX);
}

void TreeWidget::clearQuery() {
	if (_filter->rawTextEdit()->hasFocus()) {
		QGuiApplication::inputMethod()->reset();
	}
	_preedit.clear();
	_filter->clear();
	applyQuery();
}

bool TreeWidget::filterKey(QKeyEvent *e) {
	switch (e->key()) {
	case Qt::Key_Escape:
		if (_filter->getLastText().isEmpty()) {
			_controller->widget()->setInnerFocus();
		} else {
			clearQuery();
		}
		return true;
	case Qt::Key_Up:
	case Qt::Key_Down: {
		moveSelection((e->key() == Qt::Key_Down) ? 1 : -1);
		const auto rect = selectedRect();
		const auto visible = visibleRegion().boundingRect();
		if (!rect.isNull() && rect.top() < visible.top()) {
			_scrollRequests.fire(rect.top() - visible.top());
		} else if (!rect.isNull() && rect.bottom() > visible.bottom()) {
			_scrollRequests.fire(rect.bottom() - visible.bottom());
		}
		return true;
	}
	case Qt::Key_Return:
	case Qt::Key_Enter:
		if (!_query.isEmpty()
			&& _selected >= 0
			&& _lines[_selected].kind != Kind::Section
			&& !_lines[_selected].expandable) {
			openLine(_selected);
			clearQuery();
		}
		return true;
	default:
		return false;
	}
}

// A chat stays with all its topics, or with just the topics that match.
void TreeWidget::keepMatching() {
	const auto matches = [&](const Line &line) {
		return line.text.contains(_query, Qt::CaseInsensitive);
	};
	auto result = std::vector<Line>();
	auto headers = std::vector<Line>(); // Waiting for a row to stay.
	const auto count = int(_lines.size());
	for (auto i = 0; i != count;) {
		const auto &line = _lines[i++];
		if (line.kind == Kind::Section) {
			while (!headers.empty() && headers.back().depth >= line.depth) {
				headers.pop_back();
			}
			headers.push_back(line);
			continue;
		}
		const auto whole = matches(line);
		auto topics = std::vector<Line>();
		for (; i != count && _lines[i].kind == Kind::Topic; ++i) {
			if (whole || matches(_lines[i])) {
				topics.push_back(_lines[i]);
			}
		}
		if (whole || !topics.empty()) {
			result.insert(end(result), begin(headers), end(headers));
			headers.clear();
			result.push_back(line);
			result.insert(end(result), begin(topics), end(topics));
		}
	}
	_lines = std::move(result);
}

int TreeWidget::headerHeight() const {
	return _tabsHeight + FilterHeight();
}

TreeWidget::LineId TreeWidget::IdOf(const Line &line) {
	return { line.filterId, line.key, line.thread.get() };
}

// Inset from the column edges, a topic cell only from its neighbors.
QRect TreeWidget::PillRect(const Line &line, int top) {
	const auto skip = Scaled((line.kind == Kind::Topic) ? 1 : kPillSkip);
	return QRect(line.left, top, line.width, RowHeight()).marginsRemoved(
		{ skip, Scaled(1), skip, Scaled(1) });
}

std::pair<QString, QString> TreeWidget::BadgeLabels(const Line &line) {
	return {
		(line.mention
			? u"@"_q
			: (line.unread > 0)
			? QString::number(line.unread)
			: QString()),
		(line.quiet > 0) ? QString::number(line.quiet) : QString(),
	};
}

void TreeWidget::placeLines() {
	// Short names stand three in a row, long ones two and may be cut.
	auto bottom = headerHeight();
	auto used = 0; // Sixths of the topic row.
	for (auto &line : _lines) {
		if (line.kind != Kind::Topic) {
			if (used) {
				bottom += RowHeight();
				used = 0;
			}
			if (line.kind == Kind::Section
				&& !line.depth
				&& bottom > headerHeight()) {
				bottom += Scaled(kSectionGap);
			}
			line.top = bottom;
			line.left = 0;
			line.width = width();
			bottom += RowHeight();
			continue;
		}
		const auto nameLeft = Scaled(kPadding)
			+ Scaled(kIconWidth)
			+ (indentDepth(line) + 1) * Scaled(kIndent)
			- st::defaultForumTopicIcon.size
			- 2;
		const auto left = AvatarLeft(nameLeft) - Scaled(4);
		const auto available = std::max(
			width() - Scaled(kTopicRightMargin) - left,
			1);
		const auto sixth = available / float64(kRowSixths);
		const auto thirds = available
			>= 3 * Scaled(kTopicCellWidth + 4 * HistoryView::TextZoom());
		const auto &[loud, quiet] = BadgeLabels(line);
		const auto &font = (line.unread > 0 || line.quiet > 0)
			? st::semiboldFont
			: st::dialogsTextFont;
		const auto needed = Scaled(4)
			+ AvatarSize()
			+ Scaled(3)
			+ Zoomed(font)->width(line.text)
			+ BadgeSpace(loud)
			+ BadgeSpace(quiet)
			+ Scaled(1);
		const auto span = (thirds && needed <= int(2 * sixth)) ? 2 : 3;
		if (used + span > kRowSixths) {
			bottom += RowHeight();
			used = 0;
		}
		line.top = bottom;
		line.left = left + int(used * sixth);
		line.width = int((used + span) * sixth) - int(used * sixth);
		used += span;
	}
	if (used) {
		bottom += RowHeight();
	}
	const auto viewport = parentWidget() ? parentWidget()->height() : 0;
	// Fill the whole scroll viewport, so the space below rows is not black.
	resize(width(), std::max(bottom, viewport));
}

float64 TreeWidget::hoverValue(const LineId &id) const {
	const auto target = (id == _hovered) ? 1. : 0.;
	const auto i = _hoverFades.find(id);
	return (i != end(_hoverFades)) ? i->second.value(target) : target;
}

void TreeWidget::setHovered(int index) {
	if (!_dragging) {
		setCursor((index >= 0) ? style::cur_pointer : style::cur_default);
	}
	const auto id = (index >= 0) ? IdOf(_lines[index]) : LineId();
	if (id == _hovered) {
		return;
	}
	const auto fade = [&](const LineId &target, float64 from, float64 to) {
		if (target == LineId()) {
			return;
		}
		auto &animation = _hoverFades[target];
		animation.start(
			[=] { update(); },
			animation.value(from),
			to,
			kHoverDuration);
	};
	fade(_hovered, 1., 0.);
	fade(id, 0., 1.);
	_hovered = id;
	update();
}

void TreeWidget::startRipple(int index, QPoint position) {
	const auto pill = PillRect(_lines[index], _lines[index].top);
	if (pill.isEmpty()) {
		return;
	}
	_rippleId = IdOf(_lines[index]);
	_ripple = std::make_unique<Ui::RippleAnimation>(
		st::dialogsRipple,
		Ui::RippleAnimation::RoundRectMask(pill.size(), Scaled(kPillRadius)),
		[=] { update(); });
	_ripple->add(position - pill.topLeft());
}

void TreeWidget::stopRipple() {
	if (_ripple) {
		_ripple->lastStop();
	}
}

// The server knows which bots this account owns, with or without a chat.
void TreeWidget::requestOwnBots() {
	_controller->session().api().request(MTPbots_GetAdminedBots(
	)).done(crl::guard(this, [=](const MTPVector<MTPUser> &result) {
		_ownBots.clear();
		for (const auto &user : result.v) {
			const auto bot = _controller->session().data().processUser(user);
			if (bot->isBot()) {
				_ownBots.push_back(bot->id);
			}
		}
		rebuild();
	})).send();
}

void TreeWidget::moveToFolder(
		not_null<History*> history,
		FilterId from,
		FilterId to) {
	const auto validator = ChooseFilterValidator(history);
	const auto limitReached = [&](FilterId filterId, bool adding) {
		const auto limit = validator.limitReached(filterId, adding);
		if (limit.reached) {
			_controller->show(Box(
				FilterChatsLimitBox,
				&_controller->session(),
				limit.count,
				adding));
		}
		return limit.reached;
	};
	auto added = FilterId(0);
	if (validator.canAdd(to)) {
		if (limitReached(to, true)) {
			return;
		}
		validator.add(to);
		added = to;
	}
	// Never take the chat out of its folder unless the new one really has it.
	const auto contains = [&](FilterId id) {
		const auto &list = _controller->session().data().chatsFilters().list();
		const auto i = ranges::find(list, id, &Data::ChatFilter::id);
		return (i != end(list)) && i->contains(history);
	};
	if (!contains(to)) {
		return;
	}
	auto removed = FilterId(0);
	if (from && contains(from)) {
		if (!validator.canRemove(from)) {
			_controller->showToast(
				u"원래 폴더에서는 뺄 수 없어 새 폴더에 추가만 했습니다."_q);
			return;
		} else if (!limitReached(from, false)) {
			validator.remove(from);
			removed = from;
		}
	}
	if (added || removed) {
		offerMoveUndo(history, added, removed);
	}
}

void TreeWidget::offerMoveUndo(
		not_null<History*> history,
		FilterId added,
		FilterId removed) {
	const auto &list = _controller->session().data().chatsFilters().list();
	const auto i = ranges::find(
		list,
		added ? added : removed,
		&Data::ChatFilter::id);
	if (i == end(list)) {
		return;
	}
	const auto title = i->title().text.text;
	const auto done = !added
		? u"'%1' 폴더에서 뺐어요. "_q
		: removed
		? u"'%1' 폴더로 옮겼어요. "_q
		: u"'%1' 폴더에 넣었어요. "_q;
	const auto toast = std::make_shared<base::weak_ptr<Ui::Toast::Instance>>();
	const auto undo = [=] {
		const auto validator = ChooseFilterValidator(history);
		if (removed && validator.canAdd(removed)) {
			validator.add(removed);
		}
		if (added && validator.canRemove(added)) {
			validator.remove(added);
		}
	};
	auto text = tr::marked(done.arg(title));
	text.append(tr::link(tr::semibold(u"되돌리기"_q)));
	*toast = _controller->showToast({
		.text = std::move(text),
		.filter = crl::guard(this, [=](
				const ClickHandlerPtr &,
				Qt::MouseButton button) {
			const auto strong = toast->get();
			if (button != Qt::LeftButton || !strong) {
				return false;
			}
			strong->hideAnimated();
			*toast = nullptr;
			undo();
			return true;
		}),
		.duration = 6 * crl::time(1000),
	});
}

void TreeWidget::setFilter(FilterId filterId) {
	if (_filterId != filterId) {
		_filterId = filterId;
		_slide.stop();
		rebuild();
	}
}

bool TreeWidget::isCollapsed(const QString &key) const {
	return _collapsed.contains(key);
}

void TreeWidget::AddCounts(Line &to, not_null<History*> history) {
	const auto badges = history->chatListBadgesState();
	auto unread = badges.unreadMuted ? 0 : badges.unreadCounter;
	auto quiet = badges.unreadMuted ? badges.unreadCounter : 0;
	if (const auto forum = history->peer->forum()) {
		// Telegram's own number counts topics, ours adds up messages.
		const auto state = forum->topicsList()->unreadState();
		unread = std::max(state.messages - state.messagesMuted, 0);
		quiet = state.messagesMuted;
	}
	to.unread += unread;
	to.quiet += quiet;
	to.mention = to.mention || badges.mention;
}

void TreeWidget::setUnreadTab(bool shown) {
	if (shown == isCollapsed(kUnreadTabKey)) {
		return;
	} else if (shown) {
		_collapsed.push_back(kUnreadTabKey);
	} else {
		_collapsed.removeAll(kUnreadTabKey);
	}
	saveState();
	_slide.stop();
	_glide.stop();
	rebuild();
	_scrollRequests.fire(-QWIDGETSIZE_MAX); // Each tab starts at its top.
}

void TreeWidget::openTabsMenu(bool unread, QPoint globalPosition) {
	const auto pinned = isCollapsed(unread ? kPinUnreadKey : kPinAllKey);
	_menu = nullptr;
	_menu = base::make_unique_q<Ui::PopupMenu>(
		this,
		st::popupMenuExpandedSeparator);
	const auto addAction = Ui::Menu::CreateAddActionCallback(_menu);
	addAction(
		pinned ? u"고정 해제"_q : u"기본 탭으로 고정"_q,
		[=] { pinTab(unread, !pinned); },
		pinned ? &st::menuIconUnpin : &st::menuIconPin);
	if (unread && _unreadFolder) {
		addMarkReadAction(_unreadFolder, false, addAction);
	}
	_menu->popup(globalPosition);
}

void TreeWidget::pinTab(bool unread, bool pin) {
	_collapsed.removeAll(kPinAllKey);
	_collapsed.removeAll(kPinUnreadKey);
	if (pin) {
		_collapsed.push_back(unread ? kPinUnreadKey : kPinAllKey);
	}
	saveState();
	if (pin) {
		setUnreadTab(unread);
	}
	_tabs->update();
}

void TreeWidget::paintTabs() {
	auto p = Painter(_tabs);
	auto hq = PainterHighQualityEnabler(p);
	p.fillRect(_tabs->rect(), st::dialogsBg);
	const auto track = _tabs->rect().marginsRemoved(
		{ Scaled(kTabsSkip), Scaled(4), Scaled(kTabsSkip), Scaled(4) });
	const auto radius = Scaled(kPillRadius);
	p.setPen(Qt::NoPen);
	p.setBrush(st::dialogsBgOver);
	p.drawRoundedRect(track, radius, radius);

	const auto font = Zoomed(st::semiboldFont);
	const auto half = track.width() / 2;
	for (const auto unread : { false, true }) {
		const auto rect = QRect(
			track.x() + (unread ? half : 0),
			track.y(),
			unread ? (track.width() - half) : half,
			track.height());
		const auto on = (unread == _unreadTab);
		if (on) {
			p.setPen(Qt::NoPen);
			p.setBrush(st::dialogsBgActive);
			p.drawRoundedRect(rect, radius, radius);
		}
		const auto pin = isCollapsed(unread ? kPinUnreadKey : kPinAllKey)
			? u"📌 "_q
			: QString();
		const auto text = pin + (unread ? u"안 읽음"_q : u"전체"_q);
		const auto loud = !unread
			? QString()
			: _tabCounts.mention
			? u"@"_q
			: (_tabCounts.unread > 0)
			? QString::number(_tabCounts.unread)
			: QString();
		const auto quiet = (unread && _tabCounts.quiet > 0)
			? QString::number(_tabCounts.quiet)
			: QString();
		const auto full = font->width(text)
			+ BadgeSpace(loud)
			+ BadgeSpace(quiet);
		auto x = rect.x() + std::max((rect.width() - full) / 2, 0);
		const auto fg = on
			? st::dialogsNameFgActive->c
			: st::dialogsTextFg->c;
		p.setFont(font);
		p.setPen(fg);
		p.drawText(
			QRect(x, rect.y(), font->width(text), rect.height()),
			Qt::AlignLeft | Qt::AlignVCenter,
			text);
		x += font->width(text);
		auto faint = fg;
		faint.setAlphaF(0.18);
		x = PaintBadge(
			p,
			x,
			rect.y(),
			rect.height(),
			loud,
			st::attentionButtonFg->c,
			st::dialogsUnreadFg->c);
		PaintBadge(p, x, rect.y(), rect.height(), quiet, faint, fg);
	}
}

bool TreeWidget::showsOnlyUnread(FilterId filterId) const {
	const auto &list = _controller->session().data().chatsFilters().list();
	const auto i = ranges::find(list, filterId, &Data::ChatFilter::id);
	return filterId
		&& (i != end(list))
		&& (i->flags() & Data::ChatFilter::Flag::NoRead);
}

void TreeWidget::toggleCollapsed(QString key) {
	if (!_query.isEmpty()) {
		return; // Everything is unfolded while filtering.
	}
	if (_collapsed.contains(key)) {
		_collapsed.removeAll(key);
	} else {
		_collapsed.push_back(key);
	}
	saveState();
	if (key.startsWith(u"m:"_q)) {
		requestOwnBots();
	}
	rebuildSliding(key);
}

// Rows glide from their old place; "toggled" also turns that row's chevron.
void TreeWidget::rebuildSliding(const QString &toggled) {
	auto from = std::map<LineId, int>();
	for (const auto &line : _lines) {
		from.emplace(IdOf(line), line.top);
	}
	rebuild();
	_slideFrom = std::move(from);
	_slideKey = toggled;
	_slide.start(
		[=] { update(); },
		0.,
		1.,
		kSlideDuration,
		anim::easeOutCubic);
}

void TreeWidget::saveState() {
	_controller->session().settings().setTreeCollapsed(_collapsed);
	_controller->session().saveSettingsDelayed();
}

QString TreeWidget::iconOf(const QString &key) const {
	const auto prefix = u"i:%1="_q.arg(key);
	for (const auto &entry : _collapsed) {
		if (entry.startsWith(prefix)) {
			return entry.mid(prefix.size());
		}
	}
	return QString();
}

void TreeWidget::setIcon(const QString &key, const QString &icon) {
	const auto prefix = u"i:%1="_q.arg(key);
	_collapsed.removeIf([&](const QString &entry) {
		return entry.startsWith(prefix);
	});
	if (!icon.isEmpty()) {
		_collapsed.push_back(prefix + icon);
	}
	saveState();
	rebuild();
}

void TreeWidget::openIconMenu(const QString &key) {
	_menu = nullptr;
	_menu = base::make_unique_q<Ui::PopupMenu>(
		this,
		st::popupMenuExpandedSeparator);
	const auto addAction = Ui::Menu::CreateAddActionCallback(_menu);
	for (const auto &icon : kIcons) {
		addAction(icon, [=] { setIcon(key, icon); }, nullptr);
	}
	addAction(u"✕"_q, [=] { setIcon(key, QString()); }, nullptr);
	_menu->popup(QCursor::pos());
}

std::vector<MsgId> TreeWidget::topicOrder(PeerId peerId) const {
	const auto prefix = OrderPrefix(peerId);
	auto result = std::vector<MsgId>();
	for (const auto &entry : _collapsed) {
		if (entry.startsWith(prefix)) {
			for (const auto &id : entry.mid(prefix.size()).split(u',')) {
				result.push_back(MsgId(id.toLongLong()));
			}
		}
	}
	return result;
}

void TreeWidget::setTopicOrder(
		PeerId peerId,
		const std::vector<MsgId> &order) {
	const auto prefix = OrderPrefix(peerId);
	_collapsed.removeIf([&](const QString &entry) {
		return entry.startsWith(prefix);
	});
	if (!order.empty()) {
		auto ids = QStringList();
		for (const auto &id : order) {
			ids.push_back(QString::number(id.bare));
		}
		_collapsed.push_back(prefix + ids.join(u','));
	}
	saveState();
	rebuildSliding(QString());
}

void TreeWidget::updateTopicDrop(QPoint position) {
	_dropTopic = {};
	const auto dragged = _dragTopic.get();
	const auto index = lineIndexAt(position);
	if (!dragged
		|| index < 0
		|| !visibleRegion().contains(position)
		|| !_query.isEmpty() // Hidden topics would lose their place.
		|| showsOnlyUnread(_dragFrom)) {
		return;
	}
	// Only a sibling of the same forum can take the dropped topic.
	const auto &line = _lines[index];
	const auto over = line.thread.get();
	const auto topic = over ? over->asTopic() : nullptr;
	if (topic
		&& over != dragged
		&& line.filterId == _dragFrom
		&& topic->history() == dragged->asTopic()->history()) {
		_dropTopic = line.thread;
		_dropAfter = ((position.x() - line.left) * 2 > line.width);
	}
}

void TreeWidget::moveTopic(
		not_null<Data::ForumTopic*> moved,
		not_null<Data::ForumTopic*> target,
		bool after) {
	const auto history = moved->history();
	auto order = std::vector<MsgId>();
	for (const auto &line : _lines) {
		const auto thread = line.thread.get();
		const auto topic = thread ? thread->asTopic() : nullptr;
		if (!topic
			|| topic == moved
			|| line.filterId != _dragFrom
			|| topic->history() != history) {
			continue;
		}
		if (topic == target && !after) {
			order.push_back(moved->rootId());
		}
		order.push_back(topic->rootId());
		if (topic == target && after) {
			order.push_back(moved->rootId());
		}
	}
	if (ranges::contains(order, moved->rootId())) {
		setTopicOrder(history->peer->id, order);
	}
}

void TreeWidget::loadTopics(not_null<PeerData*> peer) {
	const auto forum = peer->forum();
	if (_watchedForums.emplace(peer->id).second) {
		forum->chatsListChanges() | rpl::on_next([=] {
			crl::on_main(this, [=] { rebuildSliding(QString()); });
		}, lifetime());
	}
	forum->requestTopics(); // Does nothing once loaded or while loading.
}

void TreeWidget::rebuild() {
	auto &data = _controller->session().data();
	auto &filters = data.chatsFilters();

	// The first folder of unread chats gets its own tab.
	auto unreadFolder = FilterId(0);
	for (const auto &filter : filters.list()) {
		if (!unreadFolder && showsOnlyUnread(filter.id())) {
			unreadFolder = filter.id();
		}
	}
	_unreadFolder = unreadFolder;
	const auto tabbed = !_filterId && unreadFolder;
	const auto filtering = !_query.isEmpty();
	// Typed text is looked for in everything, not only in unread chats.
	_unreadTab = tabbed && !filtering && isCollapsed(kUnreadTabKey);
	_shownFilterId = _unreadTab ? unreadFolder : _filterId;
	_tabsHeight = tabbed ? (RowHeight() + Scaled(10)) : 0;

	// Each folder is one section; "all chats" shows every folder.
	auto folders = std::vector<FilterId>();
	if (_shownFilterId) {
		folders.push_back(_shownFilterId);
	} else {
		for (const auto &filter : filters.list()) {
			if (!tabbed || filter.id() != unreadFolder) {
				folders.push_back(filter.id());
			}
		}
		// "All chats" goes last and keeps only what no folder holds.
		std::stable_partition(begin(folders), end(folders), [](FilterId id) {
			return id != 0;
		});
	}
	_tabCounts = Line();
	if (tabbed) {
		for (const auto row : filters.chatsList(unreadFolder)->indexed()->all()) {
			if (const auto history = row->key().entry()->asHistory()) {
				AddCounts(_tabCounts, history);
			}
		}
	}

	_lines.clear();
	const auto addChat = [&](
			not_null<History*> history,
			FilterId filterId,
			std::vector<Line> &target) {
		const auto peer = history->peer;
		auto counts = Line();
		AddCounts(counts, history);
		auto line = Line{
			.kind = Kind::Chat,
			.depth = 1,
			.text = (peer->isSelf()
				? tr::lng_saved_messages(tr::now)
				: peer->name()),
			.filterId = filterId,
			.unread = counts.unread,
			.quiet = counts.quiet,
			.mention = counts.mention,
			.thread = base::make_weak(history),
		};
		if (peer->isForum()) {
			line.key = ExpandKey(filterId, peer->id);
			line.expandable = true;
			line.expanded = filtering || isCollapsed(line.key);
		}
		line.iconKey = u"c:%1"_q.arg(peer->id.value);
		target.push_back(line);

		// Forum topics: shown under the chat only when it is expanded.
		if (line.expandable && line.expanded) {
			loadTopics(peer);
			auto topics = std::vector<Data::ForumTopic*>();
			for (const auto topicRow : peer->forum()->topicsList()->indexed()->all()) {
				if (const auto topic = topicRow->key().topic()) {
					topics.push_back(topic);
				}
			}
			if (const auto order = topicOrder(peer->id); !order.empty()) {
				// Hand-placed topics first, new ones keep their order after.
				ranges::stable_sort(topics, ranges::less(), [&](
						Data::ForumTopic *topic) {
					return ranges::find(order, topic->rootId()) - begin(order);
				});
			}
			const auto onlyUnread = showsOnlyUnread(filterId);
			for (const auto topic : topics) {
				const auto state = topic->chatListBadgesState();
				auto row = Line{
					.kind = Kind::Topic,
					.depth = 4,
					.text = topic->title(),
					.filterId = filterId,
					.unread = state.unreadMuted ? 0 : state.unreadCounter,
					.quiet = state.unreadMuted ? state.unreadCounter : 0,
					.mention = state.mention,
					.thread = base::make_weak(topic),
				};
				// The opened topic stays while being read.
				if (!onlyUnread
					|| state.unread
					|| state.unreadCounter
					|| state.mention
					|| topic == _active.get()) {
					target.push_back(std::move(row));
				}
			}
		}
	};

	// The one bot folder: named "bot", else the first folder holding only bots.
	const auto botFolder = [&] {
		auto onlyBots = FilterId(0);
		for (const auto &filter : filters.list()) {
			const auto id = filter.id();
			if (!id) {
				continue;
			}
			const auto title = filter.title().text.text.trimmed().toLower();
			if (title == u"bot"_q || title == u"bots"_q || title == u"봇"_q) {
				return id;
			}
			const auto &rows = filters.chatsList(id)->indexed()->all();
			auto count = 0;
			auto bots = 0;
			for (const auto row : rows) {
				if (const auto history = row->key().entry()->asHistory()) {
					++count;
					bots += history->peer->isBot() ? 1 : 0;
				}
			}
			if (!onlyBots && count && count == bots) {
				onlyBots = id;
			}
		}
		return onlyBots;
	}();
	// Unread of the chats inside, topics are already in their chat's numbers.
	const auto setTotals = [](Line &header, const std::vector<Line> &lines) {
		for (const auto &line : lines) {
			if (line.kind == Kind::Chat) {
				header.mention = header.mention || line.mention;
				header.unread += line.unread;
				header.quiet += line.quiet;
			}
		}
	};
	const auto addGroup = [&](
			FilterId filterId,
			const char *kind,
			const QString &title,
			const std::vector<Line> &lines) {
		if (lines.empty()) {
			return;
		}
		const auto key = SectionKey(filterId, kind);
		const auto collapsed = !filtering && isCollapsed(key);
		_lines.push_back({
			.kind = Kind::Section,
			.depth = 1,
			.text = title,
			.key = key,
			.filterId = filterId,
			.expandable = true,
			.expanded = !collapsed,
		});
		setTotals(_lines.back(), lines);
		if (!collapsed) {
			_lines.insert(end(_lines), begin(lines), end(lines));
		}
	};

	auto placed = std::set<PeerId>(); // Chats some folder already shows.
	for (const auto filterId : folders) {
		const auto leftovers = !filterId
			&& !_shownFilterId
			&& (folders.size() > 1);
		const auto folderTitle = [&] {
			for (const auto &filter : filters.list()) {
				if (filter.id() == filterId) {
					const auto title = filter.title().text.text;
					return title.isEmpty()
						? tr::lng_filters_all(tr::now)
						: title;
				}
			}
			return tr::lng_filters_all(tr::now);
		}();
		const auto folderKey = SectionKey(filterId, "f");
		// A folder opened from its tab shows its chats right away, no header.
		const auto header = int(_lines.size());
		const auto folderCollapsed = !_shownFilterId
			&& !filtering
			&& isCollapsed(folderKey);
		if (!_shownFilterId) {
			_lines.push_back({
				.kind = Kind::Section,
				.depth = 0,
				.text = leftovers ? u"그 외 대화"_q : folderTitle,
				.key = folderKey,
				.filterId = filterId,
				.expandable = true,
				.expanded = !folderCollapsed,
			});
		}

		// Chats of this folder, split into bot and non-bot groups.
		// "All chats" is the main list, no folder list is kept for it.
		const auto &rows = (filterId
			? filters.chatsList(filterId)
			: data.chatsList(nullptr))->indexed()->all();
		auto chats = std::vector<Line>();
		auto bots = std::vector<Line>();
		const auto isBotFolder = (filterId && filterId == botFolder);
		for (const auto row : rows) {
			if (const auto history = row->key().entry()->asHistory()) {
				const auto bot = history->peer->isBot();
				if ((leftovers && placed.contains(history->peer->id))
					|| (isBotFolder
						&& bot
						&& ranges::contains(_ownBots, history->peer->id))) {
					continue;
				}
				if (filterId) {
					placed.emplace(history->peer->id);
				}
				addChat(history, filterId, bot ? bots : chats);
			}
		}
		if (leftovers && chats.empty() && bots.empty()) {
			_lines.erase(begin(_lines) + header, end(_lines));
			continue;
		}
		for (const auto &line : chats) {
			_lines.push_back(line);
		}
		auto own = std::vector<Line>();
		if (isBotFolder) {
			// Every owned bot sits here, even one not added to the folder.
			for (const auto &id : _ownBots) {
				const auto history = data.history(id);
				const auto user = history->peer->asUser();
				if (!user || !user->isInaccessible()) { // Deleted ones go.
					placed.emplace(id);
					addChat(history, filterId, own);
				}
			}
			addGroup(filterId, "m", u"내 봇"_q, own);
			addGroup(filterId, "o", u"외부 봇"_q, bots);
		} else if (chats.empty()) {
			// A folder of bots only needs no BOT sub-section.
			_lines.insert(end(_lines), begin(bots), end(bots));
		} else {
			addGroup(filterId, "b", u"BOT"_q, bots);
		}
		if (!_shownFilterId) {
			auto inside = chats;
			inside.insert(end(inside), begin(own), end(own));
			inside.insert(end(inside), begin(bots), end(bots));
			setTotals(_lines[header], inside);
			if (folderCollapsed) {
				_lines.erase(begin(_lines) + header + 1, end(_lines));
			}
		}
	}
	// Archived chats are in no folder list, folded until asked for.
	const auto archive = data.folderLoaded(Data::Folder::kId);
	if (!_shownFilterId
		&& archive
		&& !archive->chatsList()->indexed()->empty()) {
		const auto expanded = filtering || isCollapsed(kArchiveKey);
		auto archived = std::vector<Line>();
		for (const auto row : archive->chatsList()->indexed()->all()) {
			if (const auto history = row->key().entry()->asHistory()) {
				addChat(history, FilterId(0), archived);
			}
		}
		_lines.push_back({
			.kind = Kind::Section,
			.depth = 0,
			.text = tr::lng_archived_name(tr::now),
			.key = kArchiveKey,
			.expandable = true,
			.expanded = expanded,
		});
		setTotals(_lines.back(), archived);
		if (expanded) {
			_lines.insert(end(_lines), begin(archived), end(archived));
			if (!archive->chatsList()->loaded()) {
				_controller->session().api().requestDialogs(archive);
			}
		}
	}
	if (filtering) {
		keepMatching();
	}
	placeLines();
	const auto selected = ranges::find(_lines, _selectedId, &TreeWidget::IdOf);
	_selected = (selected != end(_lines))
		? int(selected - begin(_lines))
		: -1;
	if (_selected < 0) {
		_glide.stop();
		_selected = lineOf(_active.get());
		if (_selected >= 0) {
			_selectedId = IdOf(_lines[_selected]);
		}
	}
	_tabs->setVisible(_tabsHeight > 0);
	_tabs->setGeometry(0, 0, width(), _tabsHeight);
	_tabs->raise();
	_tabs->update();
	const auto skip = Scaled(kTabsSkip);
	_filterBar->setGeometry(0, _tabsHeight, width(), FilterHeight());
	_filter->setGeometry(
		skip,
		Scaled(4),
		std::max(width() - 2 * skip, 0),
		st::dialogsTreeFilter.heightMin);
	_cancelFilter->moveToRight(skip, Scaled(4));
	_filterBar->raise();
	update();
}

void TreeWidget::moveSelection(int delta) {
	if (_lines.empty()) {
		return;
	}
	const auto last = int(_lines.size()) - 1;
	setSelected((_selected < 0)
		? (delta > 0 ? 0 : last)
		: std::clamp(_selected + delta, 0, last));
}

QRect TreeWidget::glideRect() const {
	const auto to = PillRect(_lines[_selected], _lines[_selected].top);
	const auto progress = _glide.value(1.);
	return QRect(
		anim::interpolate(_glideFrom.x(), to.x(), progress),
		anim::interpolate(_glideFrom.y(), to.y(), progress),
		anim::interpolate(_glideFrom.width(), to.width(), progress),
		to.height());
}

void TreeWidget::setSelected(int index) {
	if (index == _selected) {
		return;
	}
	// Section headers are never highlighted, nothing glides to or from them.
	const auto highlighted = [&](int i) {
		return (i >= 0) && (_lines[i].kind != Kind::Section);
	};
	const auto glides = highlighted(_selected) && highlighted(index);
	if (glides) {
		_glideFrom = _glide.animating()
			? glideRect()
			: PillRect(_lines[_selected], _lines[_selected].top);
	}
	_selected = index;
	_selectedId = (index >= 0) ? IdOf(_lines[index]) : LineId();
	_glide.stop();
	if (glides) {
		_glide.start(
			[=] { update(); },
			0.,
			1.,
			kSlideDuration,
			anim::easeOutCubic);
	}
	update();
}

int TreeWidget::lineOf(const Data::Thread *thread) const {
	for (auto i = 0; thread && i != int(_lines.size()); ++i) {
		if (_lines[i].kind != Kind::Section
			&& _lines[i].thread.get() == thread) {
			return i;
		}
	}
	return -1;
}

void TreeWidget::selectActive() {
	const auto thread = _active.get();
	if (thread
		&& _selected >= 0
		&& _lines[_selected].thread.get() == thread) {
		return; // The same chat may sit in several folders.
	}
	const auto index = lineOf(thread);
	if (index >= 0) {
		setSelected(index);
	} else {
		_selected = -1;
		_selectedId = LineId();
		_glide.stop();
		update();
	}
}

bool TreeWidget::jump(int delta, bool unreadOnly, bool fromEdge) {
	const auto current = _active.get();
	auto index = fromEdge
		? ((delta > 0) ? -1 : int(_lines.size()))
		: (_selected >= 0 && _lines[_selected].thread.get() == current)
		? _selected
		: lineOf(current);
	if (index < 0) {
		// Nothing open: start before the first row, or after the last one.
		index = (delta > 0) ? -1 : int(_lines.size());
	}
	auto wrapped = false;
	while (true) {
		index += delta;
		if (index < 0 || index >= int(_lines.size())) {
			// Only the search for unread goes around the ends.
			if (!unreadOnly || std::exchange(wrapped, true)) {
				return false;
			}
			index = (delta > 0) ? -1 : int(_lines.size());
			continue;
		}
		const auto &line = _lines[index];
		const auto thread = line.thread.get();
		if (!thread || line.kind == Kind::Section) {
			continue;
		} else if (unreadOnly
			&& !line.mention
			&& !line.unread
			&& !line.quiet) {
			continue;
		} else if (line.expandable) {
			if (unreadOnly && !line.expanded) {
				// Unfold the forum and look through its topics.
				const auto was = int(_lines.size());
				toggleCollapsed(line.key);
				if (delta < 0) {
					index += int(_lines.size()) - was + 1;
				}
			}
			continue;
		} else if (thread == current && !fromEdge) {
			continue;
		}
		setSelected(index);
		_controller->showThread(
			not_null(thread),
			ShowAtUnreadMsgId,
			Window::SectionShow(Window::SectionShow::Way::ClearStack));
		return true;
	}
}

void TreeWidget::addMarkReadAction(
		FilterId filterId,
		bool archive,
		const Ui::Menu::MenuCallback &addAction) {
	using ListKind = MarkAsReadMenu::ChatListKind;
	const auto session = &_controller->session();
	if (archive) {
		if (const auto folder = session->data().folderLoaded(
				Data::Folder::kId)) {
			MarkAsReadMenu::AddChatListAction(
				_controller,
				ListKind::Archive,
				[=]() -> not_null<MainList*> { return folder->chatsList(); },
				addAction);
		}
	} else if (filterId) {
		MarkAsReadMenu::AddChatListAction(
			_controller,
			ListKind::Folder,
			[=]() -> not_null<MainList*> {
				return session->data().chatsFilters().chatsList(filterId);
			},
			addAction);
	} else {
		MarkAsReadMenu::AddAllChatsAction(
			session,
			_controller->uiShow(),
			addAction);
	}
}

void TreeWidget::openLine(int index) {
	if (index < 0 || index >= int(_lines.size())) {
		return;
	}
	const auto &line = _lines[index];
	if (line.kind == Kind::Section || line.expandable) {
		toggleCollapsed(line.key);
	} else if (const auto thread = line.thread.get()) {
		_controller->showThread(not_null(thread));
	}
}

bool TreeWidget::processKey(QKeyEvent *e) {
	if (e->modifiers() & (Qt::ControlModifier | Qt::AltModifier)) {
		return false;
	}
	switch (e->key()) {
	case Qt::Key_Left:
	case Qt::Key_Right:
		if (!_tabsHeight) {
			return false;
		}
		setUnreadTab(e->key() == Qt::Key_Right);
		return true;
	case Qt::Key_Down:
		moveSelection(1);
		return true;
	case Qt::Key_Up:
		moveSelection(-1);
		return true;
	case Qt::Key_Return:
	case Qt::Key_Enter:
		if (_selected < 0) {
			return false;
		}
		openLine(_selected);
		return true;
	default:
		return false;
	}
}

QRect TreeWidget::selectedRect() const {
	return (_selected < 0)
		? QRect()
		// Taller upwards, so scrolling to it does not leave it under the tabs.
		: QRect(
			0,
			_lines[_selected].top - headerHeight(),
			width(),
			RowHeight() + headerHeight());
}

void TreeWidget::contextMenuEvent(QContextMenuEvent *e) {
	const auto fromMouse = (e->reason() == QContextMenuEvent::Mouse);
	const auto index = fromMouse ? lineIndexAt(e->pos()) : _selected;
	if (index < 0) {
		return;
	}
	// A folder header renames its folder or marks everything in it as read.
	const auto header = (_lines[index].kind == Kind::Section)
		&& !_lines[index].depth;
	if (!header
		&& (_lines[index].kind == Kind::Section || !_lines[index].thread)) {
		return;
	}

	_menu = nullptr;
	_menu = base::make_unique_q<Ui::PopupMenu>(
		this,
		st::popupMenuExpandedSeparator);
	// The row is marked while its menu is open, the open chat stays marked.
	_menuId = IdOf(_lines[index]);
	_menu->setDestroyedCallback(crl::guard(this, [=] { update(); }));
	update();
	const auto addAction = Ui::Menu::CreateAddActionCallback(_menu);
	const auto pos = fromMouse
		? e->globalPos()
		: mapToGlobal(QPoint(
			_lines[index].left + _lines[index].width / 2,
			_lines[index].top + RowHeight()));
	if (header) {
		const auto folder = _lines[index].filterId;
		if (folder) {
			const auto controller = _controller;
			addAction(u"이름 바꾸기"_q, [=] {
				EditExistingFilter(controller, folder);
			}, &st::menuIconEdit);
		}
		addMarkReadAction(folder, _lines[index].key == kArchiveKey, addAction);
		if (!_menu->empty()) {
			_menu->popup(pos);
		}
		return;
	}
	const auto thread = _lines[index].thread.get();
	if (const auto history = thread->asHistory()
		; history && history->peer->isForum()
			&& !history->peer->isBot()
			&& history->peer->canCreateTopics()) {
		const auto controller = _controller;
		const auto peer = history->peer;
		addAction(u"새 토픽 만들기"_q, [=] {
			if (const auto forum = peer->forum()) {
				controller->show(
					Box(NewForumTopicBox, controller, forum->history()));
			}
		}, &st::menuIconDiscussion);
	}
	if (const auto history = thread->asHistory()) {
		// Telegram's own boxes, whoever may change that name.
		const auto controller = _controller;
		const auto peer = history->peer;
		const auto user = peer->asUser();
		const auto chat = peer->asChat();
		const auto channel = peer->asChannel();
		if (user && user->isContact() && !user->isSelf()) {
			addAction(u"이름 바꾸기"_q, [=] {
				controller->show(Box(EditContactBox, controller, user));
			}, &st::menuIconEdit);
		} else if ((user && user->botInfo && user->botInfo->canEditInformation)
			|| (chat && chat->canEditInformation())
			|| (channel && channel->canEditInformation())) {
			addAction(u"이름 바꾸기"_q, [=] {
				controller->showEditPeerBox(peer);
			}, &st::menuIconEdit);
		}
	}
	if (const auto topic = thread->asTopic(); topic && topic->canEdit()) {
		const auto controller = _controller;
		const auto history = topic->history();
		const auto rootId = topic->rootId();
		addAction(u"이름 바꾸기"_q, [=] {
			controller->show(
				Box(EditForumTopicBox, controller, history, rootId));
		}, &st::menuIconEdit);
	}
	if (const auto topic = thread->asTopic()) {
		const auto peerId = topic->history()->peer->id;
		if (!topicOrder(peerId).empty()) {
			addAction(u"토픽 순서 초기화"_q, [=] {
				setTopicOrder(peerId, {});
			}, &st::menuIconRestore);
		}
	}
	// Pinning belongs to the folder the row sits in, if that folder has it.
	const auto pinFolder = [&] {
		const auto history = thread->asHistory();
		const auto id = _lines[index].filterId;
		const auto &list = _controller->session().data().chatsFilters().list();
		const auto i = ranges::find(list, id, &Data::ChatFilter::id);
		return (history && id && i != end(list) && i->contains(history))
			? id
			: FilterId(0);
	}();
	Window::FillDialogsEntryMenu(
		_controller,
		Dialogs::EntryState{
			.key = Dialogs::Key(not_null(_lines[index].thread.get())),
			.section = Dialogs::EntryState::Section::ContextMenu,
			.filterId = pinFolder,
		},
		addAction);
	_menu->popup(pos);
}

int TreeWidget::indentDepth(const Line &line) const {
	return line.depth - (_shownFilterId ? 1 : 0);
}

int TreeWidget::lineIndexAt(QPoint position) const {
	const auto y = position.y();
	if (mapTo(_host, position).y() < headerHeight()) {
		return -1; // Nothing is dropped on a row hidden under the header.
	}
	auto i = std::upper_bound(begin(_lines), end(_lines), y, [](
			int value,
			const Line &line) {
		return value < line.top;
	});
	if (i == begin(_lines)) {
		return -1;
	}
	--i;
	// The gap above a folder belongs to no row.
	if (y >= i->top + RowHeight()) {
		return -1;
	}
	// Topics of one row are told apart by where they sit across it.
	const auto top = i->top;
	while (true) {
		if (i->kind != Kind::Topic
			|| (position.x() >= i->left
				&& position.x() < i->left + i->width)) {
			return int(i - begin(_lines));
		} else if (i == begin(_lines) || (i - 1)->top != top) {
			return -1;
		}
		--i;
	}
}

void TreeWidget::leaveEventHook(QEvent *e) {
	setHovered(-1);
	stopRipple();
	Ui::RpWidget::leaveEventHook(e);
}

void TreeWidget::mouseMoveEvent(QMouseEvent *e) {
	const auto index = lineIndexAt(e->pos());
	setHovered(index);
	if ((!_dragHistory && !_dragTopic) || !(e->buttons() & Qt::LeftButton)) {
		return;
	}
	if (!_dragging
		&& (e->pos() - _pressPosition).manhattanLength()
			>= QApplication::startDragDistance()) {
		_dragging = true;
		stopRipple();
		setCursor(Qt::ClosedHandCursor);
		qApp->installEventFilter(this); // Escape cancels, whatever has focus.
	}
	if (_dragging) {
		updateDrag(e->pos());
		updateAutoScroll(e->pos());
	}
}

void TreeWidget::updateDrag(QPoint position) {
	if (_dragTopic) {
		updateTopicDrop(position);
	} else {
		// Only a visible row counts: releasing outside the list cancels.
		const auto index = lineIndexAt(position);
		const auto to = (index >= 0 && visibleRegion().contains(position))
			? _lines[index].filterId
			: FilterId(0);
		_dropFilter = (to != _dragFrom) ? to : FilterId(0);
	}
	update();
}

void TreeWidget::updateAutoScroll(QPoint position) {
	const auto visible = visibleRegion().boundingRect();
	_scrollDirection = (position.x() < 0 || position.x() >= width())
		? 0
		: (position.y() < visible.top() + headerHeight() + RowHeight() / 2)
		? -1
		: (position.y() > visible.bottom() - RowHeight())
		? 1
		: 0;
	if (!_scrollDirection) {
		_autoScroll.cancel();
	} else if (!_autoScroll.isActive()) {
		_autoScroll.callEach(kAutoScrollInterval);
	}
}

void TreeWidget::stopDragging() {
	_autoScroll.cancel();
	qApp->removeEventFilter(this);
	unsetCursor();
}

void TreeWidget::cancelDrag() {
	_dragHistory = nullptr;
	_dragTopic = {};
	_dropTopic = {};
	_dropFilter = 0;
	_dragging = false;
	stopDragging();
	update();
}

bool TreeWidget::eventFilter(QObject *object, QEvent *e) {
	const auto type = e->type();
	if (_dragging
		&& (type == QEvent::KeyPress || type == QEvent::ShortcutOverride)
		&& static_cast<QKeyEvent*>(e)->key() == Qt::Key_Escape) {
		if (type == QEvent::KeyPress) {
			cancelDrag();
		}
		e->accept(); // An accepted override still delivers the key press.
		return true;
	}
	if (object == _filterInput) {
		if (type == QEvent::InputMethod) {
			_preedit = static_cast<QInputMethodEvent*>(e)->preeditString();
			crl::on_main(this, [=] { applyQuery(); });
		} else if (type == QEvent::KeyPress
			&& filterKey(static_cast<QKeyEvent*>(e))) {
			return true;
		}
	}
	return Ui::RpWidget::eventFilter(object, e);
}

rpl::producer<int> TreeWidget::scrollRequests() const {
	return _scrollRequests.events();
}

Data::Thread *TreeWidget::updateFromParentDrag(QPoint globalPosition) {
	const auto position = mapFromGlobal(globalPosition);
	const auto index = visibleRegion().contains(position)
		? lineIndexAt(position)
		: -1;
	const auto thread = (index >= 0) ? _lines[index].thread.get() : nullptr;
	setHovered(thread ? index : -1);
	return thread;
}

void TreeWidget::dragLeft() {
	setHovered(-1);
}

void TreeWidget::chooseByDrag() {
	const auto i = ranges::find(_lines, _hovered, &TreeWidget::IdOf);
	if (i == end(_lines)) {
		return;
	} else if (i->expandable) {
		// A forum unfolds, so the drag can go on to one of its topics.
		if (!i->expanded) {
			toggleCollapsed(i->key);
		}
	} else if (const auto thread = i->thread.get()) {
		_controller->showThread(not_null(thread));
	}
}

void TreeWidget::mousePressEvent(QMouseEvent *e) {
	const auto index = lineIndexAt(e->pos());
	if (index < 0 || e->button() != Qt::LeftButton) {
		return;
	}
	startRipple(index, e->pos());
	const auto line = _lines[index];
	if (line.kind != Kind::Section && !line.expandable) {
		setSelected(index);
	}
	const auto x = e->pos().x();
	const auto left = Scaled(kPadding) + indentDepth(line) * Scaled(kIndent);
	const auto nameLeft = Scaled(kPadding) + Scaled(kIconWidth) + (indentDepth(line) + 1) * Scaled(kIndent)
			- (line.kind == Kind::Topic ? st::defaultForumTopicIcon.size + 2 : 0);
	if (line.kind == Kind::Section) {
		if (line.key.startsWith(u"f:"_q) && x < Scaled(kPadding) + Scaled(kIconWidth)) {
			openIconMenu(line.key);
		} else {
			toggleCollapsed(line.key);
		}
	} else if (line.kind == Kind::Chat && x >= AvatarLeft(nameLeft) && x < nameLeft) {
		openIconMenu(line.iconKey);
	} else if (line.expandable && x >= width() - Scaled(kPadding) - Scaled(kToggleWidth) - 4) {
		toggleCollapsed(line.key);
	} else if (line.kind == Kind::Chat && line.thread && line.thread->asHistory()) {
		// Opens on release, so the same press can start a drag to a folder.
		_dragHistory = line.thread->asHistory();
		_dragFrom = line.filterId;
		_pressPosition = e->pos();
	} else if (line.kind == Kind::Topic && line.thread) {
		// Opens on release too, the press may drag it to a new place.
		_dragTopic = line.thread;
		_dragFrom = line.filterId;
		_pressPosition = e->pos();
	} else {
		openLine(index);
	}
	update();
}

void TreeWidget::mouseReleaseEvent(QMouseEvent *e) {
	if (e->button() != Qt::LeftButton) {
		return;
	}
	stopRipple();
	const auto history = std::exchange(_dragHistory, nullptr);
	const auto dragged = std::exchange(_dragging, false);
	const auto to = std::exchange(_dropFilter, FilterId(0));
	const auto pressed = std::exchange(_dragTopic, {});
	const auto target = std::exchange(_dropTopic, {});
	stopDragging();
	const auto window = !dragged && (e->modifiers() & Qt::ControlModifier);
	if (const auto thread = pressed.get()) {
		const auto over = target.get();
		if (window) {
			_controller->showInNewWindow(Window::SeparateId(not_null(thread)));
		} else if (!dragged) {
			_controller->showThread(not_null(thread));
		} else if (over) {
			moveTopic(thread->asTopic(), over->asTopic(), _dropAfter);
		}
	} else if (!history) {
		return;
	} else if (window) {
		_controller->showInNewWindow(history->peer);
	} else if (!dragged && history->peer->isForum()) {
		// A forum unfolds in place; its topics are what gets opened.
		toggleCollapsed(ExpandKey(_dragFrom, history->peer->id));
	} else if (!dragged) {
		_controller->showThread(history);
	} else if (to) {
		moveToFolder(history, _dragFrom, to);
	}
	if (dragged || window) {
		selectActive(); // The press marked a row that was not opened.
	}
	update();
}

void TreeWidget::paintEvent(QPaintEvent *e) {
	auto p = Painter(this);
	const auto clip = e->rect();
	p.fillRect(clip, st::dialogsBg);
	if (_lines.empty() && (_unreadTab || !_query.isEmpty())) {
		p.setFont(Zoomed(st::dialogsTextFont));
		p.setPen(st::dialogsTextFg);
		p.drawText(
			QRect(0, headerHeight(), width(), 2 * RowHeight()),
			Qt::AlignCenter,
			(_unreadTab
				? u"안 읽은 대화가 없어요"_q
				: u"맞는 방이 없어요"_q));
	}
	if (_glide.animating() && _selected >= 0) {
		// On its way the highlight is under every row, not part of one.
		auto hq = PainterHighQualityEnabler(p);
		PaintSelection(p, glideRect());
	}

	const auto sliding = _slide.animating();
	const auto progress = _slide.value(1.);
	// Bottom-up: after a toggle rows travel from their old place, and a row
	// that just appeared stays clipped above the travelling one below it.
	auto limit = height();
	for (auto i = int(_lines.size()) - 1; i >= 0; --i) {
		auto top = _lines[i].top;
		if (!sliding) {
			if (top <= clip.bottom() && top + RowHeight() > clip.top()) {
				paintLine(p, i, top);
			}
			continue;
		}
		const auto was = _slideFrom.find(IdOf(_lines[i]));
		if (was != end(_slideFrom)) {
			top = anim::interpolate(was->second, top, progress);
			paintLine(p, i, top);
			limit = top;
		} else {
			p.save();
			p.setClipRect(QRect(0, 0, width(), limit), Qt::IntersectClip);
			p.setOpacity(progress);
			paintLine(p, i, top);
			p.restore();
		}
	}
}

void TreeWidget::paintLine(Painter &p, int index, int top) {
	const auto &line = _lines[index];
	const auto id = IdOf(line);
	const auto rect = QRect(0, top, width(), RowHeight());
	const auto pill = PillRect(line, top);
	const auto radius = Scaled(kPillRadius);
	const auto selected = (index == _selected);
	const auto restore = gsl::finally([&, was = p.opacity()] {
		p.setOpacity(was);
	});
	if (_dragging
		&& _dragTopic
		&& line.thread.get() == _dragTopic.get()
		&& line.filterId == _dragFrom) {
		p.setOpacity(p.opacity() * 0.4); // The row being carried.
	}
	// Only an opened chat or topic gets the accent color,
	// once the gliding highlight has mostly arrived.
	const auto highlighted = selected && (line.kind != Kind::Section);
	const auto active = highlighted && (_glide.value(1.) >= 0.5);
	const auto hover = (_menu && !_menu->isHidden() && id == _menuId)
		? 1.
		: hoverValue(id);
	const auto opacity = p.opacity();
	auto hq = PainterHighQualityEnabler(p);

	p.setPen(Qt::NoPen);
	if (highlighted) {
		if (!_glide.animating()) {
			PaintSelection(p, pill);
		}
	} else if (selected) {
		p.setBrush(st::dialogsBgOver);
		p.drawRoundedRect(pill, radius, radius);
	} else if (hover > 0.) {
		p.setOpacity(opacity * hover);
		p.setBrush(st::dialogsBgOver);
		p.drawRoundedRect(pill, radius, radius);
		p.setOpacity(opacity);
	}
	if (_ripple && id == _rippleId) {
		_ripple->paint(
			p,
			pill.x(),
			pill.y(),
			width(),
			active ? &st::dialogsRippleBgActive->c : nullptr);
		p.setOpacity(opacity);
		if (_ripple->empty()) {
			_ripple = nullptr;
		}
	}

	// A thin guide ties the topics to their chat, drawn once per row.
	if (line.kind == Kind::Topic
		&& (!index || _lines[index - 1].top != line.top)) {
		const auto first = !index || (_lines[index - 1].kind != Kind::Topic);
		auto next = index + 1;
		while (next != int(_lines.size()) && _lines[next].top == line.top) {
			++next;
		}
		const auto last = (next == int(_lines.size()))
			|| (_lines[next].kind != Kind::Topic);
		// Under the middle of the chat's photo, three indents to the left.
		const auto x = AvatarLeft(Scaled(kPadding)
			+ Scaled(kIconWidth)
			+ (indentDepth(line) - 2) * Scaled(kIndent)) + AvatarSize() / 2;
		const auto from = top + (first ? Scaled(2) : 0);
		const auto till = top + RowHeight() - (last ? Scaled(6) : 0);
		const auto thickness = Scaled(15) / 10.;
		auto color = st::dialogsTextFg->c;
		color.setAlphaF(0.3);
		p.fillRect(
			QRectF(x - thickness / 2., from, thickness, till - from),
			color);
	}

	const auto nameFg = active ? st::dialogsNameFgActive : st::dialogsNameFg;
	const auto toggleFg = active ? st::dialogsNameFgActive : st::dialogsTextFg;
	const auto open = (_slide.animating() && line.key == _slideKey)
		? (line.expanded ? _slide.value(1.) : (1. - _slide.value(1.)))
		: (line.expanded ? 1. : 0.);
	// Unread counts sit right after the name:
	// red for what notifies, faint for what is muted.
	const auto labels = BadgeLabels(line);
	const auto &loudLabel = labels.first;
	const auto &quietLabel = labels.second;
	const auto drawName = [&](
			const style::font &font,
			int left,
			int right,
			float64 badges) {
		const auto taken = (badges > 0.)
			? (BadgeSpace(loudLabel) + BadgeSpace(quietLabel))
			: 0;
		const auto name = font->elided(
			line.text,
			std::max(right - left - taken, 0));
		p.setFont(font);
		p.drawText(
			QRect(left, top, std::max(right - left, 0), RowHeight()),
			Qt::AlignLeft | Qt::AlignVCenter,
			name);
		if (!taken) {
			return;
		}
		const auto was = p.opacity();
		p.setOpacity(was * badges);
		auto x = std::min(left + font->width(name), right - taken);
		const auto faintFg = active
			? st::dialogsNameFgActive->c
			: st::dialogsTextFg->c;
		auto faintBg = faintFg;
		faintBg.setAlphaF(0.18);
		x = PaintBadge(
			p,
			x,
			top,
			RowHeight(),
			loudLabel,
			st::attentionButtonFg->c,
			st::dialogsUnreadFg->c);
		PaintBadge(p, x, top, RowHeight(), quietLabel, faintBg, faintFg);
		p.setOpacity(was);
	};

	const auto left = Scaled(kPadding) + indentDepth(line) * Scaled(kIndent);

	if (line.kind == Kind::Section) {
		if (_dragging
			&& _dropFilter
			&& line.depth == 0
			&& line.filterId == _dropFilter) {
			p.setPen(QPen(st::windowBgActive->c, Scaled(2)));
			p.setBrush(Qt::NoBrush);
			p.drawRoundedRect(pill.adjusted(1, 1, -1, -1), radius, radius);
		}
		const auto icon = iconOf(line.key);
		// An empty icon slot shows its "+" only under the mouse,
		// and only folder headers take an icon.
		const auto plus = line.key.startsWith(u"f:"_q) ? hover : 0.;
		p.setOpacity(icon.isEmpty() ? (opacity * plus) : opacity);
		p.setFont(Zoomed(st::semiboldFont));
		p.setPen(icon.isEmpty() ? st::dialogsTextFg : nameFg);
		p.drawText(
			QRect(left, top, Scaled(kIconWidth), RowHeight()),
			Qt::AlignCenter,
			icon.isEmpty() ? u"+"_q : icon);
		p.setOpacity(opacity);
		const auto chevron = left + Scaled(kIconWidth);
		PaintChevron(
			p,
			QPointF(chevron + Scaled(kToggleWidth) / 2., rect.center().y() + 1),
			open,
			toggleFg->c);
		p.setPen(toggleFg);
		drawName(
			Zoomed(st::semiboldFont),
			chevron + Scaled(kToggleWidth) + Scaled(4),
			width() - Scaled(kPadding),
			1. - open); // A closed section tells what waits inside.
		return;
	}

	// Names line up under the folder name, past the folder icon slot.
	const auto icon = iconOf(line.iconKey);
	const auto size = AvatarSize();
	const auto cell = (line.kind == Kind::Topic);
	const auto nameLeft = cell
		? (line.left + Scaled(4) + size + Scaled(3))
		: (Scaled(kPadding)
			+ Scaled(kIconWidth)
			+ (indentDepth(line) + 1) * Scaled(kIndent));
	const auto avatar = QRect(
		cell ? (line.left + Scaled(4)) : AvatarLeft(nameLeft),
		top + (RowHeight() - size) / 2,
		size,
		size);
	const auto thread = line.thread.get();
	const auto history = (thread && line.kind == Kind::Chat)
		? thread->asHistory()
		: nullptr;
	const auto topic = thread ? thread->asTopic() : nullptr;
	if (!icon.isEmpty()) {
		p.setFont(Zoomed(st::dialogsTextFont));
		p.setPen(nameFg);
		p.drawText(avatar, Qt::AlignCenter, icon);
	} else if (topic) {
		// Telegram draws the topic's own picture, centered as in a narrow row,
		// at one fixed size, so the painter stretches it with the text.
		const auto base = Scaled(kRowHeight - 8);
		p.save();
		p.setRenderHint(QPainter::SmoothPixmapTransform);
		p.translate(QRectF(avatar).center());
		p.scale(IconScale(), IconScale());
		p.translate(-base / 2., -st::defaultDialogRow.height / 2.);
		topic->paintUserpic(p, _topicView, {
			.st = &st::defaultDialogRow,
			.currentBg = st::dialogsBg->b,
			.now = crl::now(),
			.width = base,
			.active = active,
			.selected = selected,
			.paused = true,
			.narrow = true,
		});
		p.restore();
	} else if (!history) {
		// The thread is gone, the next rebuild drops the row.
	} else if (history->peer->isSelf()) {
		Ui::EmptyUserpic::PaintSavedMessages(
			p,
			avatar.x(),
			avatar.y(),
			width(),
			size);
	} else if (history->peer->isRepliesChat()) {
		Ui::EmptyUserpic::PaintRepliesMessages(
			p,
			avatar.x(),
			avatar.y(),
			width(),
			size);
	} else {
		history->peer->paintUserpicLeft(
			p,
			_userpics[history->peer->id],
			avatar.x(),
			avatar.y(),
			width(),
			size);
	}
	if (line.expandable) {
		PaintChevron(
			p,
			QPointF(width() - Scaled(kPadding) - Scaled(kToggleWidth) / 2., rect.center().y() + 1),
			open,
			toggleFg->c);
	}

	const auto draft = thread
		&& !line.expandable
		&& thread != _active.get()
		&& HasDraft(thread);
	const auto nameRight = (cell
		? (line.left + line.width - Scaled(1))
		: (width() - Scaled(kPadding)))
		- (line.expandable ? Scaled(kToggleWidth) + 4 : 0)
		- (draft ? Scaled(kDraftWidth) : 0);
	p.setPen(nameFg);
	drawName(
		(line.unread > 0 || line.quiet > 0)
			? Zoomed(st::semiboldFont)
			: Zoomed(st::dialogsTextFont),
		nameLeft,
		nameRight,
		1.);
	if (draft) {
		p.setFont(Zoomed(st::dialogsTextFont));
		p.setPen(nameFg);
		p.drawText(
			QRect(nameRight, top, Scaled(kDraftWidth), RowHeight()),
			Qt::AlignCenter,
			u"✏️"_q);
	}

	if (_dragging
		&& _dropTopic
		&& thread == _dropTopic.get()
		&& line.filterId == _dragFrom) {
		const auto thickness = Scaled(3);
		const auto x = _dropAfter
			? (line.left + line.width - thickness)
			: line.left;
		p.setPen(Qt::NoPen);
		p.setBrush(st::windowBgActive);
		p.drawRoundedRect(
			QRect(x, top + Scaled(3), thickness, RowHeight() - Scaled(6)),
			thickness / 2.,
			thickness / 2.);
	}
}

} // namespace Dialogs
