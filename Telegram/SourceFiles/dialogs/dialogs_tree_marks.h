#pragma once

#include "base/timer.h"
#include "mtproto/sender.h"

namespace Data {
class ForumTopic;
class Thread;
} // namespace Data

namespace Main {
class Session;
} // namespace Main

namespace Dialogs::Tree {

// shortcut: 알림 방은 토픽 이름과 글 첫머리로 알아본다, 형식이 바뀌면 여기.
class Marks final {
public:
	Marks(not_null<Main::Session*> session, Fn<void()> changed);

	[[nodiscard]] QString text(Data::Thread *thread);

private:
	enum class Kind {
		Sales,
		Signups,
		Waiting,
		Alert,
		Status,
	};
	struct Fetched {
		TimeId day = 0;
		MsgId last = 0; // The topic's last message when asked.
		QString text;
		std::vector<MsgId> waiting; // Inquiries nobody answered.
		TimeId alert = 0; // The newest error notice.
		Kind kind = Kind::Sales;
		mtpRequestId request = 0;
	};

	[[nodiscard]] QString fetched(
		not_null<Data::ForumTopic*> topic,
		Kind kind);
	[[nodiscard]] QString waitingText(
		PeerId peerId,
		const std::vector<MsgId> &waiting) const;
	void tick();

	const not_null<Main::Session*> _session;
	const Fn<void()> _changed;
	MTP::Sender _api;
	base::flat_map<std::pair<PeerId, MsgId>, Fetched> _fetched;
	base::Timer _tick; // "3분" grows and a new day starts at midnight.

};

} // namespace Dialogs::Tree
