// Left-column folder tree: folder sections, BOT subsections, forum topics.
#pragma once

#include "base/unique_qptr.h"
#include "base/timer.h"
#include "base/weak_ptr.h"
#include "data/data_msg_id.h"
#include "data/data_peer_id.h"
#include "dialogs/dialogs_common.h"
#include "ui/effects/animations.h"
#include "ui/rp_widget.h"
#include "ui/widgets/menu/menu_add_action_callback.h"
#include "ui/userpic_view.h"

#include <QtCore/QString>
#include <QtGui/QImage>
#include <QtCore/QStringList>
#include <map>
#include <memory>
#include <set>
#include <tuple>
#include <vector>

class History;
class Painter;
class QKeyEvent;
class QContextMenuEvent;

namespace Ui {
class CrossButton;
class InputField;
class PopupMenu;
class RippleAnimation;
} // namespace Ui

namespace Window {
class SessionController;
} // namespace Window

namespace Data {
class ForumTopic;
class Thread;
} // namespace Data

namespace Dialogs {

class TreeWidget final : public Ui::RpWidget {
public:
	TreeWidget(
		QWidget *parent,
		not_null<Window::SessionController*> controller);
	~TreeWidget();

	// 0 means "all chats": every folder is shown as its own section.
	void setFilter(FilterId filterId);
	void rebuild();

	// Returns true when the key was used by the tree.
	bool processKey(QKeyEvent *e);
	// Row rectangle of the keyboard selection, null when nothing is selected.
	[[nodiscard]] QRect selectedRect() const;
	// Pixels to scroll by while a drag rests near the top or bottom edge.
	[[nodiscard]] rpl::producer<int> scrollRequests() const;

	// Files or messages dragged over the column from outside the tree.
	[[nodiscard]] Data::Thread *updateFromParentDrag(QPoint globalPosition);
	void dragLeft();
	void chooseByDrag(); // The drag rested on a row.

	// Opens the row after (or before) the open chat, as the list is seen.
	bool jump(int delta, bool unreadOnly, bool fromEdge = false);

protected:
	void paintEvent(QPaintEvent *e) override;
	void mousePressEvent(QMouseEvent *e) override;
	void leaveEventHook(QEvent *e) override;
	void mouseMoveEvent(QMouseEvent *e) override;
	void mouseReleaseEvent(QMouseEvent *e) override;
	void contextMenuEvent(QContextMenuEvent *e) override;
	bool eventFilter(QObject *object, QEvent *e) override;

private:
	enum class Kind {
		Section,
		Chat,
		Topic,
	};
	struct Line {
		Kind kind = Kind::Section;
		int depth = 0;
		QString text;
		QString key; // Collapse key for Section and expandable Chat rows.
		FilterId filterId = 0; // Folder the row sits in.
		QString iconKey; // Icon key for Chat rows.
		bool expandable = false;
		bool expanded = false;
		int unread = 0; // From chats and topics that notify.
		int quiet = 0; // From muted ones.
		bool mention = false;
		base::weak_ptr<Data::Thread> thread; // Topics can be deleted.
		int top = 0; // Folders stand apart, so rows are not evenly spaced.
		int left = 0; // Topics share a row, other lines take all of it.
		int width = 0;
	};
	// Identifies a row across rebuilds: folder, collapse key, thread.
	using LineId = std::tuple<FilterId, QString, const void*>;

	[[nodiscard]] static LineId IdOf(const Line &line);
	// Rounded background of a line drawn at the given height.
	[[nodiscard]] static QRect PillRect(const Line &line, int top);
	// Unread badge texts: what notifies and what is muted.
	[[nodiscard]] static std::pair<QString, QString> BadgeLabels(
		const Line &line);
	// Lays topics out in columns under their chat.
	void placeLines();
	// Adds what waits unread in a chat, or in all topics of a forum.
	static void AddCounts(Line &to, not_null<History*> history);
	// "All" / "Unread" above the rows, for accounts with such a folder.
	void setUnreadTab(bool shown);
	void paintTabs();
	// A pinned tab is the one shown when the app starts.
	void openTabsMenu(bool unread, QPoint globalPosition);
	void pinTab(bool unread, bool pin);
	// The box under the tabs: only rows with the typed text stay.
	void setupFilter();
	void applyQuery();
	void clearQuery();
	bool filterKey(QKeyEvent *e);
	void keepMatching();
	[[nodiscard]] int headerHeight() const; // Tabs and the filter box.
	[[nodiscard]] float64 hoverValue(const LineId &id) const;
	void setHovered(int index);
	void startRipple(int index, QPoint position);
	void stopRipple();
	void paintLine(Painter &p, int index, int top);

