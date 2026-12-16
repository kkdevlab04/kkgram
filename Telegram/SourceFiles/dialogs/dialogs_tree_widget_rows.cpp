#include "dialogs/dialogs_tree_widget.h"

#include "dialogs/dialogs_tree_widget_common.h"
#include "dialogs/dialogs_view_options.h"
#include "apiwrap.h"
#include "data/data_chat_filters.h"
#include "data/data_folder.h"
#include "data/data_forum.h"
#include "data/data_forum_topic.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "data/data_thread.h"
#include "data/data_user.h"
#include "dialogs/dialogs_entry.h"
#include "dialogs/dialogs_indexed_list.h"
#include "dialogs/dialogs_key.h"
#include "dialogs/dialogs_main_list.h"
#include "dialogs/dialogs_row.h"
#include "history/history.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/fields/input_field.h"
#include "window/window_session_controller.h"
#include "styles/style_dialogs.h"

#include <algorithm>

namespace Dialogs {
using namespace Tree;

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

TreeWidget::LineId TreeWidget::IdOf(const Line &line) {
	return { line.filterId, line.key, line.thread.get() };
}

void TreeWidget::placeLines() {
	// Short names stand three in a row, long ones two and may be cut.
	auto bottom = headerHeight();
	auto used = 0; // Units of the topic row.
	auto row = std::vector<Line*>(); // Cells of that row share its height.
	auto tall = 0;
	const auto closeRow = [&] {
		for (const auto cell : row) {
			cell->height = tall;
		}
		row.clear();
		bottom += std::exchange(tall, 0);
		used = 0;
	};
	const auto stacked = TopicStacked();
	auto before = Kind::Section;
	for (auto &line : _lines) {
		const auto previous = std::exchange(before, line.kind);
		if (line.kind != Kind::Topic) {
			if (used) {
				closeRow();
			}
			if (line.kind == Kind::Section
				&& !line.depth
				&& bottom > headerHeight()) {
				bottom += Scaled(kSectionGap);
			}
			// A room with its topics is one block, set apart from the next.
			line.apart = (line.kind == Kind::Chat)
				&& (previous == Kind::Topic
					|| (previous == Kind::Chat
						&& line.expandable
						&& line.expanded));
			if (line.apart) {
				bottom += Scaled(kRoomGap);
			}
			line.top = bottom;
			line.left = 0;
			line.width = width();
			line.height = RowHeight();
			bottom += line.height;
			continue;
		}
		const auto nameLeft = Scaled(kPadding)
			+ (line.depth + 1) * Scaled(kIndent)
			- st::defaultForumTopicIcon.size
			- 2;
		const auto left = AvatarLeft(nameLeft) - Scaled(4);
		const auto available = std::max(
			width() - Scaled(kTopicRightMargin) - left,
			1);
		const auto unit = available / float64(kRowUnits);
		const auto thirds = available
			>= 3 * Scaled(kTopicCellWidth + 4 * HistoryView::TextZoom());
		const auto &font = (line.unread > 0 || line.quiet > 0)
			? st::semiboldFont
			: st::dialogsTextFont;
		const auto needed = Scaled(4)
			+ AvatarSize()
			+ Scaled(3)
			+ Zoomed(font)->width(TopicLabel(line.text))
			+ MarkSpace(_marks.text(line.thread.get()))
			+ ((line.thread && HasDraft(line.thread.get()))
				? Scaled(kDraftWidth)
				: 0)
			+ Scaled(1);
		const auto fixed = TopicColumns();
		// Stacked cells need only their name, so they fill the width.
		const auto columns = fixed
			? fixed
			: stacked
			? std::clamp(available / Scaled(kTopicCellWidth), 2, 8)
			: (thirds && needed <= int(kRowUnits / 3 * unit))
			? 3
			: 2;
		const auto span = kRowUnits / columns;
		if (used + span > kRowUnits) {
			closeRow();
		}
		line.top = bottom;
		line.left = left + int(used * unit);
		line.width = int((used + span) * unit) - int(used * unit);
		used += span;
		const auto note = line.thread
			&& (HasDraft(line.thread.get())
				|| !_marks.text(line.thread.get()).isEmpty());
		row.push_back(&line);
		tall = std::max(tall, stacked ? StackedHeight(note) : RowHeight());
	}
	if (used) {
		closeRow();
	}
	const auto viewport = parentWidget() ? parentWidget()->height() : 0;
	// Fill the whole scroll viewport, so the space below rows is not black.
	resize(width(), std::max(bottom, viewport));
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

bool TreeWidget::showsOnlyUnread(FilterId filterId) const {
	const auto &list = _controller->session().data().chatsFilters().list();
	const auto i = ranges::find(list, filterId, &Data::ChatFilter::id);
	return filterId
		&& (i != end(list))
		&& (i->flags() & Data::ChatFilter::Flag::NoRead);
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

QStringList TreeWidget::roomOrder(FilterId filterId) const {
	const auto prefix = RoomOrderPrefix(filterId);
	for (const auto &entry : _collapsed) {
		if (entry.startsWith(prefix)) {
			return entry.mid(prefix.size()).split(u',');
		}
	}
	return {};
}

void TreeWidget::setRoomOrder(FilterId filterId, const QStringList &order) {
	const auto prefix = RoomOrderPrefix(filterId);
	_collapsed.removeIf([&](const QString &entry) {
		return entry.startsWith(prefix);
	});
	if (!order.empty()) {
		_collapsed.push_back(prefix + order.join(u','));
	}
	saveState();
	rebuildSliding(QString());
}

void TreeWidget::placeRooms(
		FilterId filterId,
		std::vector<History*> &list) const {
	const auto order = roomOrder(filterId);
	if (order.empty()) {
		return;
	}
	// Hand-placed chats first, new ones keep their order after.
	ranges::stable_sort(list, ranges::less(), [&](History *history) {
		const auto at = order.indexOf(
			QString::number(history->peer->id.value));
		return (at < 0) ? order.size() : at;
	});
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

	// A folder of unread chats repeats the others, "all chats" skips it.
	auto unreadFolder = FilterId(0);
	for (const auto &filter : filters.list()) {
		if (!unreadFolder && showsOnlyUnread(filter.id())) {
			unreadFolder = filter.id();
		}
	}
	const auto filtering = !_query.isEmpty();

	// Each folder is one section; "all chats" shows every folder.
	auto folders = std::vector<FilterId>();
	if (_filterId) {
		folders.push_back(_filterId);
	} else {
		for (const auto &filter : filters.list()) {
			if (!unreadFolder || filter.id() != unreadFolder) {
				folders.push_back(filter.id());
			}
		}
		// "All chats" goes last and keeps only what no folder holds.
		std::stable_partition(begin(folders), end(folders), [](FilterId id) {
			return id != 0;
		});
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
			// Operations rooms put the shared topics in the same cells everywhere.
			const auto shared = std::array{
				u"일반"_q, u"매출"_q, u"신청"_q, u"CS"_q, u"운영"_q, u"에러"_q };
			const auto rank = [&](Data::ForumTopic *topic) {
				return ranges::find(shared, topic->title().trimmed())
					- begin(shared);
			};
			if (ranges::count_if(topics, [&](Data::ForumTopic *topic) {
				const auto value = rank(topic);
				return (value > 0) && (value < int(shared.size()));
			}) >= 3) {
				ranges::stable_sort(topics, ranges::less(), rank);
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
			&& !_filterId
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
		const auto folderCollapsed = !_filterId
			&& !filtering
			&& isCollapsed(folderKey);
		if (!_filterId) {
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
		auto listed = std::vector<History*>();
		for (const auto row : rows) {
			if (const auto history = row->key().entry()->asHistory()) {
				listed.push_back(history);
			}
		}
		if (isBotFolder) {
			// A bot in no folder belongs here too, not with the leftovers.
			for (const auto row : data.chatsList(nullptr)->indexed()->all()) {
				const auto history = row->key().entry()->asHistory();
				const auto user = history ? history->peer->asUser() : nullptr;
				if (user
					&& user->isBot()
					&& !user->isInaccessible()
					&& ranges::none_of(filters.list(), [&](const auto &filter) {
						return filter.id() && history->inChatList(filter.id());
					})) {
					listed.push_back(history);
				}
			}
		}
		placeRooms(filterId, listed);
		for (const auto history : listed) {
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
			addChat(not_null(history), filterId, bot ? bots : chats);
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
			auto mine = std::vector<History*>();
			for (const auto &id : _ownBots) {
				mine.push_back(data.history(id));
			}
			placeRooms(filterId, mine);
			for (const auto history : mine) {
				const auto id = history->peer->id;
				const auto user = history->peer->asUser();
				if (!user || !user->isInaccessible()) { // Deleted ones go.
					placed.emplace(id);
					addChat(not_null(history), filterId, own);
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
		if (!_filterId) {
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
	if (!_filterId
		&& archive
		&& !archive->chatsList()->indexed()->empty()) {
		const auto expanded = filtering || isCollapsed(kArchiveKey);
		auto archived = std::vector<Line>();
		auto stored = std::vector<History*>();
		for (const auto row : archive->chatsList()->indexed()->all()) {
			if (const auto history = row->key().entry()->asHistory()) {
				stored.push_back(history);
			}
		}
		placeRooms(FilterId(0), stored);
		for (const auto history : stored) {
			addChat(not_null(history), FilterId(0), archived);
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
	const auto skip = Scaled(kTabsSkip);
	_filterBar->setGeometry(0, 0, width(), FilterHeight());
	_filter->setGeometry(
		skip,
		Scaled(4),
		std::max(width() - 2 * skip, 0),
		st::dialogsTreeFilter.heightMin);
	_cancelFilter->moveToRight(skip, Scaled(4));
	_filterBar->raise();
	update();
}

int TreeWidget::indentDepth(const Line &line) const {
	return line.depth - (_filterId ? 1 : 0);
}

} // namespace Dialogs
