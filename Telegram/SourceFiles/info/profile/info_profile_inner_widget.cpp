/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "info/profile/info_profile_inner_widget.h"

#include "api/api_chat_participants.h"
#include "api/api_peer_photo.h"
#include "apiwrap.h"
#include "chat_helpers/compose/compose_show.h"
#include "data/data_changes.h"
#include "data/data_channel.h"
#include "data/data_chat.h"
#include "data/notify/data_notify_settings.h"
#include "data/data_file_origin.h"
#include "data/data_forum_topic.h"
#include "data/data_peer.h"
#include "data/data_photo.h"
#include "data/data_saved_sublist.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "info/profile/tabs/adapters/info_profile_tab_chats.h"
#include "main/main_session.h"
#include "ui/abstract_button.h"
#include "ui/painter.h"
#include "info/profile/tabs/adapters/info_profile_tab_media.h"
#include "info/profile/tabs/adapters/info_profile_tab_members.h"
#include "info/profile/tabs/adapters/info_profile_tab_peer_lists.h"
#include "info/profile/tabs/adapters/info_profile_tab_polls.h"
#include "info/profile/tabs/adapters/info_profile_tab_saved.h"
#include "info/profile/tabs/adapters/info_profile_tab_stories.h"
#include "info/profile/tabs/info_profile_tabs_host.h"
#include "info/profile/info_profile_actions.h"
#include "info/profile/info_profile_bot_media_previews.h"
#include "info/profile/info_profile_icon.h"
#include "info/profile/info_profile_members.h"
#include "info/profile/info_profile_shared_media_classic.h"
#include "info/profile/info_profile_top_bar.h"
#include "info/profile/info_profile_values.h"
#include "info/profile/info_profile_widget.h"
#include "info/saved/info_saved_music_widget.h"
#include "info/info_controller.h"
#include "info/info_memento.h"
#include "info/info_wrap_widget.h"
#include "info_profile_actions.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "ui/text/custom_emoji_helper.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/labels.h"
#include "ui/widgets/scroll_area.h"
#include "ui/widgets/shadow.h"
#include "ui/wrap/fade_wrap.h"
#include "ui/wrap/slide_wrap.h"
#include "ui/wrap/vertical_layout.h"
#include "ui/new_badges.h"
#include "ui/painter.h"
#include "ui/ui_utility.h"
#include "ui/vertical_list.h"
#include "ui/widgets/popup_menu.h"
#include "window/window_session_controller.h"
#include "window/window_session_controller_link_info.h"

#include "styles/style_info.h"
#include "styles/style_menu_icons.h"

#include <QtCore/QMimeData>
#include <QtCore/QRegularExpression>
#include <QtGui/QClipboard>
#include <QtGui/QGuiApplication>

namespace Info {
namespace Profile {

namespace {

// Notifications row in the info panel: a click mutes or unmutes the chat.
class NotifyRow final : public Ui::AbstractButton {
public:
	NotifyRow(QWidget *parent, not_null<PeerData*> peer)
	: AbstractButton(parent)
	, _peer(peer) {
		resize(parent->width(), kHeight);
		setClickedCallback([=] {
			const auto wasMuted = _peer->owner().notifySettings().isMuted(
				_peer);
			_peer->owner().notifySettings().update(
				_peer,
				Data::MuteValue{
					.unmute = wasMuted,
					.forever = !wasMuted,
				});
		});
		_peer->session().changes().peerUpdates(
			_peer,
			Data::PeerUpdate::Flag::Notifications
		) | rpl::on_next([=] {
			update();
		}, lifetime());
	}

protected:
	void paintEvent(QPaintEvent *e) override {
		auto p = Painter(this);
		p.fillRect(e->rect(), st::windowBg);
		if (isOver()) {
			p.fillRect(e->rect(), st::windowBgOver);
		}
		p.setFont(st::normalFont);
		p.setPen(st::windowFg);
		p.drawText(
			QRect(kPadding, 0, width() - 2 * kPadding, height()),
			Qt::AlignLeft | Qt::AlignVCenter,
			tr::lng_profile_notify_row(tr::now));
		const auto muted = _peer->owner().notifySettings().isMuted(_peer);
		p.setPen(st::windowSubTextFg);
		p.drawText(
			QRect(kPadding, 0, width() - 2 * kPadding, height()),
			Qt::AlignRight | Qt::AlignVCenter,
			muted
				? tr::lng_profile_notify_off(tr::now)
				: tr::lng_profile_notify_on(tr::now));
	}

private:
	static constexpr auto kHeight = 40;
	static constexpr auto kPadding = 16;

