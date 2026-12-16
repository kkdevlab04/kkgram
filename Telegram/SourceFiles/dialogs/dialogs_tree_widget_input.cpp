#include "dialogs/dialogs_tree_widget.h"

#include "dialogs/dialogs_tree_widget_common.h"
#include "apiwrap.h"
#include "api/api_common.h"
#include "boxes/choose_filter_box.h"
#include "boxes/filters/edit_filter_box.h"
#include "boxes/peers/edit_contact_box.h"
#include "boxes/peers/edit_forum_topic_box.h"
#include "boxes/premium_limits_box.h"
#include "chat_helpers/compose/compose_show.h"
#include "core/file_utilities.h"
#include "data/data_channel.h"
#include "data/data_chat.h"
#include "data/data_chat_filters.h"
#include "data/data_chat_participant_status.h"
#include "data/data_folder.h"
#include "data/data_forum.h"
#include "data/data_forum_topic.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "data/data_thread.h"
#include "data/data_user.h"
#include "dialogs/dialogs_key.h"
#include "dialogs/dialogs_main_list.h"
#include "history/history.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "mainwindow.h"
#include "menu/menu_mark_as_read.h"
#include "ui/effects/ripple_animation.h"
#include "ui/layers/generic_box.h"
#include "ui/text/text_utilities.h"
#include "ui/toast/toast.h"
#include "ui/ui_utility.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/menu/menu_add_action_callback_factory.h"
#include "ui/widgets/popup_menu.h"
#include "window/window_peer_menu.h"
#include "window/window_separate_id.h"
#include "window/window_session_controller.h"
#include "window/window_session_controller_link_info.h"
#include "settings.h"
#include "styles/style_chat.h" // popupMenuExpandedSeparator
#include "styles/style_dialogs.h"
#include "styles/style_menu_icons.h"

#include <QtCore/QFile>
#include <QtCore/QRegularExpression>
#include <QtCore/QUrl>
#include <QtGui/QClipboard>
#include <QtGui/QContextMenuEvent>
#include <QtGui/QCursor>
#include <QtGui/QGuiApplication>
#include <QtGui/QKeyEvent>
#include <QtGui/QMouseEvent>
#include <QtWidgets/QApplication>

#include <algorithm>

