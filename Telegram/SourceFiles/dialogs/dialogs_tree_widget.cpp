// Left-column folder tree: folder sections, BOT subsections, forum topics.
#include "dialogs/dialogs_tree_widget.h"

#include "base/event_filter.h"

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
#include "lang/lang_keys.h"
#include "main/main_session_settings.h"
#include "ui/painter.h"
#include "ui/widgets/menu/menu_add_action_callback_factory.h"
#include "ui/widgets/popup_menu.h"
#include "window/window_peer_menu.h"
#include "window/window_session_controller.h"
#include "styles/style_chat.h" // popupMenuExpandedSeparator
#include "styles/style_dialogs.h"

#include <QtCore/QCoreApplication>
#include <QtGui/QContextMenuEvent>
#include <QtGui/QKeyEvent>
#include <QtGui/QCursor>
#include <QtGui/QMouseEvent>

#include <algorithm>

namespace Dialogs {
namespace {

constexpr auto kRowHeight = 30;

QFont zoomedFont(const style::font &font, int zoom) {
	auto result = QFont(font);
	result.setPixelSize(font->size() + zoom);
	return result;
}
constexpr auto kIndent = 14;
constexpr auto kPadding = 12;
constexpr auto kToggleWidth = 14;
constexpr auto kBadgeHeight = 18;
constexpr auto kIconWidth = 22;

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
	for (const auto &entry : std::as_const(_collapsed)) {
		if (entry.startsWith(u"z:"_q)) {
			_zoom = std::clamp(entry.mid(2).toInt(), -4, 8);
		}
	}
	// App-wide, so Ctrl +/- works while the message field has focus.
	base::install_event_filter(this, QCoreApplication::instance(), [=](
			not_null<QEvent*> e) {
		if (e->type() != QEvent::KeyPress
			|| !isVisible()
			|| !window()->isActiveWindow()) {
			return base::EventFilterResult::Continue;
		}
		const auto key = static_cast<QKeyEvent*>(e.get());
		const auto minus = (key->key() == Qt::Key_Minus);
		if (!(key->modifiers() & Qt::ControlModifier)
			|| (!minus
				&& key->key() != Qt::Key_Plus
				&& key->key() != Qt::Key_Equal)) {
			return base::EventFilterResult::Continue;
		}
		zoom(minus ? -1 : 1);
		return base::EventFilterResult::Cancel;
	});
	rebuild();
}

void TreeWidget::zoom(int delta) {
	_zoom = std::clamp(_zoom + delta, -4, 8);
	_collapsed.removeIf([](const QString &entry) {
		return entry.startsWith(u"z:"_q);
	});
	_collapsed.push_back(u"z:%1"_q.arg(_zoom));
	saveState();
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
			line.iconKey = u"c:%1"_q.arg(peer->id.value);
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
						.depth = 4,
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
	// Fill the whole scroll viewport, so the empty space below rows is not black.
	const auto viewport = parentWidget() ? parentWidget()->height() : 0;
	resize(width(), std::max(int(_lines.size()) * rowHeight(), viewport));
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
		: QRect(0, _selected * rowHeight(), width(), rowHeight());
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
		: mapToGlobal(QPoint(width() / 2, (index + 1) * rowHeight()));
	_menu->popup(pos);
}

int TreeWidget::lineIndexAt(QPoint position) const {
	const auto index = position.y() / rowHeight();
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
	const auto x = e->pos().x();
	const auto left = kPadding + line.depth * kIndent;
	const auto nameLeft = kPadding + kIconWidth + (line.depth + 1) * kIndent
			- (line.kind == Kind::Topic ? st::defaultForumTopicIcon.size + 2 : 0);
	if (line.kind == Kind::Section) {
		if (line.key.startsWith(u"f:"_q) && x < kPadding + kIconWidth) {
			openIconMenu(line.key);
		} else {
			toggleCollapsed(line.key);
		}
	} else if (line.kind == Kind::Chat && x >= nameLeft - kIconWidth && x < nameLeft) {
		openIconMenu(line.iconKey);
	} else if (line.expandable && x >= width() - kPadding - kToggleWidth - 4) {
		toggleCollapsed(line.key);
	} else {
		openLine(index);
	}
	update();
}

int TreeWidget::rowHeight() const {
	return kRowHeight + _zoom * 2;
}

void TreeWidget::paintEvent(QPaintEvent *e) {
	auto p = Painter(this);
	const auto clip = e->rect();
	p.fillRect(clip, st::dialogsBg);

	const auto first = std::max(0, clip.top() / rowHeight());
	const auto last = std::min(
		int(_lines.size()) - 1,
		clip.bottom() / rowHeight());
	for (auto i = first; i <= last; ++i) {
		const auto &line = _lines[i];
		const auto top = i * rowHeight();
		const auto rect = QRect(0, top, width(), rowHeight());
		if (i == _selected) {
			p.fillRect(rect, st::dialogsBgActive);
		} else if (i == _hovered) {
			p.fillRect(rect, st::dialogsBgOver);
		}
		const auto left = kPadding + line.depth * kIndent;

		if (line.kind == Kind::Section) {
			p.setFont(zoomedFont(st::semiboldFont, _zoom));
			p.setPen(st::dialogsNameFg);
			const auto icon = iconOf(line.key);
			p.drawText(
				QRect(left, top, kIconWidth, rowHeight()),
				Qt::AlignCenter,
				icon.isEmpty() ? u"+"_q : icon);
			p.drawText(
				QRect(left + kIconWidth, top, width() - left - kIconWidth, rowHeight()),
				Qt::AlignLeft | Qt::AlignVCenter,
				(line.expanded ? u"▾ "_q : u"▸ "_q) + line.text);
			continue;
		}

		const auto nameLeft = kPadding + kIconWidth + (line.depth + 1) * kIndent
			- (line.kind == Kind::Topic ? st::defaultForumTopicIcon.size + 2 : 0);
		const auto icon = iconOf(line.iconKey);
		if (!icon.isEmpty()) {
			p.setFont(zoomedFont(st::dialogsTextFont, _zoom));
			p.drawText(
				QRect(nameLeft - kIconWidth - 2, top, kIconWidth, rowHeight()),
				Qt::AlignRight | Qt::AlignVCenter,
				icon);
		}
		if (line.expandable) {
			p.setFont(zoomedFont(st::dialogsTextFont, _zoom));
			p.setPen(st::dialogsTextFg);
			p.drawText(
				QRect(width() - kPadding - kToggleWidth, top, kToggleWidth, rowHeight()),
				Qt::AlignRight | Qt::AlignVCenter,
				line.expanded ? u"▾"_q : u"▸"_q);
		}
		// Names line up under the folder name, past the folder icon slot.

		// Unread count or mention marker on the right edge.
		auto right = width() - kPadding - (line.expandable ? kToggleWidth + 4 : 0);
		if (line.mention || line.unread > 0) {
			const auto label = line.mention
				? u"@"_q
				: QString::number(line.unread);
			p.setFont(zoomedFont(st::dialogsUnreadFont, _zoom));
			const auto badgeWidth = std::max(
				kBadgeHeight,
				st::dialogsUnreadFont->width(label) + kBadgeHeight / 2);
			const auto badge = QRect(
				right - badgeWidth,
				top + (rowHeight() - kBadgeHeight) / 2,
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
			QRect(nameLeft, top, right - nameLeft, rowHeight()),
			Qt::AlignLeft | Qt::AlignVCenter,
			line.text);
	}
}

} // namespace Dialogs
