// Left-column folder tree: folder sections, BOT subsections, forum topics.
#include "dialogs/dialogs_tree_widget.h"

#include "apiwrap.h"
#include "boxes/choose_filter_box.h"
#include "boxes/premium_limits_box.h"
#include "data/data_chat_filters.h"
#include "data/data_user.h"
#include "history/view/history_view_text_zoom.h"
#include "data/data_forum.h"
#include "data/data_forum_topic.h"
#include "history/history.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "dialogs/dialogs_entry.h"
#include "dialogs/dialogs_indexed_list.h"
#include "dialogs/dialogs_main_list.h"
#include "dialogs/dialogs_row.h"
#include "dialogs/dialogs_key.h"
#include "main/main_session.h"
#include "lang/lang_keys.h"
#include "main/main_session_settings.h"
#include "ui/layers/generic_box.h"
#include "ui/painter.h"
#include "ui/widgets/menu/menu_add_action_callback_factory.h"
#include "ui/widgets/popup_menu.h"
#include "window/window_peer_menu.h"
#include "window/window_session_controller.h"
#include "styles/style_chat.h" // popupMenuExpandedSeparator
#include "styles/style_dialogs.h"

#include <QtGui/QContextMenuEvent>
#include <QtGui/QKeyEvent>
#include <QtGui/QCursor>
#include <QtGui/QMouseEvent>
#include <QtWidgets/QApplication>

#include <algorithm>