	const not_null<PeerData*> _peer;

};

// A title on the left, the value a click copies on the right.
class CopyRow : public Ui::AbstractButton {
public:
	CopyRow(
		QWidget *parent,
		not_null<Window::SessionController*> window,
		const QString &label,
		const QString &value)
	: AbstractButton(parent)
	, _window(window)
	, _label(label)
	, _value(value) {
		setAccessibleName(label + ' ' + value);
		setClickedCallback([=] {
			QGuiApplication::clipboard()->setText(_value);
			_window->showToast(u"복사했어요: "_q + _value);
		});
	}

protected:
	int resizeGetHeight(int newWidth) override {
		const auto height = QFontMetrics(st::normalFont->f).boundingRect(
			QRect(0, 0, newWidth - kValueLeft - kPadding, 1000),
			Qt::TextWrapAnywhere,
			shown()).height();
		return std::max(height, st::normalFont->height) + 2 * kSkip;
	}

	void paintEvent(QPaintEvent *e) override {
		auto p = Painter(this);
		if (isOver()) {
			auto hq = PainterHighQualityEnabler(p);
			p.setPen(Qt::NoPen);
			p.setBrush(st::windowBgRipple);
			p.drawRoundedRect(rect().marginsRemoved({ 4, 0, 4, 0 }), 4, 4);
		}
		p.setFont(st::normalFont);
		p.setPen(st::windowSubTextFg);
		p.drawText(kPadding, kSkip + st::normalFont->ascent, _label);
		p.setPen(copyable() ? st::windowActiveTextFg : st::windowSubTextFg);
		p.drawText(
			QRect(
				kValueLeft,
				kSkip,
				width() - kValueLeft - kPadding,
				height() - kSkip),
			Qt::TextWrapAnywhere,
			shown());
	}

	[[nodiscard]] virtual QString shown() const {
		return _value;
	}
	[[nodiscard]] virtual bool copyable() const {
		return true;
	}

	static constexpr auto kSkip = 4;
	static constexpr auto kPadding = 12;
	static constexpr auto kValueLeft = 82;

	const not_null<Window::SessionController*> _window;
	const QString _label;
	const QString _value;

};

// Shown on screen by request, but never written to disk or to the log.
class BotKeyRow : public CopyRow {
public:
	BotKeyRow(
		QWidget *parent,
		not_null<Window::SessionController*> window,
		not_null<UserData*> bot)
	: CopyRow(parent, window, u"API 키"_q, QString())
	, _id(QString::number(peerToUser(bot->id).bare)) {
		setAccessibleName(u"API 키 복사"_q);
		setClickedCallback([=] {
			if (_key.isEmpty()) {
				requestKey();
				return;
			}
			copySecret(_key);
			_window->showToast(u"API 키를 복사했어요. 남에게 보내지 마세요."_q);
		});
		requestKey();
	}

protected:
	QString shown() const override {
		return _key.isEmpty() ? _status : _key;
	}
	bool copyable() const override {
		return !_key.isEmpty();
	}
	[[nodiscard]] QString key() const {
		return _key;
	}
	[[nodiscard]] QString status() const {
		return _status;
	}

private:
	void setStatus(const QString &status) {
		_status = status;
		if (width() > 0) {
			resizeToWidth(width());
		}
		update();
	}

protected:
	void requestKey() {
		const auto session = &_window->session();
		const auto father = session->data().userLoaded(
			UserId(BareId(93372553)));
		if (!father) {
			setStatus(u"BotFather 대화를 연 뒤 눌러 주세요."_q);
			return;
		}
		setStatus(u"불러오는 중…"_q);
		session->api().request(MTPmessages_Search(
			MTP_flags(MTPmessages_Search::Flags()),
			father->input(),
			MTP_string(_id),
			MTP_inputPeerEmpty(),
			MTP_inputPeerEmpty(),
			MTP_vector<MTPReaction>(),
			MTP_int(0),
			MTP_inputMessagesFilterEmpty(),
			MTP_int(0),
			MTP_int(0),
			MTP_int(0),
			MTP_int(0),
			MTP_int(20),
			MTP_int(0),
			MTP_int(0),
			MTP_long(0)
		)).done(crl::guard(this, [=](const MTPmessages_Messages &result) {
			_key = findKey(result);
			setStatus(u"BotFather 대화에서 키를 못 찾았어요."_q);
		})).fail(crl::guard(this, [=] {
			setStatus(u"가져오지 못했어요. 눌러서 다시."_q);
		})).send();
	}

