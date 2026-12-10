#include "dialogs/dialogs_tree_marks.h"

#include "apiwrap.h"
#include "base/unixtime.h"
#include "data/data_forum_topic.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "data/data_thread.h"
#include "data/data_user.h"
#include "history/history.h"
#include "history/history_item.h"
#include "main/main_session.h"

#include <QtCore/QRegularExpression>

namespace Dialogs::Tree {
namespace {

constexpr auto kLimit = 100;
constexpr auto kKorea = TimeId(9 * 3600); // Whatever the PC clock zone says.
constexpr auto kDay = TimeId(86400);

[[nodiscard]] TimeId TodayStart() {
	const auto now = base::unixtime::now() + kKorea;
	return now - (now % kDay) - kKorea;
}

// What the portal bot's last word starts with.
[[nodiscard]] QString PortalMark(const QString &text) {
	for (const auto &mark : {
		u"✅"_q,
		u"📥"_q,
		u"⏳"_q,
		u"⚠"_q,
		u"❌"_q,
	}) {
		if (text.startsWith(mark)) {
			return mark;
		}
	}
	return QString();
}

[[nodiscard]] QString Age(TimeId date) {
	const auto seconds = std::max(base::unixtime::now() - date, TimeId(0));
	return (seconds < 60)
		? u"방금"_q
		: (seconds < 3600)
		? u"%1분"_q.arg(seconds / 60)
		: (seconds < kDay)
		? u"%1시간"_q.arg(seconds / 3600)
		: u"%1일"_q.arg(seconds / kDay);
}

[[nodiscard]] QString Money(int64 won) {
	if (won < 10000) {
		return won ? u"%1원"_q.arg(won) : QString();
	}
	auto result = QString::number(won / 10000., 'f', 1);
	if (result.endsWith(u".0"_q)) {
		result.chop(2);
	}
	return result + u"만"_q;
}

[[nodiscard]] bool IsSale(const QString &text) {
	return !text.contains(u"요약"_q)
		&& !text.contains(u"환불"_q)
		&& !text.contains(u"취소"_q);
}

// The first amount of a notice is what was paid, the net comes after.
[[nodiscard]] int64 Won(const QString &text) {
	static const auto kWon = QRegularExpression(u"([0-9][0-9,]*)\\s*원"_q);
	return kWon.match(text).captured(1).remove(QChar(',')).toLongLong();
}

[[nodiscard]] double Cad(const QString &text) {
	static const auto kCad = QRegularExpression(u"([0-9][0-9.]*)\\s*CAD"_q);
	return kCad.match(text).captured(1).toDouble();
}

} // namespace

Marks::Marks(not_null<Main::Session*> session, Fn<void()> changed)
: _session(session)
, _changed(std::move(changed))
, _api(&session->mtp())
, _tick([=] { _changed(); }) {
	_tick.callEach(60 * crl::time(1000));
}

QString Marks::text(Data::Thread *thread) {
	const auto topic = thread ? thread->asTopic() : nullptr;
	if (!topic) {
		return QString();
	}
	const auto title = topic->title().trimmed();
	if (title == u"매출"_q) {
		return today(topic, true);
	} else if (title == u"신청"_q) {
		return today(topic, false);
	}
	const auto item = topic->lastMessage();
	const auto user = item ? item->from()->asUser() : nullptr;
	if (!user || !user->isBot()) {
		return QString(); // A person had the last word, nothing waits.
	}
	const auto &text = item->originalText().text;
	if (Data::IsPortalLinkTopic(
			topic->history()->peer->id,
			topic->rootId())) {
		return PortalMark(text);
	} else if (title == u"에러"_q) {
		return Age(item->date());
	} else if (title == u"CS"_q
		// Answering happens elsewhere: any reaction or reply clears it.
		&& (text.contains(u"문의"_q) || text.contains(u"CS 메일"_q))
		&& item->reactions().empty()) {
		return u"⏳"_q;
	}
	return QString();
}

QString Marks::today(not_null<Data::ForumTopic*> topic, bool sum) {
	const auto peer = topic->history()->peer;
	const auto rootId = topic->rootId();
	const auto key = std::make_pair(peer->id, rootId);
	const auto item = topic->lastMessage();
	const auto last = item ? item->id : MsgId();
	const auto day = TodayStart();

	auto &entry = _today[key];
	if (entry.day != day) {
		entry.text = QString();
	} else if (entry.last == last) {
		return entry.text;
	}
	if (entry.request) {
		return entry.text;
	}
	entry.day = day;
	entry.last = last;
	entry.request = _api.request(MTPmessages_GetReplies(
		peer->input(),
		MTP_int(rootId),
		MTP_int(0), // offset_id
		MTP_int(0), // offset_date
		MTP_int(0), // add_offset
		MTP_int(kLimit),
		MTP_int(0), // max_id
		MTP_int(0), // min_id
		MTP_long(0) // hash
	)).done([=](const MTPmessages_Messages &result) {
		auto total = int64();
		auto cad = 0.;
		auto count = 0;
		result.match([](const MTPDmessages_messagesNotModified &) {
		}, [&](const auto &data) {
			_session->data().processUsers(data.vusers());
			for (const auto &message : data.vmessages().v) {
				if (message.type() != mtpc_message) {
					continue;
				}
				const auto &fields = message.c_message();
				const auto from = fields.vfrom_id()
					? _session->data().userLoaded(
						peerToUser(peerFromMTP(*fields.vfrom_id())))
					: nullptr;
				if (fields.vdate().v < day || !from || !from->isBot()) {
					continue;
				}
				const auto text = qs(fields.vmessage());
				if (sum) {
					if (IsSale(text)) {
						total += Won(text);
						cad += Cad(text);
					}
				} else if (!text.contains(u"요약"_q)) {
					++count;
				}
			}
		});
		auto &entry = _today[key];
		entry.request = 0;
		const auto foreign = (cad > 0.)
			? u"C$%1"_q.arg(cad, 0, 'f', 2)
			: QString();
		entry.text = sum
			? (Money(total) + ' ' + foreign).trimmed()
			: count
			? u"+%1"_q.arg(count)
			: QString();
		_changed();
	}).fail([=] {
		_today[key].request = 0; // Asked again with the next message.
	}).send();
	return entry.text;
}

} // namespace Dialogs::Tree
