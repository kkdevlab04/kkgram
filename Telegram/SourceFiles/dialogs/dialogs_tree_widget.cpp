// Left-column folder tree: folder sections, BOT subsections, forum topics.
#include "dialogs/dialogs_tree_widget.h"

#include "data/data_chat_filters.h"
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
#include "main/main_session_settings.h"
#include "ui/painter.h"
#include "ui/widgets/menu/menu_add_action_callback_factory.h"
#include "ui/widgets/popup_menu.h"
#include "window/window_peer_menu.h"
#include "window/window_session_controller.h"
#include "styles/style_chat.h" // popupMenuExpandedSeparator
#include "styles/style_dialogs.h"

#include <QtGui/QContextMenuEvent>
#include <QtGui/QKeyEvent>
#include <QtGui/QMouseEvent>

#include <algorithm>

namespace Dialogs {
namespace {

constexpr auto kRowHeight = 30;
constexpr auto kIndent = 14;
constexpr auto kPadding = 12;
constexpr auto kToggleWidth = 14;
constexpr auto kBadgeHeight = 18;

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
	rebuild();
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
	_controller->session().settings().setTreeCollapsed(_collapsed);
	_controller->session().saveSettingsDelayed();
	rebuild();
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
	for (const auto filterId : folders) {
		const auto folderTitle = [&] {
			for (const auto &filter : filters.list()) {
				if (filter.id() == filterId) {
					return filter.title().text.text;
				}
			}
			return QString();
		}();
		const auto folderKey = SectionKey(filterId, "f");
		const auto folderCollapsed = isCollapsed(folderKey);
		_lines.push_back({
			.kind = Kind::Section,
			.depth = 0,
			.text = folderTitle,
			.key = folderKey,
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
		for (const auto row : rows) {
			const auto entry = row->key().entry();
			const auto history = entry->asHistory();
			if (!history) {
				continue;
			}
			const auto peer = history->peer;
			const auto badges = entry->chatListBadgesState();
			auto line = Line{
				.kind = Kind::Chat,
				.depth = 1,
				.text = peer->name(),
				.unread = badges.unreadCounter,
				.mention = badges.mention,
				.thread = history,
			};
			if (peer->isForum()) {
				line.key = ExpandKey(peer->id);
				line.expandable = true;
				line.expanded = isCollapsed(line.key);
			}
			(peer->isBot() ? bots : chats).push_back(line);

			// Forum topics: shown under the chat only when it is expanded.
			if (line.expandable && line.expanded) {
				auto &target = peer->isBot() ? bots : chats;
				for (const auto topicRow : peer->forum()->topicsList()->indexed()->all()) {
					const auto topic = topicRow->key().topic();
					if (!topic) {
						continue;
					}
					target.push_back({
						.kind = Kind::Topic,
						.depth = 2,
						.text = topic->title(),
						.unread = topic->chatListBadgesState().unreadCounter,
						.mention = topic->chatListBadgesState().mention,
						.thread = topic,
					});
				}
			}
		}
		for (const auto &line : chats) {
			_lines.push_back(line);
		}
		if (!bots.empty()) {
			const auto botKey = SectionKey(filterId, "b");
			const auto botCollapsed = isCollapsed(botKey);
			_lines.push_back({
				.kind = Kind::Section,
				.depth = 1,
				.text = u"BOT"_q,
				.key = botKey,
				.expandable = true,
				.expanded = !botCollapsed,
			});
			if (!botCollapsed) {
				for (const auto &line : bots) {
					_lines.push_back(line);
				}
			}
		}
	}
	if (_selected >= int(_lines.size())) {
		_selected = -1;
	}
	resize(width(), int(_lines.size()) * kRowHeight);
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
		: QRect(0, _selected * kRowHeight, width(), kRowHeight);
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
		: mapToGlobal(QPoint(width() / 2, (index + 1) * kRowHeight));
	_menu->popup(pos);
}

int TreeWidget::lineIndexAt(QPoint position) const {
	const auto index = position.y() / kRowHeight;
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
}

void TreeWidget::mousePressEvent(QMouseEvent *e) {
	const auto index = lineIndexAt(e->pos());
	if (index < 0 || e->button() != Qt::LeftButton) {
		return;
	}
	_selected = index;
	const auto line = _lines[index];
	const auto toggleLeft = kPadding + line.depth * kIndent;
	if (line.kind != Kind::Section
		&& line.expandable
		&& e->pos().x() >= toggleLeft + kToggleWidth) {
		openLine(index);
	} else if (line.kind == Kind::Section || line.expandable) {
		toggleCollapsed(line.key);
	} else {
		openLine(index);
	}
	update();
}

void TreeWidget::paintEvent(QPaintEvent *e) {
	auto p = Painter(this);
	const auto clip = e->rect();
	p.fillRect(clip, st::dialogsBg);

	const auto first = std::max(0, clip.top() / kRowHeight);
	const auto last = std::min(
		int(_lines.size()) - 1,
		clip.bottom() / kRowHeight);
	for (auto i = first; i <= last; ++i) {
		const auto &line = _lines[i];
		const auto top = i * kRowHeight;
		const auto rect = QRect(0, top, width(), kRowHeight);
		if (i == _selected) {
			p.fillRect(rect, st::dialogsBgActive);
		} else if (i == _hovered) {
			p.fillRect(rect, st::dialogsBgOver);
		}
		const auto left = kPadding + line.depth * kIndent;

		if (line.kind == Kind::Section) {
			p.setFont(st::semiboldFont);
			p.setPen(st::dialogsNameFg);
			p.drawText(
				QRect(left, top, width() - left, kRowHeight),
				Qt::AlignLeft | Qt::AlignVCenter,
				(line.expanded ? u"▾ "_q : u"▸ "_q) + line.text);
			continue;
		}

		if (line.expandable) {
			p.setFont(st::dialogsTextFont);
			p.setPen(st::dialogsTextFg);
			p.drawText(
				QRect(left, top, kToggleWidth, kRowHeight),
				Qt::AlignLeft | Qt::AlignVCenter,
				line.expanded ? u"▾"_q : u"▸"_q);
		}
		const auto nameLeft = left + (line.expandable ? kToggleWidth : 0);

		// Unread count or mention marker on the right edge.
		auto right = width() - kPadding;
		if (line.mention || line.unread > 0) {
			const auto label = line.mention
				? u"@"_q
				: QString::number(line.unread);
			p.setFont(st::dialogsUnreadFont);
			const auto badgeWidth = std::max(
				kBadgeHeight,
				st::dialogsUnreadFont->width(label) + kBadgeHeight / 2);
			const auto badge = QRect(
				right - badgeWidth,
				top + (kRowHeight - kBadgeHeight) / 2,
				badgeWidth,
				kBadgeHeight);
			p.setPen(Qt::NoPen);
			p.setBrush(st::dialogsUnreadBg);
			p.drawRoundedRect(badge, kBadgeHeight / 2, kBadgeHeight / 2);
			p.setPen(st::dialogsUnreadFg);
			p.drawText(badge, Qt::AlignCenter, label);
			right = badge.left() - 6;
		}

		p.setFont(line.unread > 0 ? st::semiboldFont : st::dialogsTextFont);
		p.setPen(st::dialogsNameFg);
		p.drawText(
			QRect(nameLeft, top, right - nameLeft, kRowHeight),
			Qt::AlignLeft | Qt::AlignVCenter,
			line.text);
	}
}

} // namespace Dialogs
