// Left-column folder tree: folder sections, BOT subsections, forum topics.
#include "dialogs/dialogs_tree_widget.h"

#include "dialogs/dialogs_tree_widget_common.h"
#include "dialogs/dialogs_view_options.h"
#include "apiwrap.h"
#include "data/data_changes.h"
#include "data/data_forum_topic.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "data/data_thread.h"
#include "data/data_user.h"
#include "history/history.h"
#include "main/main_session.h"
#include "main/main_session_settings.h"
#include "settings.h"
#include "ui/effects/ripple_animation.h"
#include "ui/painter.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/menu/menu_add_action_callback_factory.h"
#include "ui/widgets/popup_menu.h"
#include "window/window_session_controller.h"
#include "styles/style_chat.h" // popupMenuExpandedSeparator
#include "styles/style_dialogs.h"
#include "styles/style_menu_icons.h"

#include <QtCore/QFile>
#include <QtGui/QCursor>
#include <QtGui/QGuiApplication>
#include <QtGui/QInputMethod>
#include <QtGui/QInputMethodEvent>
#include <QtGui/QKeyEvent>
#include <QtGui/QMouseEvent>
#include <QtWidgets/QTextEdit>

#include <algorithm>

namespace Dialogs {
namespace {

using namespace Tree;

// Icons a folder section can be marked with, picked from its header.
const auto kIcons = QStringList{
	u"📁"_q, u"💼"_q, u"🏠"_q, u"🤖"_q, u"📌"_q, u"⭐"_q,
	u"📢"_q, u"💬"_q, u"🔔"_q, u"🗂"_q, u"✅"_q, u"🔒"_q,
};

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

} // namespace

using namespace Tree;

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

int TreeWidget::headerHeight() const {
	return _tabsHeight + FilterHeight();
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

} // namespace Dialogs
