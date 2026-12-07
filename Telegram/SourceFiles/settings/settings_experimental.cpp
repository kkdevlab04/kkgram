/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "settings/settings_experimental.h"

#include "base/options.h"
#include "boxes/moderate_messages_box.h"
#include "chat_helpers/stickers_list_widget.h"
#include "chat_helpers/tabbed_panel.h"
#include "core/application.h"
#include "core/launcher.h"
#include "core/sandbox.h"
#include "data/components/passkeys.h"
#include "dialogs/ui/dialogs_layout.h"
#include "dialogs/dialogs_entry.h"
#include "dialogs/dialogs_widget.h"
#include "ffmpeg/ffmpeg_utility.h"
#include "history/view/controls/compose_controls_common.h"
#include "history/view/history_view_message.h"
#include "history/history_item_components.h"
#include "info/profile/tabs/adapters/info_profile_tab_media.h"
#include "info/profile/tabs/info_profile_tabs_host.h"
#include "info/profile/info_profile_actions.h"
#include "info/info_flexible_scroll.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "mainwidget.h"
#include "mainwindow.h"
#include "media/player/media_player_instance.h"
#include "mtproto/session_private.h"
#include "settings/settings_common.h"
#include "ui/boxes/confirm_box.h"
#include "ui/chat/chat_style_radius.h"
#include "ui/controls/compose_ai_button_factory.h"
#include "ui/gl/gl_detection.h"
#include "ui/layers/generic_box.h"
#include "ui/text/text_entity.h"
#include "ui/toast/toast.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/menu/menu_add_action_callback.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/kinetic_scroller.h"
#include "ui/widgets/labels.h"
#include "ui/widgets/popup_menu.h"
#include "ui/wrap/slide_wrap.h"
#include "ui/wrap/vertical_layout.h"
#include "ui/search_field_controller.h"
#include "ui/vertical_list.h"
#include "webview/webview_embed.h"
#include "window/main_window.h"
#include "window/notifications_manager.h"
#include "window/window_controller.h"
#include "window/window_filters_favorite.h"
#include "window/window_peer_menu.h"
#include "window/window_session_controller.h"

#include "styles/style_chat_helpers.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"

#include <QtCore/QJsonDocument>
#include <QtGui/QGuiApplication>

#include <map>

