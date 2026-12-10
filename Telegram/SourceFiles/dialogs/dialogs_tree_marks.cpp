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
constexpr auto kWaitingFor = 7 * kDay; // Older inquiries are let go.

[[nodiscard]] TimeId TodayStart() {
	const auto now = base::unixtime::now() + kKorea;
	return now - (now % kDay) - kKorea;
}

// Some services report errors through a person's account.
[[nodiscard]] bool IsAlert(const QString &text) {
	for (const auto &mark : {
		u"\U0001F534"_q,
		u"\U0001F7E0"_q,
		u"\U0001F7E1"_q,
		u"\u26A0"_q,
		u"\U0001F6A8"_q,
		u"\u274C"_q,
	}) {
		if (text.startsWith(mark)) {
			return true;
		}
	}
	return false;
}

// What a bot's last word starts with.
[[nodiscard]] QString StatusMark(const QString &text) {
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

[[nodiscard]] QString Ago(TimeId date) {
	const auto age = Age(date);
	return (age == u"방금"_q) ? age : (age + u" 전"_q);
}

[[nodiscard]] QString FirstLine(const QString &text) {
	constexpr auto kLength = 60;
	const auto line = text.section(QChar('\n'), 0, 0).trimmed();
	return (line.size() > kLength) ? (line.left(kLength) + u"…"_q) : line;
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
, _tick([=] { tick(); }) {
	_tick.callEach(60 * crl::time(1000));
}

QString Marks::text(Data::Thread *thread) {
	const auto topic = thread ? thread->asTopic() : nullptr;
	if (!topic) {
		return QString();
	}
	const auto title = topic->title().trimmed();
	if (title == u"매출"_q) {
		return fetched(topic, Kind::Sales);
	} else if (title == u"신청"_q) {
		return fetched(topic, Kind::Signups);
	} else if (title == u"CS"_q) {
		return fetched(topic, Kind::Waiting);
	} else if (title == u"에러"_q) {
		return fetched(topic, Kind::Alert);
	} else if (title == u"개발"_q || title == u"보고"_q) {
		return fetched(topic, Kind::Status);
	}
	const auto item = topic->lastMessage();
	const auto user = item ? item->from()->asUser() : nullptr;
	if (!user
		|| !user->isBot()
		|| !Data::IsPortalLinkTopic(
			topic->history()->peer->id,
			topic->rootId())) {
		return QString(); // A person had the last word, nothing waits.
	}
	return StatusMark(item->originalText().text);
}

QString Marks::hint(Data::Thread *thread) {
	const auto mark = text(thread);
	if (mark.isEmpty()) {
		return QString();
	}
	const auto topic = thread->asTopic();
	const auto peerId = topic->history()->peer->id;
	const auto i = _fetched.find({ peerId, topic->rootId() });
	if (i == end(_fetched)) { // A link topic: the bot's last word.
		const auto item = topic->lastMessage();
		return FirstLine(item->originalText().text)
			+ '\n'
			+ Ago(item->date());
	}
	const auto &entry = i->second;
	if (entry.kind == Kind::Waiting) {
		const auto dates = unanswered(peerId, entry);
		return u"답 안 한 문의 %1건 (최근 7일)\n가장 오래된 것: %2"_q
			.arg(dates.size())
			.arg(Ago(ranges::min(dates)));
	}
	return entry.noted
		? (entry.note + '\n' + Ago(entry.noted))
		: entry.note;
}

std::vector<TimeId> Marks::unanswered(
		PeerId peerId,
		const Fetched &entry) const {
	auto result = std::vector<TimeId>();
	for (const auto &[id, date] : entry.waiting) {
		const auto item = _session->data().message(peerId, id);
		if (!item || item->reactions().empty()) { // A reaction answers.
			result.push_back(date);
		}
	}
	return result;
}

// Reactions given elsewhere to unloaded messages come with a new request.
void Marks::tick() {
	for (auto &[key, entry] : _fetched) {
		if (entry.kind == Kind::Waiting) {
			entry.last = MsgId(-1);
		}
	}
	_changed();
}

QString Marks::fetched(not_null<Data::ForumTopic*> topic, Kind kind) {
	const auto peer = topic->history()->peer;
	const auto rootId = topic->rootId();
	const auto key = std::make_pair(peer->id, rootId);
	const auto item = topic->lastMessage();
	const auto last = item ? item->id : MsgId();
	const auto day = TodayStart();

	auto &entry = _fetched[key];
	entry.kind = kind;
	const auto shown = [&] {
		const auto &now = _fetched[key];
		const auto count = (kind == Kind::Waiting)
			? int(unanswered(peer->id, now).size())
			: 0;
		return (kind == Kind::Waiting)
			? (!count
				? QString()
				: (count == 1)
				? u"⏳"_q
				: u"⏳%1"_q.arg(count))
			: (kind != Kind::Alert)
			? now.text
			: now.alert
			? Age(now.alert)
			: QString();
	};
	if (entry.day != day) {
		entry.text = QString();
	} else if (entry.last == last) {
		return shown();
	}
	if (entry.request) {
		return shown();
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
		auto replied = base::flat_set<MsgId>();
		auto waiting = std::vector<std::pair<MsgId, TimeId>>();
		auto alert = TimeId();
		auto sales = 0;
		auto noted = TimeId();
		auto note = QString();
		auto failures = QStringList();
		auto status = QString();
		auto jobs = base::flat_set<QString>();
		const auto since = base::unixtime::now() - kWaitingFor;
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
				const auto bot = from && from->isBot();
				const auto reply = fields.vreply_to();
				if (!bot && reply && reply->type() == mtpc_messageReplyHeader) {
					const auto &header = reply->c_messageReplyHeader();
					if (const auto to = header.vreply_to_msg_id()) {
						replied.emplace(to->v); // Newest first: seen before it.
					}
				}
				if (kind == Kind::Alert) {
					if (!alert && (bot || IsAlert(qs(fields.vmessage())))) {
						alert = noted = fields.vdate().v;
						note = FirstLine(qs(fields.vmessage()));
					}
					continue;
				} else if (kind == Kind::Status) {
					const auto text = bot ? qs(fields.vmessage()) : QString();
					const auto mark = StatusMark(text);
					if (mark.isEmpty()) {
						continue;
					}
					auto job = text.section(QChar('\n'), 0, 0).mid(mark.size());
					job.removeIf([](QChar ch) { return ch.isDigit(); });
					if (jobs.emplace(job).second) { // Its newest word.
						if (status.isEmpty()) {
							status = mark;
							noted = fields.vdate().v;
							note = FirstLine(text);
						}
						if (mark == u"\u274C"_q
							&& fields.vdate().v >= base::unixtime::now() - kDay) {
							failures.push_back(FirstLine(text));
						}
					}
					continue;
				}
				const auto start = (kind == Kind::Waiting) ? since : day;
				if (fields.vdate().v < start || !bot) {
					continue;
				}
				const auto text = qs(fields.vmessage());
				if (kind == Kind::Sales) {
					if (IsSale(text) && (Won(text) || Cad(text) > 0.)) {
						++sales;
						total += Won(text);
						cad += Cad(text);
					}
				} else if (text.contains(u"요약"_q)) {
					continue;
				} else if (kind == Kind::Signups) {
					++count;
				} else if (const auto reactions = fields.vreactions()
					; (text.contains(u"문의"_q) || text.contains(u"CS 메일"_q))
					&& (!reactions || reactions->data().vresults().v.isEmpty())
					&& !replied.contains(MsgId(fields.vid().v))) {
					waiting.emplace_back(
						MsgId(fields.vid().v),
						fields.vdate().v);
				}
			}
		});
		if (const auto failed = int(failures.size())) {
			// A later success of another job does not hide it.
			status = u"\u274C"_q
				+ ((failed > 1) ? QString::number(failed) : QString());
			note = u"24시간 안 실패 %1건\n"_q.arg(failed)
				+ failures.join(QChar('\n'));
			noted = 0;
		}
		auto &entry = _fetched[key];
		entry.request = 0;
		entry.waiting = std::move(waiting);
		entry.alert = alert;
		const auto foreign = (cad > 0.)
			? u"C$%1"_q.arg(cad, 0, 'f', 2)
			: QString();
		entry.text = (kind == Kind::Status)
			? status
			: (kind == Kind::Sales)
			? (Money(total) + ' ' + foreign).trimmed()
			: count
			? u"+%1"_q.arg(count)
			: QString();
		if (kind == Kind::Sales) {
			note = u"오늘 결제 %1건: %2"_q.arg(sales).arg(entry.text);
		} else if (kind == Kind::Signups) {
			note = u"오늘 신청 %1건"_q.arg(count);
		} else if (kind == Kind::Alert) {
			note = u"마지막 에러\n"_q + note;
		}
		entry.note = note;
		entry.noted = noted;
		_changed();
	}).fail([=] {
		_fetched[key].request = 0; // Asked again with the next message.
	}).send();
	return shown();
}

} // namespace Dialogs::Tree
