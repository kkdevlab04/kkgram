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
	struct Today {
		TimeId day = 0;
		MsgId last = 0; // The topic's last message when asked.
		QString text;
		mtpRequestId request = 0;
	};

	[[nodiscard]] QString today(not_null<Data::ForumTopic*> topic, bool sum);

	const not_null<Main::Session*> _session;
	const Fn<void()> _changed;
	MTP::Sender _api;
	base::flat_map<std::pair<PeerId, MsgId>, Today> _today;
	base::Timer _tick; // "3분" grows and a new day starts at midnight.

};

} // namespace Dialogs::Tree