namespace Settings {
namespace {

const auto kOptionsClipboardPrefix = u"tdesktop-flags:"_q;

struct OptionText {
	QString name;
	QString about;
};

// shortcut: Korean only, whatever the app language is. An option that
// upstream adds later is not listed here and keeps its English text.
[[nodiscard]] OptionText ShownText(
		const QString &id,
		const QString &name,
		const QString &about) {
	static const auto kKorean = std::map<QString, OptionText>{
		{ QString::fromLatin1(Dialogs::kOptionForumHideChatsList), {
			u"포럼에서 채팅 목록 숨기기"_q,
			u"좁은 채팅 목록 칸을 남기지 않습니다."_q } },
		{ QString::fromLatin1(Dialogs::kOptionDialogsUnreadOnTop), {
			u"안 읽은 알림 채팅을 위에 두기"_q,
			u"알림 켠 채팅에 새 메시지가 오면 읽을 때까지 고정 채팅 바로 아래에 둡니다."_q } },
		{ QString::fromLatin1(Dialogs::Ui::kOptionDialogsMuteIcon), {
			u"채팅 목록에 음소거 아이콘"_q,
			u"음소거한 채팅 이름 옆에 작은 아이콘을 보여줍니다."_q } },
		{ QString::fromLatin1(kOptionUseNewChatView), {
			u"새 채팅 화면"_q,
			u"새 방식의 화면으로 채팅을 엽니다."_q } },
		{ QString::fromLatin1(kOptionAutoScrollInactiveChat), {
			u"창이 뒤에 있어도 읽음 처리"_q,
			u"창을 보고 있지 않아도 새 메시지를 읽음으로 하고 아래로 내립니다."_q } },
		{ QString::fromLatin1(kModerateCommonGroups), {
			u"여러 그룹에서 한 번에 차단"_q,
			QString() } },
		{ QString::fromLatin1(Info::kClassicProfileScroll), {
			u"예전 방식의 프로필 스크롤"_q,
			u"프로필 상단 스크롤을 이전 방식으로 되돌립니다."_q } },
		{ QString::fromLatin1(Ui::kOptionUseSmallMsgBubbleRadius), {
			u"말풍선 모서리 덜 둥글게"_q,
			u"대부분의 말풍선이 네모에 가까워집니다."_q } },
		{ QString::fromLatin1(HistoryView::kOptionUnlimitedMessageWidth), {
			u"말풍선 너비 제한 없애기"_q,
			u"글만 있는 말풍선이 기본 최대 너비보다 넓어질 수 있습니다."_q } },
		{ QString::fromLatin1(HistoryView::Controls::kOptionMacCmdReplyImmediately), {
			u"Mac: Cmd + 위/아래로 바로 답장"_q,
			u"커서를 먼저 옮기지 않고 이전·다음 메시지에 바로 답장합니다. Shift를 누르면 예전처럼 커서가 움직입니다."_q } },
		{ QString::fromLatin1(Ui::kOptionHideAiButton), {
			u"AI 버튼 숨기기"_q,
			u"메시지 입력칸의 AI 도구 버튼을 숨깁니다."_q } },
		{ QString::fromLatin1(kForceComposeSearchOneColumn), {
			u"채팅 안 검색 강제"_q,
			u"한 칸 화면에서 채팅 안에 검색창을 넣습니다."_q } },
		{ QString::fromLatin1(Window::kOptionViewProfileInChatsListContextMenu), {
			u"\"프로필 보기\" 메뉴 추가"_q,
			u"채팅 목록 우클릭 메뉴에 \"프로필 보기\"를 넣습니다."_q } },
		{ QString::fromLatin1(Info::Profile::kOptionShowPeerIdBelowAbout), {
			u"프로필에 ID 표시"_q,
			u"소개 아래에 ID를 보여주고, 내보내기 데이터에 연락처 ID를 넣습니다."_q } },
		{ QString::fromLatin1(Info::Profile::kOptionShowChannelJoinedBelowAbout), {
			u"프로필에 채널 가입일 표시"_q,
			u"채널 설명 아래에 내가 가입한 날짜를 보여줍니다."_q } },
		{ QString::fromLatin1(Info::Profile::kOptionProfileMediaTabs), {
			u"프로필 공유 미디어를 탭으로"_q,
			u"공유 미디어 버튼 대신 목록이 바로 보이는 탭을 둡니다. 아직 만드는 중인 기능입니다."_q } },
		{ QString::fromLatin1(Info::Profile::kOptionProfileMediaTabsExpanded), {
			u"미디어 탭을 사진과 동영상으로 나누기"_q,
			u"하나로 합친 미디어 탭 대신 사진 탭과 동영상 탭을 따로 보여줍니다."_q } },
		{ QString::fromLatin1(ChatHelpers::kOptionTabbedPanelShowOnClick), {
			u"클릭해야 이모지 창 열기"_q,
			u"이모지·스티커·GIF 창을 눌렀을 때만 보여줍니다."_q } },
		{ QString::fromLatin1(ChatHelpers::kOptionUnlimitedRecentStickers), {
			u"최근 스티커 제한 없애기"_q,
			u"서버가 주는 만큼 최근 스티커를 모두 보여줍니다."_q } },
		{ QString::fromLatin1(Media::Player::kOptionDisableAutoplayNext), {
			u"다음 항목 자동 재생 끄기"_q,
			u"다음 오디오·음성 메시지·영상 메시지를 자동으로 틀지 않습니다."_q } },
		{ QString::fromLatin1(Window::kOptionExternalMediaViewer), {
			u"외부 미디어 뷰어 사용"_q,
			u"앱 안의 뷰어 대신 컴퓨터의 뷰어로 엽니다."_q } },
		{ QString::fromLatin1(FFmpeg::kOptionFFmpegMultiThread), {
			u"동영상 멀티스레드 디코딩"_q,
			u"동영상을 풀 때 CPU를 여러 갈래로 나눠 씁니다."_q } },
		{ QString::fromLatin1(Window::Notifications::kOptionHideReplyButton), {
			u"알림의 답장 버튼 숨기기"_q,
			u"알림에서 답장 버튼을 숨깁니다."_q } },
		{ QString::fromLatin1(Window::Notifications::kOptionCustomNotification), {
			u"앱 자체 알림 선택 허용"_q,
			u"이 운영체제에서 앱 자체 알림이 깨져 보여도 기본 알림을 끌 수 있게 합니다."_q } },
		{ QString::fromLatin1(Window::Notifications::kOptionGNotification), {
			u"GNotification (리눅스)"_q,
			u"GLib의 GNotification을 강제로 씁니다. 끄면 자동으로 고릅니다."_q } },
		{ QString::fromLatin1(Window::Notifications::kOptionMacModernNotifications), {
			u"새 방식 macOS 알림"_q,
			u"macOS 10.14 이상의 UserNotifications로 알림을 보냅니다. 첫 실행 때 권한을 묻고, 한 번 쓰면 꺼도 계속 사용됩니다."_q } },
		{ QString::fromLatin1(Core::kOptionFractionalScalingEnabled), {
			u"정밀한 고해상도 배율"_q,
			u"시스템의 화면 배율 설정을 그대로 따릅니다."_q } },
		{ QString::fromLatin1(Core::kOptionHighDpiDownscale), {
			u"고해상도 축소 방식"_q,
			u"시스템 배율을 다른 방식으로 그대로 따릅니다. 화질이 더 나을 수 있습니다."_q } },
		{ QString::fromLatin1(Ui::GL::kOptionUseQtRhi), {
			u"Qt RHI 렌더러 사용"_q,
			u"메인 창을 CPU 대신 그래픽카드로 그립니다."_q } },
		{ QString::fromLatin1(Ui::GL::kOptionForceANGLE), {
			u"ANGLE 렌더러 강제"_q,
			u"미디어와 통화 가속에 ANGLE을 쓰고, 메인 창은 CPU로 그립니다."_q } },
		{ QString::fromLatin1(Ui::GL::kOptionEnableVulkanRhi), {
			u"Vulkan 렌더러 사용"_q,
			u"가능하면 OpenGL 대신 Vulkan으로 그립니다."_q } },
		{ QString::fromLatin1(Core::kOptionFreeType), {
			u"FreeType 글꼴 엔진"_q,
			u"시스템 글꼴 엔진 대신 리눅스에서 쓰는 엔진을 씁니다."_q } },
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0) && !defined DESKTOP_APP_DISABLE_PRIVATE_QT_API
		{ QString::fromLatin1(Ui::kOptionKineticScroller), {
			u"터치패드 관성 스크롤"_q,
			QString() } },
#endif
		{ QString::fromLatin1(Window::kOptionDisableTouchbar), {
			u"Touch Bar 끄기 (macOS 전용)"_q,
			QString() } },
		{ QString::fromLatin1(Window::kOptionNewWindowsSizeAsFirst), {
			u"새 창 크기 맞추기"_q,
			u"새 창을 메인 창과 같은 크기로 엽니다."_q } },
		{ QString::fromLatin1(MTP::details::kOptionPreferIPv6), {
			u"IPv6 우선 사용"_q,
			u"가능하면 IPv6를 씁니다. \"IPv6로 연결 시도\" 설정이 켜져 있어야 합니다."_q } },
		{ QString::fromLatin1(Core::kOptionSkipUrlSchemeRegister), {
			u"tg:// 링크 등록 건너뛰기"_q,
			u"자동 업데이트 때 tg:// 링크를 다시 등록하지 않습니다."_q } },
		{ QString::fromLatin1(Core::kOptionDeadlockDetector), {
			u"멈춤 감지"_q,
			u"30초마다 앱이 아직 반응하는지 확인합니다."_q } },
		{ QString::fromLatin1(Webview::kOptionWebviewDebugEnabled), {
			u"웹뷰 검사 허용"_q,
			u"웹뷰 창에서 우클릭 후 \"검사\"를 고를 수 있습니다. (macOS는 Safari의 개발자 메뉴에서)"_q } },
		{ QString::fromLatin1(Webview::kOptionWebviewLegacyEdge), {
			u"구형 Edge 웹뷰 강제"_q,
			u"Windows에서 최신 WebView2 확인을 건너뛰고 구형 Edge 웹뷰를 씁니다."_q } },
		{ QString::fromLatin1(kOptionFastButtonsMode), {
			u"빠른 버튼 모드"_q,
			u"메시지 아래 버튼을 키보드 1~9로 누릅니다."_q } },
		{ QString::fromLatin1(Window::kOptionFolderFavoriteLink), {
			u"즐겨찾기 폴더 버튼"_q,
			u"폴더 줄 아래에 tg:// 또는 t.me/ 링크를 여는 버튼을 둡니다."_q } },
	};
	const auto i = kKorean.find(id);
	return (i != end(kKorean))
		? i->second
		: OptionText{ name.isEmpty() ? id : name, about };
}

struct DecodeOptionsResult {
	bool ok = false;
	QString json;
};

[[nodiscard]] QString EncodeOptionsToText(const QString &json) {
	const auto flags = QByteArray::Base64UrlEncoding
		| QByteArray::OmitTrailingEquals;
	return kOptionsClipboardPrefix
		+ qs(qCompress(json.toLatin1(), 9).toBase64(flags));
}

[[nodiscard]] DecodeOptionsResult DecodeOptionsFromText(const QString &text) {
	auto result = DecodeOptionsResult();
	if (!text.startsWith(kOptionsClipboardPrefix)) {
		return result;
	}
	auto encoded = QStringView(text).mid(
		kOptionsClipboardPrefix.size()).toLatin1();
	const auto compressed = QByteArray::fromBase64Encoding(
		std::move(encoded),
		QByteArray::Base64UrlEncoding
			| QByteArray::AbortOnBase64DecodingErrors);
	if (!compressed || (*compressed).isEmpty()) {
		return result;
	}
	const auto decoded = qUncompress(*compressed);
	if (decoded.isEmpty()) {
		return result;
	}

	auto error = QJsonParseError();
	const auto parsed = QJsonDocument::fromJson(decoded, &error);
	if ((error.error != QJsonParseError::NoError) || !parsed.isObject()) {
		return result;
	}
	result.ok = true;
	result.json = QString::fromUtf8(decoded);
	return result;
}

enum class ImportResult {
	Done,
	Invalid,
	Unsupported,
};

[[nodiscard]] ImportResult ImportOptions(const QString &text) {
	const auto decoded = DecodeOptionsFromText(text.trimmed());
	if (!decoded.ok) {
		return ImportResult::Invalid;
	}
	return base::options::deserialize(decoded.json)
		? ImportResult::Done
		: ImportResult::Unsupported;
}

void ImportOptionsBox(
		not_null<Ui::GenericBox*> box,
		not_null<Window::Controller*> window,
		Fn<void()> imported) {
	box->setTitle(rpl::single(u"실험 설정 가져오기"_q));

	const auto field = box->addRow(object_ptr<Ui::InputField>(
		box,
		st::defaultInputField,
		Ui::InputField::Mode::NoNewlines,
		rpl::single(u"실험 설정 코드"_q)));

	const auto save = [=] {
		const auto result = ImportOptions(field->getLastText());
		if (result == ImportResult::Invalid) {
			field->showError();
			box->showToast(u"올바른 실험 설정 코드가 아닙니다."_q);
			return;
		} else if (result == ImportResult::Unsupported) {
			field->showError();
			box->showToast(u"코드는 맞지만 데이터 형식을 지원하지 않습니다."_q);
			return;
		}
		imported();
		box->closeBox();
		window->showToast(u"실험 설정을 가져왔습니다."_q);
	};
	field->submits() | rpl::on_next(save, field->lifetime());

	box->addButton(tr::lng_settings_save(), save);
	box->addButton(tr::lng_cancel(), [=] {
		box->closeBox();
	});
	box->setFocusCallback([=] {
		field->setFocusFast();
	});
}

void SetupCopyDeepLink(
		not_null<Window::Controller*> window,
		not_null<Button*> button,
		const QString &id) {
	const auto link = u"tg://settings/experimental/"_q + id;
	const auto menu
		= button->lifetime().make_state<base::unique_qptr<Ui::PopupMenu>>();
	button->events(
	) | rpl::filter([](not_null<QEvent*> e) {
		return e->type() == QEvent::ContextMenu;
	}) | rpl::on_next([=](not_null<QEvent*> e) {
		*menu = base::make_unique_q<Ui::PopupMenu>(
			button,
			st::popupMenuWithIcons);
		(*menu)->addAction(u"바로가기 링크 복사"_q, [=] {
			TextUtilities::SetClipboardText({ link });
			window->showToast({
				.text = { u"바로가기 링크를 복사했습니다."_q },
				.iconLottie = u"toast/voip_invite"_q,
				.iconLottieSize = st::toastLottieIconSize,
			});
		}, &st::menuIconCopy);
		(*menu)->popup(QCursor::pos());
		e->accept();
	}, button->lifetime());
}

[[nodiscard]] not_null<Button*> AddOptionRow(
		not_null<Ui::VerticalLayout*> container,
		const QString &name,
		const QString &description,
		bool relevant) {
	const auto &st = relevant
		? st::settingsButtonNoIcon
		: st::settingsOptionDisabled;
	if (description.isEmpty()) {
		return container->add(object_ptr<Button>(
			container,
			rpl::single(name),
			st));
	}
	const auto &titlePadding = st::settingsExperimentalTitlePadding;
	const auto &aboutPadding = st::settingsExperimentalAboutPadding;
	const auto button = Ui::CreateChild<Button>(
		container.get(),
		rpl::single(QString()),
		st);
	const auto title = container->add(
		object_ptr<Ui::FlatLabel>(
			container,
			name,
			(relevant
				? st::settingsExperimentalTitle
				: st::settingsExperimentalTitleDisabled)),
		titlePadding);
	const auto about = container->add(
		object_ptr<Ui::FlatLabel>(
			container,
			description,
			st::settingsExperimentalAbout),
		aboutPadding);
	title->setAttribute(Qt::WA_TransparentForMouseEvents);
	about->setAttribute(Qt::WA_TransparentForMouseEvents);
	rpl::combine(
		container->widthValue(),
		title->heightValue(),
		about->heightValue()
	) | rpl::on_next([=](int width, int titleHeight, int aboutHeight) {
		button->resize(width, titlePadding.top()
			+ titleHeight
			+ titlePadding.bottom()
			+ aboutPadding.top()
			+ aboutHeight
			+ aboutPadding.bottom());
	}, button->lifetime());
	title->topValue(
	) | rpl::on_next([=](int top) {
		button->moveToLeft(0, top - titlePadding.top());
	}, button->lifetime());
	button->show();
	return button;
}

QString AddOption(
		not_null<Window::Controller*> window,
		not_null<Ui::VerticalLayout*> container,
		base::options::option<bool> &option,
		rpl::producer<> resetClicks,
		rpl::producer<> reloadOptionsRequests,
		rpl::producer<QString> query,
		Fn<void(const QString&, not_null<QWidget*>)> registerHighlight) {
	const auto text = ShownText(
		option.id(),
		option.name(),
		option.description());
	const auto &name = text.name;
	const auto &description = text.about;

	const auto wrap = container->add(
		object_ptr<Ui::SlideWrap<Ui::VerticalLayout>>(
			container,
			object_ptr<Ui::VerticalLayout>(container)),
		style::margins(),
		style::al_justify);
	const auto inner = wrap->entity();

	auto &lifetime = inner->lifetime();
	const auto toggles = lifetime.make_state<rpl::event_stream<bool>>();
	std::move(
		resetClicks
	) | rpl::map_to(
		option.defaultValue()
	) | rpl::start_to_stream(*toggles, lifetime);
	std::move(reloadOptionsRequests) | rpl::on_next([=, &option] {
		toggles->fire_copy(option.value());
	}, lifetime);

	const auto button = AddOptionRow(
		inner,
		name,
		description,
		option.relevant()
	)->toggleOn(toggles->events_starting_with(option.value()));

	if (registerHighlight) {
		registerHighlight(u"experimental/"_q + option.id(), button);
	}

	SetupCopyDeepLink(window, button, option.id());

	const auto restarter = (option.relevant() && option.restartRequired())
		? button->lifetime().make_state<base::Timer>()
		: nullptr;
	if (restarter) {
		restarter->setCallback([=] {
			window->show(Ui::MakeConfirmBox({
				.text = tr::lng_settings_need_restart(),
				.confirmed = [] { Core::Restart(); },
				.confirmText = tr::lng_settings_restart_now(),
				.cancelText = tr::lng_settings_restart_later(),
			}));
		});
	}
	button->toggledChanges(
	) | rpl::on_next([=, &option](bool toggled) {
		if (!option.relevant() && toggled != option.defaultValue()) {
			toggles->fire_copy(option.defaultValue());
			window->showToast(
				tr::lng_settings_experimental_irrelevant(tr::now));
			return;
		}
		option.set(toggled);
		if (restarter) {
			restarter->callOnce(st::settingsButtonNoIcon.toggle.duration);
		}
	}, inner->lifetime());

	// Search finds the option by its Korean or English words.
	const auto searchable = name + ' ' + description
		+ ' ' + option.name() + ' ' + option.description();
	const auto terms = SearchWords(searchable);
	std::move(
		query
	) | rpl::on_next([=](const QString &text) {
		wrap->toggle(
			MatchesWords(terms, SearchWords(text)),
			anim::type::instant);
	}, wrap->lifetime());

	return searchable;
}

QString AddFavoriteLinkButton(
		not_null<Window::Controller*> window,
		not_null<Ui::VerticalLayout*> container,
		rpl::producer<QString> query,
		Fn<void(const QString&, not_null<QWidget*>)> registerHighlight) {
	const auto option = &base::options::lookup<QString>(
		Window::kOptionFolderFavoriteLink);
	const auto text = ShownText(
		option->id(),
		option->name(),
		option->description());
	const auto &name = text.name;
	const auto &description = text.about;

	const auto wrap = container->add(
		object_ptr<Ui::SlideWrap<Ui::VerticalLayout>>(
			container,
			object_ptr<Ui::VerticalLayout>(container)),
		style::margins(),
		style::al_justify);
	const auto inner = wrap->entity();

	auto label = rpl::single(
		rpl::empty
	) | rpl::then(
		option->changes()
	) | rpl::map([option] {
		return option->value();
	});
	const auto button = AddButtonWithLabel(
		inner,
		rpl::single(name),
		std::move(label),
		st::settingsButtonNoIcon);
	button->setClickedCallback([=] {
		window->show(Box(Window::EditFolderFavoriteLinkBox));
	});

	if (registerHighlight) {
		registerHighlight(u"experimental/"_q + option->id(), button);
	}

	SetupCopyDeepLink(window, button, option->id());

	const auto searchable = name + ' ' + description
		+ ' ' + option->name() + ' ' + option->description();
	const auto terms = SearchWords(searchable);
	std::move(
		query
	) | rpl::on_next([=](const QString &text) {
		wrap->toggle(
			MatchesWords(terms, SearchWords(text)),
			anim::type::instant);
	}, wrap->lifetime());

	return searchable;
}

void SetupExperimental(
		not_null<Window::Controller*> window,
		not_null<Ui::VerticalLayout*> container,
		rpl::producer<> reloadOptionsRequests,
		rpl::producer<QString> query,
		Fn<void(const QString&, not_null<QWidget*>)> registerHighlight) {
	const auto headerWrap = container->add(
		object_ptr<Ui::SlideWrap<Ui::VerticalLayout>>(
			container,
			object_ptr<Ui::VerticalLayout>(container)));
	const auto header = headerWrap->entity();

	Ui::AddSkip(header, st::settingsCheckboxesSkip);

	header->add(
		object_ptr<Ui::FlatLabel>(
			header,
			tr::lng_settings_experimental_about(),
			st::boxLabel),
		st::defaultBoxDividerLabelPadding);

	auto reset = (Button*)nullptr;
	if (base::options::changed()) {
		const auto wrap = header->add(
			object_ptr<Ui::SlideWrap<Ui::VerticalLayout>>(
				header,
				object_ptr<Ui::VerticalLayout>(header)));
		const auto inner = wrap->entity();
		Ui::AddDivider(inner);
		Ui::AddSkip(inner, st::settingsCheckboxesSkip);
		reset = inner->add(object_ptr<Button>(
			inner,
			tr::lng_settings_experimental_restore(),
			st::settingsButtonNoIcon));
		reset->addClickHandler([=] {
			base::options::reset();
			wrap->hide(anim::type::normal);
		});
		Ui::AddSkip(inner, st::settingsCheckboxesSkip);
	}

	Ui::AddDivider(header);

	rpl::duplicate(
		query
	) | rpl::on_next([=](const QString &text) {
		headerWrap->toggle(text.trimmed().isEmpty(), anim::type::instant);
	}, headerWrap->lifetime());

	struct Category {
		QString title;
		std::vector<const char*> options;
	};
	const auto categories = std::vector<Category>{
		{
			u"채팅"_q,
			{
				Dialogs::kOptionForumHideChatsList,
				Dialogs::kOptionDialogsUnreadOnTop,
				Dialogs::Ui::kOptionDialogsMuteIcon,
				kOptionUseNewChatView,
				kOptionAutoScrollInactiveChat,
				kModerateCommonGroups,
				Info::kClassicProfileScroll,
			}
		},
		{
			u"메시지"_q,
			{
				Ui::kOptionUseSmallMsgBubbleRadius,
				HistoryView::kOptionUnlimitedMessageWidth,
				HistoryView::Controls::kOptionMacCmdReplyImmediately,
				Ui::kOptionHideAiButton,
				kForceComposeSearchOneColumn,
			}
		},
		{
			u"프로필"_q,
			{
				Window::kOptionViewProfileInChatsListContextMenu,
				Info::Profile::kOptionShowPeerIdBelowAbout,
				Info::Profile::kOptionShowChannelJoinedBelowAbout,
				Info::Profile::kOptionProfileMediaTabs,
				Info::Profile::kOptionProfileMediaTabsExpanded,
			}
		},
		{
			u"스티커와 이모지"_q,
			{
				ChatHelpers::kOptionTabbedPanelShowOnClick,
				ChatHelpers::kOptionUnlimitedRecentStickers,
			}
		},
		{
			u"미디어"_q,
			{
				Media::Player::kOptionDisableAutoplayNext,
				Window::kOptionExternalMediaViewer,
				FFmpeg::kOptionFFmpegMultiThread,
			}
		},
		{
			u"알림"_q,
			{
				Window::Notifications::kOptionHideReplyButton,
				Window::Notifications::kOptionCustomNotification,
				Window::Notifications::kOptionGNotification,
				Window::Notifications::kOptionMacModernNotifications,
			}
		},
		{
			u"화면"_q,
			{
				Core::kOptionFractionalScalingEnabled,
				Core::kOptionHighDpiDownscale,
				Ui::GL::kOptionUseQtRhi,
				Ui::GL::kOptionForceANGLE,
				Ui::GL::kOptionEnableVulkanRhi,
				Core::kOptionFreeType,
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0) && !defined DESKTOP_APP_DISABLE_PRIVATE_QT_API
				Ui::kOptionKineticScroller,
#endif
				Window::kOptionDisableTouchbar,
				Window::kOptionNewWindowsSizeAsFirst,
			}
		},
		{
			u"시스템"_q,
			{
				MTP::details::kOptionPreferIPv6,
				Core::kOptionSkipUrlSchemeRegister,
				Core::kOptionDeadlockDetector,
				Webview::kOptionWebviewDebugEnabled,
				Webview::kOptionWebviewLegacyEdge,
			}
		},
	};