	static void copySecret(const QString &text) {
		auto data = std::make_unique<QMimeData>();
		data->setText(text);
		for (const auto name : {
			"ExcludeClipboardContentFromMonitorProcessing",
			"CanIncludeInClipboardHistory",
			"CanUploadToCloudClipboard",
		}) {
			data->setData(
				u"application/x-qt-windows-mime;value=\"%1\""_q.arg(name),
				QByteArray(4, char(0)));
		}
		QGuiApplication::clipboard()->setMimeData(data.release());
	}

private:
	// Newest first, so a reissued key wins over the old one.
	[[nodiscard]] QString findKey(const MTPmessages_Messages &result) const {
		const auto pattern = QRegularExpression(
			u"(?<!\\d)%1:[A-Za-z0-9_-]{30,}"_q.arg(_id));
		auto found = QString();
		result.match([](const MTPDmessages_messagesNotModified &) {
		}, [&](const auto &data) {
			for (const auto &message : data.vmessages().v) {
				message.match([&](const MTPDmessage &data) {
					const auto match = pattern.match(qs(data.vmessage()));
					if (found.isEmpty() && match.hasMatch()) {
						found = match.captured();
					}
				}, [](const auto &) {
				});
			}
		});
		return found;
	}

	const QString _id;
	QString _key;
	QString _status;

};

// Everything about an own bot in one paste, the key included.
class BotCopyAllRow final : public BotKeyRow {
public:
	BotCopyAllRow(
		QWidget *parent,
		not_null<Window::SessionController*> window,
		not_null<UserData*> bot)
	: BotKeyRow(parent, window, bot) {
		setAccessibleName(u"봇 정보 전체 복사"_q);
		setClickedCallback([=] {
			if (key().isEmpty()) {
				_window->showToast(status());
				requestKey();
				return;
			}
			copySecret(u"봇 이름: %1\n봇 ID: %2\n유저네임: @%3\nAPI 키: %4"_q.arg(
				bot->name(),
				QString::number(peerToUser(bot->id).bare),
				bot->username(),
				key()));
			_window->showToast(
				u"API 키까지 전부 복사했어요. 붙여넣는 곳을 확인하세요."_q);
		});
	}

protected:
	int resizeGetHeight(int newWidth) override {
		return kHeight;
	}