	[[nodiscard]] int indentDepth(const Line &line) const;
	[[nodiscard]] int lineIndexAt(QPoint position) const;
	[[nodiscard]] bool isCollapsed(const QString &key) const;
	// A folder that leaves out read chats, "Unread".
	[[nodiscard]] bool showsOnlyUnread(FilterId filterId) const;
	void toggleCollapsed(QString key);
	void rebuildSliding(const QString &toggled);
	void loadTopics(not_null<PeerData*> peer);
	void moveSelection(int delta);
	void setSelected(int index);
	// Where the highlight is now, while it moves to the selected row.
	[[nodiscard]] QRect glideRect() const;
	void openLine(int index);
	[[nodiscard]] int lineOf(const Data::Thread *thread) const;
	void selectActive(); // The highlight follows the open chat.
	// "Mark as read" for a folder, the archive or all chats.
	void addMarkReadAction(
		FilterId filterId,
		bool archive,
		const Ui::Menu::MenuCallback &addAction);
	void offerMoveUndo(
		not_null<History*> history,
		FilterId added,
		FilterId removed);
	void saveState();
	void requestOwnBots();
	void moveToFolder(
		not_null<History*> history,
		FilterId from,
		FilterId to);
	[[nodiscard]] QString iconOf(const QString &key) const;
	void setIcon(const QString &key, const QString &icon);
	void openIconMenu(const QString &key);
	// Topic order arranged by hand on this computer, empty when untouched.
	[[nodiscard]] std::vector<MsgId> topicOrder(PeerId peerId) const;
	void setTopicOrder(PeerId peerId, const std::vector<MsgId> &order);
	void updateTopicDrop(QPoint position);
	void updateDrag(QPoint position);
	void updateAutoScroll(QPoint position);
	void stopDragging();
	void cancelDrag();
	void moveTopic(
		not_null<Data::ForumTopic*> moved,
		not_null<Data::ForumTopic*> target,
		bool after);

	const not_null<Window::SessionController*> _controller;
	QWidget * const _host; // The scroll area, the tabs stay at its top.
	Ui::RpWidget *_tabs = nullptr;
	int _tabsHeight = 0; // Zero while there are no tabs.
	Ui::RpWidget *_filterBar = nullptr;
	Ui::InputField *_filter = nullptr;
	Ui::CrossButton *_cancelFilter = nullptr;
	QObject *_filterInput = nullptr;
	QString _preedit; // The syllable still being composed.
	QString _query;
	bool _unreadTab = false;
	Line _tabCounts;
	FilterId _filterId = 0;
	FilterId _shownFilterId = 0; // The one folder whose chats fill the list.
	std::vector<Line> _lines;
	QStringList _collapsed;
	LineId _hovered;
	std::map<LineId, Ui::Animations::Simple> _hoverFades;
	std::unique_ptr<Ui::RippleAnimation> _ripple;
	LineId _rippleId;
	std::map<LineId, int> _slideFrom; // Row tops before the last toggle.
	Ui::Animations::Simple _slide;
	QString _slideKey; // Collapse key that was toggled.
	std::map<PeerId, Ui::PeerUserpicView> _userpics;
	Ui::PeerUserpicView _topicView; // Required by the call, stays empty.
	std::set<PeerId> _watchedForums;
	int _selected = -1;
	LineId _selectedId; // Keeps the same row selected across rebuilds.
	Ui::Animations::Simple _glide;
	QRect _glideFrom;
	std::vector<PeerId> _ownBots;
	History *_dragHistory = nullptr; // Pressed chat row, may become a drag.
	FilterId _dragFrom = 0;
	FilterId _dropFilter = 0;
	base::weak_ptr<Data::Thread> _dragTopic; // Pressed topic row.
	base::weak_ptr<Data::Thread> _dropTopic; // Topic the drop lands next to.
	bool _dropAfter = false;
	base::Timer _autoScroll;
	int _scrollDirection = 0;
	rpl::event_stream<int> _scrollRequests;
	QPoint _pressPosition;
	bool _dragging = false;
	base::unique_qptr<Ui::PopupMenu> _menu;
	LineId _menuId; // The row whose menu is open.
	base::weak_ptr<Data::Thread> _active; // The open chat or topic.
	FilterId _unreadFolder = 0;
};

} // namespace Dialogs