	const auto addOption = [&](
			not_null<Ui::VerticalLayout*> inner,
			const char name[]) {
		return AddOption(
			window,
			inner,
			base::options::lookup<bool>(name),
			(reset
				? (reset->clicks() | rpl::to_empty)
				: rpl::producer<>()),
			rpl::duplicate(reloadOptionsRequests),
			rpl::duplicate(query),
			registerHighlight);
	};
	const auto addCategory = [&](
			const QString &title,
			auto &&fill) {
		const auto wrap = container->add(
			object_ptr<Ui::SlideWrap<Ui::VerticalLayout>>(
				container,
				object_ptr<Ui::VerticalLayout>(container)));
		const auto inner = wrap->entity();
		Ui::AddSkip(inner);
		Ui::AddSubsectionTitle(inner, rpl::single(title));
		auto searchable = std::vector<QString>();
		fill(inner, searchable);
		Ui::AddSkip(inner);
		Ui::AddDivider(inner);

		auto terms = std::vector<QStringList>();
		for (const auto &entry : searchable) {
			terms.push_back(SearchWords(entry));
		}
		rpl::duplicate(
			query
		) | rpl::on_next([=](const QString &text) {
			const auto words = SearchWords(text);
			const auto matches = words.isEmpty()
				|| ranges::any_of(terms, [&](const QStringList &entry) {
					return MatchesWords(entry, words);
				});
			wrap->toggle(matches, anim::type::instant);
		}, wrap->lifetime());
	};