	void paintEvent(QPaintEvent *e) override {
		auto p = Painter(this);
		p.fillRect(e->rect(), isOver() ? st::windowBgOver : st::windowBg);
		st::menuIconCopy.paint(
			p,
			kIconLeft,
			(height() - st::menuIconCopy.height()) / 2,
			width());
		p.setFont(st::normalFont);
		p.setPen(st::windowFg);
		p.drawText(
			QRect(kTextLeft, 0, width() - kTextLeft, height()),
			Qt::AlignLeft | Qt::AlignVCenter,
			u"전체 복사"_q);
	}

private:
	static constexpr auto kHeight = 40;
	static constexpr auto kIconLeft = 24;
	static constexpr auto kTextLeft = 79;

};

// The bots of a group (or a bot's own chat) with their IDs.
[[nodiscard]] Ui::VerticalBlocks::Part MakeBotsPart(
		not_null<QWidget*> parent,
		not_null<Window::SessionController*> window,
		not_null<PeerData*> peer,
		MsgId topicRootId) {
	auto wrap = object_ptr<Ui::SlideWrap<Ui::VerticalLayout>>(
		parent,
		object_ptr<Ui::VerticalLayout>(parent));
	const auto raw = wrap.data();
	const auto inner = raw->entity();
	raw->toggle(false, anim::type::instant);

	peer->session().changes().peerFlagsValue(
		peer,
		Data::PeerUpdate::Flag::Members | Data::PeerUpdate::Flag::FullInfo
	) | rpl::on_next([=] {
		auto bots = std::vector<not_null<UserData*>>();
		if (const auto user = peer->asUser()) {
			if (user->isBot()) {
				bots.push_back(user);
			}
		} else if (const auto chat = peer->asChat()) {
			for (const auto &member : chat->participants) {
				if (member->isBot()) {
					bots.push_back(member);
				}
			}
		} else if (const auto group = peer->asMegagroup()) {
			for (const auto &bot : group->mgInfo->bots) {
				bots.push_back(bot);
			}
		}
		bots.erase(
			ranges::remove_if(bots, [](not_null<UserData*> bot) {
				return bot->isInaccessible(); // Deleted ones go.
			}),
			end(bots));
		ranges::sort(bots, ranges::less(), [](not_null<UserData*> bot) {
			return bot->name();
		});
		while (inner->count()) {
			delete inner->widgetAt(0);
		}
		const auto addBox = [&] {
			const auto box = inner->add(
				object_ptr<Ui::VerticalLayout>(inner),
				QMargins(12, 4, 12, 4));
			box->paintRequest() | rpl::on_next([=] {
				auto p = QPainter(box);
				auto hq = PainterHighQualityEnabler(p);
				p.setPen(Qt::NoPen);
				p.setBrush(st::windowBgOver);
				p.drawRoundedRect(box->rect(), 8, 8);
			}, box->lifetime());
			Ui::AddSkip(box, 6);
			return box;
		};
		const auto addTitle = [](
				not_null<Ui::VerticalLayout*> to,
				const QString &text,
				bool strong) {
			const auto title = to->add(object_ptr<Ui::FixedHeightWidget>(
				to,
				st::normalFont->height + 8));
			title->paintRequest() | rpl::on_next([=] {
				auto p = Painter(title);
				const auto &font = strong ? st::semiboldFont : st::normalFont;
				p.setFont(font);
				p.setPen(strong ? st::windowFg : st::windowSubTextFg);
				p.drawText(
					12,
					4 + font->ascent,
					font->elided(text, title->width() - 24));
			}, title->lifetime());
		};
		if (!peer->isUser()) {
			const auto chatId = peer->isChat()
				? -int64(peerToChat(peer->id).bare)
				: -(1'000'000'000'000LL + int64(peerToChannel(peer->id).bare));
			const auto box = addBox();
			box->add(object_ptr<CopyRow>(
				box,
				window,
				u"채팅 ID"_q,
				QString::number(chatId)));
			if (topicRootId) {
				box->add(object_ptr<CopyRow>(
					box,
					window,
					u"토픽 ID"_q,
					QString::number(topicRootId.bare)));
			}
			Ui::AddSkip(box, 6);
		}
		if (!bots.empty()) {
			addTitle(
				inner,
				u"봇 %1개 · 파란 글씨를 누르면 복사·열기"_q.arg(bots.size()),
				false);
			for (const auto &bot : bots) {
				const auto box = addBox();
				addTitle(box, bot->name(), true);
				box->add(object_ptr<CopyRow>(
					box,
					window,
					u"ID"_q,
					QString::number(peerToUser(bot->id).bare)));
				if (const auto name = bot->username(); !name.isEmpty()) {
					box->add(object_ptr<CopyRow>(
						box,
						window,
						u"유저네임"_q,
						'@' + name));
				}
				if (bot->botInfo && bot->botInfo->canEditInformation) {
					box->add(object_ptr<BotKeyRow>(box, window, bot));
					// Only BotFather deletes bots, this opens its menu there.
					box->add(object_ptr<CopyRow>(
						box,
						window,
						u"관리"_q,
						u"삭제·설정 열기"_q
					))->setClickedCallback([=, start = bot->username()] {
						window->showPeerByLink({
							.usernameOrId = u"BotFather"_q,
							.resolveType = Window::ResolveType::BotStart,
							.startToken = start,
						});
					});
				}
				Ui::AddSkip(box, 6);
			}
		}
		inner->resizeToWidth(inner->width());
		raw->toggle(inner->count() > 0, anim::type::instant);
	}, raw->lifetime());

	if (const auto group = peer->asMegagroup()) {
		peer->session().api().chatParticipants().requestBots(group);
	} else if (peer->isChat()) {
		peer->session().api().requestFullPeer(peer);
	}
	return {
		.widget = std::move(wrap),
		.shown = raw->toggledValue(),
	};
}

constexpr auto kMembersInlineMax = 5;

[[nodiscard]] rpl::producer<bool> MembersInTabValue(not_null<PeerData*> peer) {
	const auto channel = peer->asChannel();
	return MembersCountValue(
		peer
	) | rpl::filter([=](int count) {
		return (count > 0) && (!channel || channel->membersCountKnown());
	}) | rpl::map([](int count) {
		return (count > kMembersInlineMax);
	}) | rpl::take(1);
}

void AddUnofficialSecurityRiskWarning(
		not_null<Ui::VerticalLayout*> layout,
		not_null<UserData*> user) {
	const auto wrap = layout->add(
		object_ptr<Ui::SlideWrap<Ui::VerticalLayout>>(
			layout,
			object_ptr<Ui::VerticalLayout>(layout)));
	const auto content = wrap->entity();
	user->session().changes().peerFlagsValue(
		user,
		Data::PeerUpdate::Flag::FullInfo
	) | rpl::on_next([=] {
		while (content->count()) {
			delete content->widgetAt(0);
		}
		const auto risk = user->unofficialSecurityRisk();
		if (risk) {
			auto helper = Ui::Text::CustomEmojiHelper();
			auto icon = helper.paletteDependent(Ui::AttentionMarkEmoji());
			auto label = object_ptr<Ui::FlatLabel>(
				content,
				tr::lng_profile_unofficial_warning(
					lt_icon,
					rpl::single(std::move(icon)),
					lt_name,
					rpl::single(TextWithEntities{ user->firstName }),
					tr::marked),
				st::defaultDividerLabel.label,
				st::defaultPopupMenu,
				helper.context([=] { content->update(); }));
			content->add(object_ptr<Ui::DividerLabel>(
				content,
				std::move(label),
				st::defaultBoxDividerLabelPadding,
				st::defaultDividerLabel.bar,
				RectParts()));
		}
		content->resizeToWidth(content->width());
		wrap->toggle(risk, anim::type::instant);
	}, content->lifetime());
}

} // namespace

InnerWidget::InnerWidget(
	QWidget *parent,
	not_null<Controller*> controller,
	Origin origin)
: RpWidget(parent)
, _controller(controller)
, _peer(_controller->key().peer())
, _migrated(_controller->migrated())
, _topic(_controller->key().topic())
, _sublist(_controller->key().sublist())
, _savedMessages(_controller->key().savedMessages() != nullptr)
, _content(setupContent(this, origin)) {
	_content->heightValue(
	) | rpl::on_next([this](int height) {
		if (!_inResize) {
			resizeToWidth(width());
			updateDesiredHeight();
		}
	}, lifetime());
}

rpl::producer<> InnerWidget::backRequest() const {
	return _backClicks.events();
}

object_ptr<Ui::RpWidget> InnerWidget::setupContent(
		not_null<RpWidget*> parent,
		Origin origin) {
	if (const auto user = _peer->asUser()) {
		user->session().changes().peerFlagsValue(
			user,
			Data::PeerUpdate::Flag::FullInfo
		) | rpl::on_next([=] {
			const auto &photos = user->session().api().peerPhoto();
			if (const auto original = photos.nonPersonalPhoto(user)) {
				// Preload it for the edit contact box.
				_nonPersonalView = original->createMediaView();
				const auto id = peerToUser(user->id);
				original->load(Data::FileOriginFullUser{ id });
			}
		}, lifetime());
	}

	auto result = object_ptr<Ui::VerticalLayout>(parent);

	if (!_savedMessages) {
		if (const auto user = _peer->asUser()) {
			AddUnofficialSecurityRiskWarning(result.data(), user);
		}
	}

	const auto skip = st::infoProfileSkip;
	Ui::AddSkip(result.data(), skip);
	auto blocks = Ui::VerticalBlocks(result.data(), {
		.skip = skip,
		.duration = st::infoSlideDuration,
	});
	if (_topic && _topic->creating()) {
		Ui::AddSkip(result.data(), skip);
		return result;
	}

	if (!_savedMessages) {
		AddDetailsBlocks(
			blocks,
			_controller,
			_peer,
			_topic,
			_sublist,
			origin);
	}

	if (!_savedMessages && !_topic && !_sublist) {
		blocks.addSeparator();
		blocks.add(object_ptr<NotifyRow>(result.data(), _peer));
	}

	// Topics too: a forum's bots are what answers inside each of them.
	if (!_savedMessages
		&& !_sublist
		&& !_peer->isMonoforum()
		&& (_peer->isChat() || _peer->isMegagroup() || _peer->isBot())) {
		blocks.addSeparator();
		blocks.add(MakeBotsPart(
			result.data(),
			_controller->parentController(),
			_peer,
			_topic ? _topic->rootId() : MsgId()));
	}

	const auto thirdColumn = (_controller->wrap() == Wrap::Side);
	const auto bot = (_topic || _sublist) ? nullptr : _peer->asBot();
	const auto tabs = UseProfileMediaTabs() && !thirdColumn;
	auto sharedTracker = Ui::MultiSlideTracker();
	if (!tabs) {
		auto sharedMediaWidget = SetupSharedMediaClassic(
			result.data(),
			_controller,
			_peer,
			_topic,
			_sublist,
			_migrated,
			sharedTracker);
		const auto raw = sharedMediaWidget.data();
		_sharedMediaWrap = raw;
		blocks.addSeparator();
		blocks.add(std::move(sharedMediaWidget));
	}

	const auto appendSharedTabs = [&](auto &tabs) {
		using namespace rpl::mappers;
		const auto tabsPeer = _sublist ? _sublist->sublistPeer() : _peer;
		const auto topicRootId = _topic ? _topic->rootId() : MsgId();
		const auto monoforumPeerId = _sublist
			? _sublist->sublistPeer()->id
			: PeerId();
		const auto countValue = [&](Storage::SharedMediaType type) {
			return SharedMediaCountValue(
				_peer,
				topicRootId,
				monoforumPeerId,
				_migrated,
				type);
		};
		const auto addTab = [&](Storage::SharedMediaType type) {
			tabs.push_back(MakeMediaTabDescriptor(
				type,
				countValue(type) | rpl::map(_1 > 0)));
		};
		const auto addMediaTabs = [&] {
			using Type = Storage::SharedMediaType;
			tabs.push_back(MakeMediaTabDescriptor(
				Type::PhotoVideo,
				rpl::combine(
					MediaTabsExpandedValue(),
					countValue(Type::Photo),
					countValue(Type::Video)
				) | rpl::map([](bool expanded, int photos, int videos) {
					return !expanded && (photos + videos > 0);
				})));
			const auto addSplit = [&](Type type) {
				tabs.push_back(MakeMediaTabDescriptor(
					type,
					rpl::combine(
						MediaTabsExpandedValue(),
						countValue(type)
					) | rpl::map([](bool expanded, int count) {
						return expanded && (count > 0);
					})));
			};
			addSplit(Type::Photo);
			addSplit(Type::Video);
		};
		if (_savedMessages) {
			tabs.push_back(MakeChatsTabDescriptor());
		}
		if (!_topic && !_savedMessages) {
			tabs.push_back(MakeStoriesTabDescriptor(tabsPeer));
		}
		if (!_topic && !_savedMessages && !_sublist) {
			tabs.push_back(MakeGiftsTabDescriptor(_peer));
		}
		if ((_peer->isChat() || _peer->isMegagroup())
			&& !_peer->isMonoforum()
			&& !_topic
			&& !_sublist) {
			tabs.push_back(MakeMembersTabDescriptor(
				_peer,
				MembersInTabValue(_peer)));
		}
		addMediaTabs();
		if (!_topic && !_savedMessages) {
			tabs.push_back(MakeSavedTabDescriptor(tabsPeer));
		}
		addTab(Storage::SharedMediaType::File);
		addTab(Storage::SharedMediaType::Link);
		addTab(Storage::SharedMediaType::MusicFile);
		tabs.push_back(MakePollsTabDescriptor(
			countValue(Storage::SharedMediaType::Poll) | rpl::map(_1 > 0)));
		addTab(Storage::SharedMediaType::RoundVoiceFile);
		addTab(Storage::SharedMediaType::GIF);
		if (!_topic && !_sublist && !_savedMessages) {
			if (const auto user = _peer->asUser()) {
				tabs.push_back(MakeCommonGroupsTabDescriptor(user));
			}
			if (_peer->asBot() || _peer->asBroadcast()) {
				tabs.push_back(MakeSimilarPeersTabDescriptor(_peer));
			}
		}
	};
	const auto addTabsHost = [&] {
		auto descriptors = std::vector<MediaTabDescriptor>();
		if (bot) {
			descriptors.push_back(MakeBotMediaPreviewsTab(bot));
		}
		if (tabs) {
			appendSharedTabs(descriptors);
		}
		auto tabsHost = object_ptr<TabsHost>(
			result.data(),
			TabsHost::Descriptor{
				.context = MediaTabContext{
					.controller = _controller,
					.peer = _peer,
					.topic = _topic,
					.sublist = _sublist,
					.migrated = _migrated,
					.onlineCountChanged = [this](int count) {
						_onlineCount.fire_copy(count);
					},
				},
				.tabs = std::move(descriptors),
			});
		const auto raw = tabsHost.data();
		_tabsHost = raw;
		raw->scrollToRequests(
		) | rpl::on_next([this, raw](Ui::ScrollToRequest request) {
			const auto shift = MapFrom(this, raw, QPoint()).y();
			_scrollToRequests.fire({
				request.ymin + shift,
				(request.ymax < 0) ? -1 : (request.ymax + shift),
			});
		}, raw->lifetime());
		blocks.addSeparator();
		blocks.add(std::move(tabsHost));
	};
	if (_topic || _sublist || _savedMessages) {
		if (tabs) {
			addTabsHost();
			if (_savedMessages) {
				// The bar is pinned at its minimum height there, so the
				// tabs behave as docked from the very start.
				_tabsDocked = true;
			}
		}
		Ui::AddSkip(result.data(), skip);
		return result;
	}
	if (tabs || bot) {
		addTabsHost();
	}
	if ((_peer->isChat() || _peer->isMegagroup())
		&& !_peer->isMonoforum()) {
		auto shown = [&]() -> rpl::producer<bool> {
			if (!tabs) {
				return rpl::single(true);
			}
			return MembersInTabValue(_peer) | rpl::map([](bool inTab) {
				return !inTab;
			});
		}();
		blocks.addSeparator();
		blocks.add(makeMembersPart(result.data(), std::move(shown)));
	}
	blocks.addSeparator();
	blocks.add(SetupChannelMembersAndManage(
		_controller,
		result.data(),
		_peer));
	// Leave/join/report stay last, so the leave action is at the bottom.
	blocks.addSeparator();
	AddActionsBlocks(blocks, _controller, _peer);
	if (const auto user = _peer->asBot()) {
		if (user->botInfo->canEditInformation && !_sublist) {
			blocks.addSeparator();
			blocks.add(object_ptr<BotCopyAllRow>(
				result.data(),
				_controller->parentController(),
				user));
		}
	}
	Ui::AddSkip(result.data(), skip);
	return result;
}

Ui::VerticalBlocks::Part InnerWidget::makeMembersPart(
		not_null<QWidget*> parent,
		rpl::producer<bool> shown) {
	auto wrap = object_ptr<Ui::SlideWrap<Ui::VerticalLayout>>(
		parent,
		object_ptr<Ui::VerticalLayout>(parent));
	const auto raw = wrap.data();
	const auto inner = raw->entity();
	const auto toggled = raw->lifetime().make_state<rpl::variable<bool>>();
	raw->toggleOn(toggled->value(), anim::type::instant);

	using namespace rpl::mappers;
	std::move(
		shown
	) | rpl::filter(_1) | rpl::take(1) | rpl::on_next([=] {
		_members = inner->add(object_ptr<Members>(inner, _controller));
		_members->scrollToRequests(
		) | rpl::on_next([this](Ui::ScrollToRequest request) {
			auto min = (request.ymin < 0)
				? request.ymin
				: MapFrom(this, _members, QPoint(0, request.ymin)).y();
			auto max = (request.ymin < 0)
				? MapFrom(this, _members, QPoint()).y()
				: (request.ymax < 0)
				? request.ymax
				: MapFrom(this, _members, QPoint(0, request.ymax)).y();
			_scrollToRequests.fire({ min, max });
		}, _members->lifetime());
		_members->onlineCountValue(
		) | rpl::on_next([=](int count) {
			_onlineCount.fire_copy(count);
		}, _members->lifetime());
		_members->fullCountValue(
		) | rpl::on_next([=](int count) {
			*toggled = (count > 0);
		}, _members->lifetime());
	}, raw->lifetime());
	return {
		.widget = std::move(wrap),
		.shown = raw->toggledValue(),
	};
}

int InnerWidget::countDesiredHeight() const {
	return _content->height() + (_members
		? (_members->desiredHeight() - _members->height())
		: 0);
}

void InnerWidget::visibleTopBottomUpdated(
		int visibleTop,
		int visibleBottom) {
	setChildVisibleTopBottom(_content, visibleTop, visibleBottom);
	if (_tabsHost) {
		const auto top = MapFrom(this, _tabsHost, QPoint()).y();
		if (!_clampingTabsScroll && (top > 0) && _tabsHost->searching()) {
			const auto offDock = _tabsHost->searchContentFits()
				? (visibleTop != top)
				: (visibleTop < top);
			if (offDock) {
				_clampingTabsScroll = true;
				_scrollToRequests.fire({ top, -1 });
				_clampingTabsScroll = false;
				return;
			}
		}
		_tabsHost->setVisibleRegion(visibleTop - top, visibleBottom - top);
		_tabsDocked = _savedMessages
			|| ((top > 0) && (visibleTop >= top));
	}
}

void InnerWidget::saveState(not_null<Memento*> memento) {
	if (_members) {
		memento->setMembersState(_members->saveState());
	}
	if (_tabsHost) {
		memento->setTabsState(_tabsHost->saveState());
	}
}

void InnerWidget::restoreState(not_null<Memento*> memento) {
	if (_members) {
		_members->restoreState(memento->membersState());
	}
	if (_sharedMediaWrap) {
		_sharedMediaWrap->finishAnimating();
	}
	if (_tabsHost) {
		_tabsHost->restoreState(memento->tabsState());
	}
}

rpl::producer<Ui::ScrollToRequest> InnerWidget::scrollToRequests() const {
	return _scrollToRequests.events();
}

rpl::producer<int> InnerWidget::desiredHeightValue() const {
	return _desiredHeight.value();
}

int InnerWidget::resizeGetHeight(int newWidth) {
	_inResize = true;
	auto guard = gsl::finally([&] { _inResize = false; });

	_content->resizeToWidth(newWidth);
	_content->moveToLeft(0, 0);
	updateDesiredHeight();
	return _content->heightNoMargins();
}

void InnerWidget::enableBackButton() {
	_backToggles.force_assign(true);
}

void InnerWidget::showFinished() {
	_showFinished.fire({});
}

void InnerWidget::checkBeforeCloseByEscape(Fn<void()> close) {
	if (const auto top = _topBar.get()) {
		top->checkBeforeCloseByEscape(std::move(close));
	} else {
		close();
	}
}

bool InnerWidget::searchAvailable() const {
	const auto top = _topBar.get();
	return top && top->searchAvailable();
}

void InnerWidget::showSearch() {
	if (const auto top = _topBar.get()) {
		top->showSearch();
	}
}

bool InnerWidget::hasFlexibleTopBar() const {
	return true;
}

base::weak_qptr<Ui::RpWidget> InnerWidget::createPinnedToTop(
		not_null<Ui::RpWidget*> parent) {
	const auto shown = _sublist ? _sublist->sublistPeer().get() : _peer.get();
	const auto content = Ui::CreateChild<TopBar>(
		parent,
		TopBar::Descriptor{
			.controller = _controller->parentController(),
			.key = _controller->key(),
			.wrap = _controller->wrapValue(),
			.peer = _sublist ? shown : nullptr,
			.backToggles = _backToggles.value(),
			.showFinished = _showFinished.events(),
			.customStatus = (_savedMessages
				? SavedChatsCountStatus(&_peer->session())
				: rpl::producer<TextWithEntities>()),
			.showSavedMusic = [controller = _controller, shown] {
				controller->showSection(Info::Saved::MakeMusic(shown));
			},
		});
	content->backRequest(
	) | rpl::start_to_stream(_backClicks, content->lifetime());
	content->setOnlineCount(_onlineCount.events());
	if (_tabsHost) {
		content->bindActiveTab(
			_tabsHost->activeTabBindings(),
			_tabsDocked.value());
	} else if (_members
		&& UseProfileMediaTabs()
		&& (_controller->wrap() == Wrap::Side)) {
		const auto members = _members;
		content->setupStandaloneGroupControl(
			members->groupByRoleValue(),
			members->groupByRoleAvailableValue(),
			members->rowsVisibleValue(),
			crl::guard(members, [=](bool grouped) {
				members->setGroupByRole(grouped);
			}));
	}
	_topBar = content;
	return base::make_weak(not_null<Ui::RpWidget*>{ content });
}

base::weak_qptr<Ui::RpWidget> InnerWidget::createPinnedToBottom(
		not_null<Ui::RpWidget*> parent) {
	return nullptr;
}

} // namespace Profile
} // namespace Info