namespace Dialogs {

using namespace Tree;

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

void TreeWidget::moveChat(
		not_null<History*> moved,
		not_null<History*> target,
		bool after) {
	const auto id = [](not_null<History*> history) {
		return QString::number(history->peer->id.value);
	};
	auto order = QStringList();
	for (const auto &line : _lines) {
		const auto thread = line.thread.get();
		const auto history = thread ? thread->asHistory() : nullptr;
		if (line.kind == Kind::Chat
			&& history
			&& history != moved
			&& line.filterId == _dragFrom) {
			order.push_back(id(history));
		}
	}
	const auto at = order.indexOf(id(target));
	if (at >= 0) {
		order.insert(at + (after ? 1 : 0), id(moved));
		setRoomOrder(_dragFrom, order);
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

void TreeWidget::moveSelection(int delta) {
	if (_lines.empty()) {
		return;
	}
	const auto last = int(_lines.size()) - 1;
	setSelected((_selected < 0)
		? (delta > 0 ? 0 : last)
		: std::clamp(_selected + delta, 0, last));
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
			_lines[_selected].height + headerHeight());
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
			_lines[index].top + _lines[index].height));
	if (header) {
		const auto folder = _lines[index].filterId;
		if (folder) {
			const auto controller = _controller;
			addAction(u"이름 바꾸기"_q, [=] {
				EditExistingFilter(controller, folder);
			}, &st::menuIconEdit);
		}
		if (const auto key = _lines[index].key; key.startsWith(u"f:"_q)) {
			addAction(u"아이콘 바꾸기"_q, [=] {
				// After this menu is gone, the icons take its place.
				crl::on_main(this, [=] { openIconMenu(key); });
			}, &st::menuIconEdit);
		}
		addMarkReadAction(folder, _lines[index].key == kArchiveKey, addAction);
		if (!_menu->empty()) {
			_menu->popup(pos);
		}
		return;
	}
	const auto thread = _lines[index].thread.get();
	// A copied link goes to the portal without opening its topic.
	if (const auto topic = thread->asTopic()
		; topic && Data::IsPortalLinkTopic(
			topic->history()->peer->id,
			topic->rootId())
		&& Data::CanSendTexts(topic)) {
		const auto link = QRegularExpression(u"https?://\\S+"_q).match(
			QGuiApplication::clipboard()->text()).captured();
		if (!link.isEmpty()) {
			const auto weak = base::make_weak(topic);
			const auto controller = _controller;
			addAction(u"복사한 링크 보내기 · "_q + QUrl(link).host(), [=] {
				const auto strong = weak.get();
				if (!strong) {
					return;
				}
				auto message = Api::MessageToSend(Api::SendAction(strong));
				message.action.clearDraft = false; // Keep what is typed.
				message.textWithTags = { link };
				strong->session().api().sendMessage(std::move(message));
				controller->showToast(
					strong->title() + u"에 링크를 보냈어"_q);
			}, &st::menuIconSend);
		}
	}
	// Workspace pages from a local file: chat id|label|https://...|icon
	if (const auto history = thread->asHistory()
		; history && history->peer->isForum()) {
		auto file = QFile(cWorkingDir() + u"tdata/kk_links.txt"_q);
		if (file.open(QIODevice::ReadOnly)) {
			const auto id = QString::number(
				history->peer->id.value & PeerId::kChatTypeMask);
			const auto lines = QString::fromUtf8(file.readAll()).split('\n');
			auto added = false;
			for (const auto &line : lines) {
				const auto parts = line.trimmed().split('|');
				if (parts.size() < 3
					|| parts[0] != id
					|| !parts[2].startsWith(u"https://"_q)) {
					continue;
				}
				const auto url = parts[2];
				const auto name = (parts.size() > 3) ? parts[3] : QString();
				addAction(parts[1], [=] {
					File::OpenUrl(url);
				}, (name == u"github"_q)
					? &st::menuIconKkGithub
					: (name == u"video"_q)
					? &st::menuIconVideoChat
					: (name == u"manage"_q)
					? &st::menuIconManage
					: (name == u"photos"_q)
					? &st::menuIconPhotoSet
					: (name == u"done"_q)
					? &st::menuIconSelect
					: &st::menuIconLink);
				added = true;
			}
			if (added) {
				addAction({
					.separatorSt = &st::popupMenuExpandedSeparator.menu.separator,
				});
			}
		}
	}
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
	if (const auto from = _lines[index].filterId
		; thread->asHistory() && !roomOrder(from).empty()) {
		addAction(u"대화방 순서 초기화"_q, [=] {
			setRoomOrder(from, {});
		}, &st::menuIconRestore);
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
	if (y >= i->top + i->height) {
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

QString TreeWidget::tooltipText() const {
	const auto index = lineIndexAt(mapFromGlobal(QCursor::pos()));
	return (index >= 0 && _lines[index].kind == Kind::Topic && !_dragging)
		? _marks.hint(_lines[index].thread.get())
		: QString();
}

QPoint TreeWidget::tooltipPos() const {
	return QCursor::pos();
}

bool TreeWidget::tooltipWindowActive() const {
	return Ui::AppInFocus() && Ui::InFocusChain(window());
}

void TreeWidget::leaveEventHook(QEvent *e) {
	Ui::Tooltip::Hide();
	setHovered(-1);
	stopRipple();
	Ui::RpWidget::leaveEventHook(e);
}

void TreeWidget::mouseMoveEvent(QMouseEvent *e) {
	const auto index = lineIndexAt(e->pos());
	setHovered(index);
	if (index >= 0 && _lines[index].kind == Kind::Topic) {
		Ui::Tooltip::Show(600, this);
	} else {
		Ui::Tooltip::Hide();
	}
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
		_dropChat = nullptr;
		if (index >= 0
			&& visibleRegion().contains(position)
			&& to == _dragFrom
			&& _query.isEmpty() // Hidden chats would lose their place.
			&& !showsOnlyUnread(_dragFrom)) {
			// A topic row stands for its chat.
			const auto &line = _lines[index];
			const auto thread = line.thread.get();
			const auto over = thread ? thread->owningHistory().get() : nullptr;
			if (over && over != _dragHistory) {
				_dropChat = over;
				_dropAfter = (line.kind == Kind::Topic)
					|| (position.y() - line.top > RowHeight() / 2);
			}
		}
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
	_dropChat = nullptr;
	_dragging = false;
	stopDragging();
	update();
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
	const auto nameLeft = Scaled(kPadding) + (line.depth + 1) * Scaled(kIndent);
	if (line.kind == Kind::Section
		&& line.key == SectionKey(line.filterId, "m")
		&& x >= NewBotLeft(width())) {
		// Only BotFather creates bots, it asks for the name next.
		auto &session = _controller->session();
		if (const auto bot = session.data().peerByUsername(u"botfather"_q)) {
			auto message = Api::MessageToSend(
				Api::SendAction(session.data().history(bot)));
			message.textWithTags.text = u"/newbot"_q;
			session.api().sendMessage(std::move(message));
			_controller->showPeerHistory(bot);
		} else {
			_controller->showPeerByLink({ .usernameOrId = u"BotFather"_q });
		}
	} else if (line.kind == Kind::Section) {
		toggleCollapsed(line.key);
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
	const auto beside = std::exchange(_dropChat, nullptr);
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
	} else if (beside) {
		moveChat(history, beside, _dropAfter);
	}
	if (dragged || window) {
		selectActive(); // The press marked a row that was not opened.
	}
	update();
}

} // namespace Dialogs