	for (const auto &category : categories) {
		addCategory(category.title, [&](
				not_null<Ui::VerticalLayout*> inner,
				std::vector<QString> &searchable) {
			for (const auto name : category.options) {
				searchable.push_back(addOption(inner, name));
			}
		});
	}

	addCategory(u"기타"_q, [&](
			not_null<Ui::VerticalLayout*> inner,
			std::vector<QString> &searchable) {
		if (base::options::lookup<bool>(kOptionFastButtonsMode).value()) {
			searchable.push_back(addOption(inner, kOptionFastButtonsMode));
		}
		searchable.push_back(AddFavoriteLinkButton(
			window,
			inner,
			rpl::duplicate(query),
			registerHighlight));
	});
}

} // namespace

Experimental::Experimental(
	QWidget *parent,
	not_null<Window::SessionController*> controller)
: Section(parent, controller) {
	setupContent();
}

Experimental::~Experimental() = default;

rpl::producer<QString> Experimental::title() {
	return tr::lng_settings_experimental();
}

void Experimental::fillTopBarMenu(const Ui::Menu::MenuCallback &addAction) {
	const auto window = &controller()->window();
	addAction(
		u"내보내기"_q,
		[=] {
			TextUtilities::SetClipboardText(
				{ EncodeOptionsToText(base::options::serialize()) });
			window->showToast({
				.text = { u"실험 설정 코드를 복사했습니다."_q },
				.iconLottie = u"toast/copy"_q,
				.iconLottieSize = st::toastLottieIconSize,
			});
		},
		&st::menuIconCopy);
	const auto reload = [=] {
		_reloadOptionsRequests.fire({});
	};
	addAction(
		u"가져오기"_q,
		[=] {
			const auto result = ImportOptions(
				QGuiApplication::clipboard()->text());
			if (result == ImportResult::Invalid) {
				window->show(Box(ImportOptionsBox, window, reload));
				return;
			} else if (result == ImportResult::Unsupported) {
				window->showToast(u"코드는 맞지만 데이터 형식을 지원하지 않습니다."_q);
				return;
			}
			reload();
			window->showToast(u"클립보드의 코드에서 실험 설정을 가져왔습니다."_q);
		},
		&st::menuIconImportTheme);
}

void Experimental::setInnerFocus() {
	if (_searchField) {
		_searchField->setFocus();
	} else {
		setFocus();
	}
}

void Experimental::showFinished() {
	AbstractSection::showFinished();
	for (const auto &[id, widget] : _highlights) {
		if (widget) {
			controller()->checkHighlightControl(id, widget);
		}
	}
}

base::weak_qptr<Ui::RpWidget> Experimental::createPinnedToTop(
		not_null<QWidget*> parent) {
	auto search = CreateSectionSearchRow(parent, _query.current());
	_searchController = std::move(search.controller);
	const auto row = search.row;
	_searchField = search.field;

	_searchController->queryValue(
	) | rpl::on_next([=](QString text) {
		_query = std::move(text);
	}, row->lifetime());

	return base::make_weak(row);
}

void Experimental::setupContent() {
	const auto content = Ui::CreateChild<Ui::VerticalLayout>(this);

	SetupExperimental(
		&controller()->window(),
		content,
		_reloadOptionsRequests.events(),
		_query.value(),
		[this](const QString &id, not_null<QWidget*> widget) {
			_highlights.push_back({ id, widget.get() });
		});

	Ui::ResizeFitChild(this, content);
}

} // namespace Settings