namespace Dialogs {
namespace {

// Plain pixel values, passed through Scaled() to follow the interface scale.
constexpr auto kRowHeight = 30;
constexpr auto kIndent = 14;
constexpr auto kPadding = 12;
constexpr auto kToggleWidth = 14;
constexpr auto kBadgeHeight = 18;
constexpr auto kIconWidth = 22;

[[nodiscard]] int Scaled(int value) {
	return style::ConvertScale(value);
}

[[nodiscard]] int RowHeight() {
	return Scaled(kRowHeight + 2 * HistoryView::TextZoom());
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

// Icons a folder section can be marked with, picked from its header.
const auto kIcons = QStringList{
	u"📁"_q, u"💼"_q, u"🏠"_q, u"🤖"_q, u"📌"_q, u"⭐"_q,
	u"📢"_q, u"💬"_q, u"🔔"_q, u"🗂"_q, u"✅"_q, u"🔒"_q,
};

[[nodiscard]] QString ExpandKey(PeerId peerId) {
	return u"x:%1"_q.arg(peerId.value);
}

[[nodiscard]] QString SectionKey(FilterId filterId, const char *kind) {
	return u"%1:%2"_q.arg(kind).arg(filterId);
}

} // namespace

TreeWidget::TreeWidget(
	QWidget *parent,
	not_null<Window::SessionController*> controller)
: Ui::RpWidget(parent)
, _controller(controller) {
	setMouseTracking(true);
	_collapsed = _controller->session().settings().treeCollapsed();
	HistoryView::TextZoomChanges(
	) | rpl::on_next([=] {
		rebuild();
	}, lifetime());
	rebuild();
	requestOwnBots();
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
	if (validator.canAdd(to)) {
		if (limitReached(to, true)) {
			return;
		}
		validator.add(to);
	}
	// Never take the chat out of its folder unless the new one really has it.
	const auto contains = [&](FilterId id) {
		const auto &list = _controller->session().data().chatsFilters().list();
		const auto i = ranges::find(list, id, &Data::ChatFilter::id);
		return (i != end(list)) && i->contains(history);
	};
	if (!contains(to) || !from || !contains(from)) {
		return;
	} else if (!validator.canRemove(from)) {
		_controller->showToast(
			u"원래 폴더에서는 뺄 수 없어 새 폴더에 추가만 했습니다."_q);
	} else if (!limitReached(from, false)) {
		validator.remove(from);
	}
}

void TreeWidget::setFilter(FilterId filterId) {
	if (_filterId != filterId) {
		_filterId = filterId;
		rebuild();
	}
}

bool TreeWidget::isCollapsed(const QString &key) const {
	return _collapsed.contains(key);
}

void TreeWidget::toggleCollapsed(const QString &key) {
	if (_collapsed.contains(key)) {
		_collapsed.removeAll(key);
	} else {
		_collapsed.push_back(key);
	}
	saveState();
	rebuild();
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

void TreeWidget::rebuild() {
	auto &data = _controller->session().data();
	auto &filters = data.chatsFilters();

	// Each folder is one section; "all chats" shows every folder.
	auto folders = std::vector<FilterId>();
	if (_filterId) {
		folders.push_back(_filterId);
	} else {
		for (const auto &filter : filters.list()) {
			folders.push_back(filter.id());
		}
	}

	_lines.clear();
	const auto addChat = [&](
			not_null<History*> history,
			FilterId filterId,
			std::vector<Line> &target) {
		const auto peer = history->peer;
		const auto badges = history->chatListBadgesState();
		auto line = Line{
			.kind = Kind::Chat,
			.depth = 1,
			.text = peer->name(),
			.filterId = filterId,
			.unread = badges.unreadCounter,
			.mention = badges.mention,
			.thread = history,
		};
		if (peer->isForum()) {
			line.key = ExpandKey(peer->id);
			line.expandable = true;
			line.expanded = isCollapsed(line.key);
		}
		line.iconKey = u"c:%1"_q.arg(peer->id.value);
		target.push_back(line);

		// Forum topics: shown under the chat only when it is expanded.
		if (line.expandable && line.expanded) {
			for (const auto topicRow : peer->forum()->topicsList()->indexed()->all()) {
				const auto topic = topicRow->key().topic();
				if (!topic) {
					continue;
				}
				target.push_back({
					.kind = Kind::Topic,
					.depth = 4,
					.text = topic->title(),
					.filterId = filterId,
					.unread = topic->chatListBadgesState().unreadCounter,
					.mention = topic->chatListBadgesState().mention,
					.thread = topic,
				});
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
	const auto addGroup = [&](
			FilterId filterId,
			const char *kind,
			const QString &title,
			const std::vector<Line> &lines) {
		if (lines.empty()) {
			return;
		}
		const auto key = SectionKey(filterId, kind);
		const auto collapsed = isCollapsed(key);
		_lines.push_back({
			.kind = Kind::Section,
			.depth = 1,
			.text = title,
			.key = key,
			.filterId = filterId,
			.expandable = true,
			.expanded = !collapsed,
		});
		if (!collapsed) {
			_lines.insert(end(_lines), begin(lines), end(lines));
		}
	};

	for (const auto filterId : folders) {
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
		const auto folderCollapsed = isCollapsed(folderKey);
		_lines.push_back({
			.kind = Kind::Section,
			.depth = 0,
			.text = folderTitle,
			.key = folderKey,
			.filterId = filterId,
			.expandable = true,
			.expanded = !folderCollapsed,
		});
		if (folderCollapsed) {
			continue;
		}

		// Chats of this folder, split into bot and non-bot groups.
		const auto &rows = filters.chatsList(filterId)->indexed()->all();
		auto chats = std::vector<Line>();
		auto bots = std::vector<Line>();
		const auto isBotFolder = (filterId && filterId == botFolder);
		for (const auto row : rows) {
			if (const auto history = row->key().entry()->asHistory()) {
				const auto bot = history->peer->isBot();
				if (!isBotFolder
					|| !bot
					|| !ranges::contains(_ownBots, history->peer->id)) {
					addChat(history, filterId, bot ? bots : chats);
				}
			}
		}
		for (const auto &line : chats) {
			_lines.push_back(line);
		}
		if (isBotFolder) {
			// Every owned bot sits here, even one not added to the folder.
			auto own = std::vector<Line>();
			for (const auto &id : _ownBots) {
				addChat(data.history(id), filterId, own);
			}
			addGroup(filterId, "m", u"내 봇"_q, own);
			addGroup(filterId, "o", u"외부 봇"_q, bots);
		} else if (chats.empty()) {
			// A folder of bots only needs no BOT sub-section.
			_lines.insert(end(_lines), begin(bots), end(bots));
		} else {
			addGroup(filterId, "b", u"BOT"_q, bots);
		}
	}
	if (_selected >= int(_lines.size())) {
		_selected = -1;
	}
	// Fill the whole scroll viewport, so the empty space below rows is not black.
	const auto viewport = parentWidget() ? parentWidget()->height() : 0;
	resize(width(), std::max(int(_lines.size()) * RowHeight(), viewport));
	update();
}

void TreeWidget::moveSelection(int delta) {
	if (_lines.empty()) {
		return;
	}
	const auto last = int(_lines.size()) - 1;
	_selected = (_selected < 0)
		? (delta > 0 ? 0 : last)
		: std::clamp(_selected + delta, 0, last);
	update();
}

void TreeWidget::openLine(int index) {
	if (index < 0 || index >= int(_lines.size())) {
		return;
	}
	const auto &line = _lines[index];
	if (line.kind == Kind::Section) {
		toggleCollapsed(line.key);
	} else if (line.thread) {
		_controller->showThread(not_null(line.thread));
	}
}

bool TreeWidget::processKey(QKeyEvent *e) {
	switch (e->key()) {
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
		: QRect(0, _selected * RowHeight(), width(), RowHeight());
}

void TreeWidget::contextMenuEvent(QContextMenuEvent *e) {
	const auto fromMouse = (e->reason() == QContextMenuEvent::Mouse);
	const auto index = fromMouse ? lineIndexAt(e->pos()) : _selected;
	if (index < 0
		|| _lines[index].kind == Kind::Section
		|| !_lines[index].thread) {
		return;
	}
	_selected = index;
	update();

	_menu = nullptr;
	_menu = base::make_unique_q<Ui::PopupMenu>(
		this,
		st::popupMenuExpandedSeparator);
	const auto addAction = Ui::Menu::CreateAddActionCallback(_menu);
	Window::FillDialogsEntryMenu(
		_controller,
		Dialogs::EntryState{
			.key = Dialogs::Key(not_null(_lines[index].thread)),
			.section = Dialogs::EntryState::Section::ContextMenu,
			.filterId = _filterId,
		},
		addAction);
	const auto pos = fromMouse
		? e->globalPos()
		: mapToGlobal(QPoint(width() / 2, (index + 1) * RowHeight()));
	_menu->popup(pos);
}

int TreeWidget::lineIndexAt(QPoint position) const {
	const auto index = position.y() / RowHeight();
	return (index >= 0 && index < int(_lines.size())) ? index : -1;
}

void TreeWidget::leaveEventHook(QEvent *e) {
	_hovered = -1;
	update();
	Ui::RpWidget::leaveEventHook(e);
}

void TreeWidget::mouseMoveEvent(QMouseEvent *e) {
	const auto index = lineIndexAt(e->pos());
	if (index != _hovered) {
		_hovered = index;
		update();
	}
	if (!_dragHistory || !(e->buttons() & Qt::LeftButton)) {
		return;
	}
	if (!_dragging
		&& (e->pos() - _pressPosition).manhattanLength()
			>= QApplication::startDragDistance()) {
		_dragging = true;
		setCursor(Qt::ClosedHandCursor);
	}
	if (_dragging) {
		// Only a visible row counts: releasing outside the list cancels.
		const auto to = (index >= 0 && visibleRegion().contains(e->pos()))
			? _lines[index].filterId
			: FilterId(0);
		_dropFilter = (to != _dragFrom) ? to : FilterId(0);
		update();
	}
}

void TreeWidget::mousePressEvent(QMouseEvent *e) {
	const auto index = lineIndexAt(e->pos());
	if (index < 0 || e->button() != Qt::LeftButton) {
		return;
	}
	_selected = index;
	const auto line = _lines[index];
	const auto x = e->pos().x();
	const auto left = Scaled(kPadding) + line.depth * Scaled(kIndent);
	const auto nameLeft = Scaled(kPadding) + Scaled(kIconWidth) + (line.depth + 1) * Scaled(kIndent)
			- (line.kind == Kind::Topic ? st::defaultForumTopicIcon.size + 2 : 0);
	if (line.kind == Kind::Section) {
		if (line.key.startsWith(u"f:"_q) && x < Scaled(kPadding) + Scaled(kIconWidth)) {
			openIconMenu(line.key);
		} else {
			toggleCollapsed(line.key);
		}
	} else if (line.kind == Kind::Chat && x >= nameLeft - Scaled(kIconWidth) && x < nameLeft) {
		openIconMenu(line.iconKey);
	} else if (line.expandable && x >= width() - Scaled(kPadding) - Scaled(kToggleWidth) - 4) {
		toggleCollapsed(line.key);
	} else if (line.kind == Kind::Chat && line.thread->asHistory()) {
		// Opens on release, so the same press can start a drag to a folder.
		_dragHistory = line.thread->asHistory();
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
	const auto history = std::exchange(_dragHistory, nullptr);
	const auto dragged = std::exchange(_dragging, false);
	const auto to = std::exchange(_dropFilter, FilterId(0));
	if (!history) {
		return;
	}
	unsetCursor();
	if (!dragged) {
		_controller->showThread(history);
	} else if (to) {
		moveToFolder(history, _dragFrom, to);
	}
	update();
}

void TreeWidget::paintEvent(QPaintEvent *e) {
	auto p = Painter(this);
	const auto clip = e->rect();
	p.fillRect(clip, st::dialogsBg);

	const auto first = std::max(0, clip.top() / RowHeight());
	const auto last = std::min(
		int(_lines.size()) - 1,
		clip.bottom() / RowHeight());
	for (auto i = first; i <= last; ++i) {
		const auto &line = _lines[i];
		const auto top = i * RowHeight();
		const auto rect = QRect(0, top, width(), RowHeight());
		if (i == _selected) {
			p.fillRect(rect, st::dialogsBgActive);
		} else if (i == _hovered) {
			p.fillRect(rect, st::dialogsBgOver);
		}
		const auto left = Scaled(kPadding) + line.depth * Scaled(kIndent);

		if (line.kind == Kind::Section) {
			if (_dragging
				&& _dropFilter
				&& line.depth == 0
				&& line.filterId == _dropFilter) {
				p.setPen(QPen(st::dialogsBgActive->c, 2));
				p.setBrush(Qt::NoBrush);
				p.drawRect(rect.adjusted(1, 1, -1, -1));
			}
			p.setFont(Zoomed(st::semiboldFont));
			p.setPen(st::dialogsNameFg);
			const auto icon = iconOf(line.key);
			p.drawText(
				QRect(left, top, Scaled(kIconWidth), RowHeight()),
				Qt::AlignCenter,
				icon.isEmpty() ? u"+"_q : icon);
			p.drawText(
				QRect(left + Scaled(kIconWidth), top, width() - left - Scaled(kIconWidth), RowHeight()),
				Qt::AlignLeft | Qt::AlignVCenter,
				(line.expanded ? u"▾ "_q : u"▸ "_q) + line.text);
			continue;
		}

		const auto nameLeft = Scaled(kPadding) + Scaled(kIconWidth) + (line.depth + 1) * Scaled(kIndent)
			- (line.kind == Kind::Topic ? st::defaultForumTopicIcon.size + 2 : 0);
		const auto icon = iconOf(line.iconKey);
		if (!icon.isEmpty()) {
			p.setFont(Zoomed(st::dialogsTextFont));
			p.drawText(
				QRect(nameLeft - Scaled(kIconWidth) - 2, top, Scaled(kIconWidth), RowHeight()),
				Qt::AlignRight | Qt::AlignVCenter,
				icon);
		}
		if (line.expandable) {
			p.setFont(Zoomed(st::dialogsTextFont));
			p.setPen(st::dialogsTextFg);
			p.drawText(
				QRect(width() - Scaled(kPadding) - Scaled(kToggleWidth), top, Scaled(kToggleWidth), RowHeight()),
				Qt::AlignRight | Qt::AlignVCenter,
				line.expanded ? u"▾"_q : u"▸"_q);
		}
		// Names line up under the folder name, past the folder icon slot.

		// Unread count or mention marker on the right edge.
		auto right = width() - Scaled(kPadding) - (line.expandable ? Scaled(kToggleWidth) + 4 : 0);
		if (line.mention || line.unread > 0) {
			const auto label = line.mention
				? u"@"_q
				: QString::number(line.unread);
			p.setFont(Zoomed(st::dialogsUnreadFont));
			const auto badgeWidth = std::max(
				BadgeHeight(),
				Zoomed(st::dialogsUnreadFont)->width(label) + BadgeHeight() / 2);
			const auto badge = QRect(
				right - badgeWidth,
				top + (RowHeight() - BadgeHeight()) / 2,
				badgeWidth,
				BadgeHeight());
			p.setPen(Qt::NoPen);
			p.setBrush(st::dialogsUnreadBg);
			p.drawRoundedRect(badge, BadgeHeight() / 2, BadgeHeight() / 2);
			p.setPen(st::dialogsUnreadFg);
			p.drawText(badge, Qt::AlignCenter, label);
			right = badge.left() - 6;
		}

		p.setFont(line.unread > 0 ? Zoomed(st::semiboldFont) : Zoomed(st::dialogsTextFont));
		p.setPen(st::dialogsNameFg);
		p.drawText(
			QRect(nameLeft, top, right - nameLeft, RowHeight()),
			Qt::AlignLeft | Qt::AlignVCenter,
			line.text);
	}
}

} // namespace Dialogs
