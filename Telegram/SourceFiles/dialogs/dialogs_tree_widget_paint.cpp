#include "dialogs/dialogs_tree_widget.h"

#include "dialogs/dialogs_tree_widget_common.h"
#include "data/data_drafts.h"
#include "data/data_forum_topic.h"
#include "data/data_peer.h"
#include "data/data_thread.h"
#include "dialogs/ui/dialogs_layout.h"
#include "history/history.h"
#include "ui/effects/animation_value.h"
#include "ui/effects/ripple_animation.h"
#include "ui/empty_userpic.h"
#include "ui/painter.h"
#include "ui/widgets/popup_menu.h"
#include "styles/style_dialogs.h"

#include <array>

namespace Dialogs {
namespace {

using namespace Tree;

// Draws the badge after x, centered in the given height, returns its end.
int PaintBadge(
		QPainter &p,
		int x,
		int top,
		int height,
		const QString &label,
		const QColor &bg,
		const QColor &fg) {
	if (label.isEmpty()) {
		return x;
	}
	const auto space = BadgeSpace(label);
	const auto badge = QRect(
		x + Scaled(3),
		top + (height - BadgeHeight()) / 2,
		space - Scaled(3),
		BadgeHeight());
	p.setPen(Qt::NoPen);
	p.setBrush(bg);
	p.drawRoundedRect(badge, BadgeHeight() / 2., BadgeHeight() / 2.);
	p.setFont(BadgeFont());
	p.setPen(fg);
	p.drawText(badge, Qt::AlignCenter, label);
	return x + space;
}

// The opened chat: filled pill with an accent bar on its left edge.
void PaintSelection(QPainter &p, QRect pill) {
	const auto radius = Scaled(kPillRadius);
	const auto bar = Scaled(3);
	p.setPen(Qt::NoPen);
	p.setBrush(st::dialogsBgActive);
	p.drawRoundedRect(pill, radius, radius);
	p.setBrush(st::windowActiveTextFg);
	p.drawRoundedRect(
		QRect(pill.x(), pill.y() + Scaled(6), bar, pill.height() - Scaled(12)),
		bar / 2.,
		bar / 2.);
}

// Points right when closed (open == 0), down when open (open == 1).
void PaintChevron(
		QPainter &p,
		QPointF center,
		float64 open,
		const QColor &color) {
	const auto size = Scaled(4) * IconScale();
	const auto points = std::array{
		QPointF(-size, -size / 2.),
		QPointF(0., size / 2.),
		QPointF(size, -size / 2.),
	};
	p.save();
	p.setPen(QPen(
		color,
		Scaled(16) / 10.,
		Qt::SolidLine,
		Qt::RoundCap,
		Qt::RoundJoin));
	p.translate(center);
	p.rotate((open - 1.) * 90.);
	p.drawPolyline(points.data(), int(points.size()));
	p.restore();
}

// Something typed there and not sent yet.
[[nodiscard]] bool HasDraft(not_null<Data::Thread*> thread) {
	const auto history = thread->owningHistory();
	const auto rootId = thread->topicRootId();
	return !Data::DraftIsNull(history->cloudDraft(rootId, PeerId()))
		|| !Data::DraftIsNull(history->localDraft(rootId, PeerId()));
}

} // namespace

using namespace Tree;

// Inset from the column edges, a topic cell only from its neighbors.
QRect TreeWidget::PillRect(const Line &line, int top) {
	const auto skip = Scaled((line.kind == Kind::Topic) ? 1 : kPillSkip);
	return QRect(line.left, top, line.width, RowHeight()).marginsRemoved(
		{ skip, Scaled(1), skip, Scaled(1) });
}

std::pair<QString, QString> TreeWidget::BadgeLabels(const Line &line) {
	return {
		(line.mention
			? u"@"_q
			: (line.unread > 0)
			? QString::number(line.unread)
			: QString()),
		(line.quiet > 0) ? QString::number(line.quiet) : QString(),
	};
}

float64 TreeWidget::hoverValue(const LineId &id) const {
	const auto target = (id == _hovered) ? 1. : 0.;
	const auto i = _hoverFades.find(id);
	return (i != end(_hoverFades)) ? i->second.value(target) : target;
}

void TreeWidget::paintTabs() {
	auto p = Painter(_tabs);
	auto hq = PainterHighQualityEnabler(p);
	p.fillRect(_tabs->rect(), st::dialogsBg);
	const auto track = _tabs->rect().marginsRemoved(
		{ Scaled(kTabsSkip), Scaled(4), Scaled(kTabsSkip), Scaled(4) });
	const auto radius = Scaled(kPillRadius);
	p.setPen(Qt::NoPen);
	p.setBrush(st::dialogsBgOver);
	p.drawRoundedRect(track, radius, radius);

	const auto font = Zoomed(st::semiboldFont);
	const auto half = track.width() / 2;
	for (const auto unread : { false, true }) {
		const auto rect = QRect(
			track.x() + (unread ? half : 0),
			track.y(),
			unread ? (track.width() - half) : half,
			track.height());
		const auto on = (unread == _unreadTab);
		if (on) {
			p.setPen(Qt::NoPen);
			p.setBrush(st::dialogsBgActive);
			p.drawRoundedRect(rect, radius, radius);
		}
		const auto pin = isCollapsed(unread ? kPinUnreadKey : kPinAllKey)
			? u"📌 "_q
			: QString();
		const auto text = pin + (unread ? u"안 읽음"_q : u"전체"_q);
		const auto loud = !unread
			? QString()
			: _tabCounts.mention
			? u"@"_q
			: (_tabCounts.unread > 0)
			? QString::number(_tabCounts.unread)
			: QString();
		const auto quiet = (unread && _tabCounts.quiet > 0)
			? QString::number(_tabCounts.quiet)
			: QString();
		const auto full = font->width(text)
			+ BadgeSpace(loud)
			+ BadgeSpace(quiet);
		auto x = rect.x() + std::max((rect.width() - full) / 2, 0);
		const auto fg = on
			? st::dialogsNameFgActive->c
			: st::dialogsTextFg->c;
		p.setFont(font);
		p.setPen(fg);
		p.drawText(
			QRect(x, rect.y(), font->width(text), rect.height()),
			Qt::AlignLeft | Qt::AlignVCenter,
			text);
		x += font->width(text);
		auto faint = fg;
		faint.setAlphaF(0.18);
		x = PaintBadge(
			p,
			x,
			rect.y(),
			rect.height(),
			loud,
			st::attentionButtonFg->c,
			st::dialogsUnreadFg->c);
		PaintBadge(p, x, rect.y(), rect.height(), quiet, faint, fg);
	}
}

QRect TreeWidget::glideRect() const {
	const auto to = PillRect(_lines[_selected], _lines[_selected].top);
	const auto progress = _glide.value(1.);
	return QRect(
		anim::interpolate(_glideFrom.x(), to.x(), progress),
		anim::interpolate(_glideFrom.y(), to.y(), progress),
		anim::interpolate(_glideFrom.width(), to.width(), progress),
		to.height());
}

void TreeWidget::paintEvent(QPaintEvent *e) {
	auto p = Painter(this);
	const auto clip = e->rect();
	p.fillRect(clip, st::dialogsBg);
	if (_lines.empty() && (_unreadTab || !_query.isEmpty())) {
		p.setFont(Zoomed(st::dialogsTextFont));
		p.setPen(st::dialogsTextFg);
		p.drawText(
			QRect(0, headerHeight(), width(), 2 * RowHeight()),
			Qt::AlignCenter,
			(_unreadTab
				? u"안 읽은 대화가 없어요"_q
				: u"맞는 방이 없어요"_q));
	}
	if (_glide.animating() && _selected >= 0) {
		// On its way the highlight is under every row, not part of one.
		auto hq = PainterHighQualityEnabler(p);
		PaintSelection(p, glideRect());
	}

	const auto sliding = _slide.animating();
	const auto progress = _slide.value(1.);
	// Bottom-up: after a toggle rows travel from their old place, and a row
	// that just appeared stays clipped above the travelling one below it.
	auto limit = height();
	for (auto i = int(_lines.size()) - 1; i >= 0; --i) {
		auto top = _lines[i].top;
		if (!sliding) {
			if (top <= clip.bottom() && top + RowHeight() > clip.top()) {
				paintLine(p, i, top);
			}
			continue;
		}
		const auto was = _slideFrom.find(IdOf(_lines[i]));
		if (was != end(_slideFrom)) {
			top = anim::interpolate(was->second, top, progress);
			paintLine(p, i, top);
			limit = top;
		} else {
			p.save();
			p.setClipRect(QRect(0, 0, width(), limit), Qt::IntersectClip);
			p.setOpacity(progress);
			paintLine(p, i, top);
			p.restore();
		}
	}
}

void TreeWidget::paintLine(Painter &p, int index, int top) {
	const auto &line = _lines[index];
	const auto id = IdOf(line);
	const auto rect = QRect(0, top, width(), RowHeight());
	const auto pill = PillRect(line, top);
	const auto radius = Scaled(kPillRadius);
	const auto selected = (index == _selected);
	const auto restore = gsl::finally([&, was = p.opacity()] {
		p.setOpacity(was);
	});
	if (_dragging
		&& _dragTopic
		&& line.thread.get() == _dragTopic.get()
		&& line.filterId == _dragFrom) {
		p.setOpacity(p.opacity() * 0.4); // The row being carried.
	}
	// Only an opened chat or topic gets the accent color,
	// once the gliding highlight has mostly arrived.
	const auto highlighted = selected && (line.kind != Kind::Section);
	const auto active = highlighted && (_glide.value(1.) >= 0.5);
	const auto hover = (_menu && !_menu->isHidden() && id == _menuId)
		? 1.
		: hoverValue(id);
	const auto opacity = p.opacity();
	auto hq = PainterHighQualityEnabler(p);

	p.setPen(Qt::NoPen);
	if (highlighted) {
		if (!_glide.animating()) {
			PaintSelection(p, pill);
		}
	} else if (selected) {
		p.setBrush(st::dialogsBgOver);
		p.drawRoundedRect(pill, radius, radius);
	} else if (hover > 0.) {
		p.setOpacity(opacity * hover);
		p.setBrush(st::dialogsBgOver);
		p.drawRoundedRect(pill, radius, radius);
		p.setOpacity(opacity);
	}
	if (_ripple && id == _rippleId) {
		_ripple->paint(
			p,
			pill.x(),
			pill.y(),
			width(),
			active ? &st::dialogsRippleBgActive->c : nullptr);
		p.setOpacity(opacity);
		if (_ripple->empty()) {
			_ripple = nullptr;
		}
	}

	// A thin guide ties the topics to their chat, drawn once per row.
	if (line.kind == Kind::Topic
		&& (!index || _lines[index - 1].top != line.top)) {
		const auto first = !index || (_lines[index - 1].kind != Kind::Topic);
		auto next = index + 1;
		while (next != int(_lines.size()) && _lines[next].top == line.top) {
			++next;
		}
		const auto last = (next == int(_lines.size()))
			|| (_lines[next].kind != Kind::Topic);
		// Under the middle of the chat's photo, three indents to the left.
		const auto x = AvatarLeft(Scaled(kPadding)
			+ Scaled(kIconWidth)
			+ (indentDepth(line) - 2) * Scaled(kIndent)) + AvatarSize() / 2;
		const auto from = top + (first ? Scaled(2) : 0);
		const auto till = top + RowHeight() - (last ? Scaled(6) : 0);
		const auto thickness = Scaled(15) / 10.;
		auto color = st::dialogsTextFg->c;
		color.setAlphaF(0.3);
		p.fillRect(
			QRectF(x - thickness / 2., from, thickness, till - from),
			color);
	}

	const auto nameFg = active ? st::dialogsNameFgActive : st::dialogsNameFg;
	const auto toggleFg = active ? st::dialogsNameFgActive : st::dialogsTextFg;
	const auto open = (_slide.animating() && line.key == _slideKey)
		? (line.expanded ? _slide.value(1.) : (1. - _slide.value(1.)))
		: (line.expanded ? 1. : 0.);
	// Unread counts sit right after the name:
	// red for what notifies, faint for what is muted.
	const auto labels = BadgeLabels(line);
	const auto &loudLabel = labels.first;
	const auto &quietLabel = labels.second;
	const auto drawName = [&](
			const style::font &font,
			int left,
			int right,
			float64 badges) {
		const auto taken = (badges > 0.)
			? (BadgeSpace(loudLabel) + BadgeSpace(quietLabel))
			: 0;
		const auto name = font->elided(
			(line.kind == Kind::Topic) ? TopicLabel(line.text) : line.text,
			std::max(right - left - taken, 0));
		p.setFont(font);
		p.drawText(
			QRect(left, top, std::max(right - left, 0), RowHeight()),
			Qt::AlignLeft | Qt::AlignVCenter,
			name);
		if (!taken) {
			return left + font->width(name);
		}
		const auto was = p.opacity();
		p.setOpacity(was * badges);
		auto x = std::min(left + font->width(name), right - taken);
		const auto faintFg = active
			? st::dialogsNameFgActive->c
			: st::dialogsTextFg->c;
		auto faintBg = faintFg;
		faintBg.setAlphaF(0.18);
		x = PaintBadge(
			p,
			x,
			top,
			RowHeight(),
			loudLabel,
			st::attentionButtonFg->c,
			st::dialogsUnreadFg->c);
		x = PaintBadge(p, x, top, RowHeight(), quietLabel, faintBg, faintFg);
		p.setOpacity(was);
		return x;
	};

	const auto left = Scaled(kPadding) + indentDepth(line) * Scaled(kIndent);

	if (line.kind == Kind::Section) {
		if (_dragging
			&& _dropFilter
			&& line.depth == 0
			&& line.filterId == _dropFilter) {
			p.setPen(QPen(st::windowBgActive->c, Scaled(2)));
			p.setBrush(Qt::NoBrush);
			p.drawRoundedRect(pill.adjusted(1, 1, -1, -1), radius, radius);
		}
		const auto icon = iconOf(line.key);
		// An empty icon slot shows its "+" only under the mouse,
		// and only folder headers take an icon.
		const auto plus = line.key.startsWith(u"f:"_q) ? hover : 0.;
		p.setOpacity(icon.isEmpty() ? (opacity * plus) : opacity);
		p.setFont(Zoomed(st::semiboldFont));
		p.setPen(icon.isEmpty() ? st::dialogsTextFg : nameFg);
		p.drawText(
			QRect(left, top, Scaled(kIconWidth), RowHeight()),
			Qt::AlignCenter,
			icon.isEmpty() ? u"+"_q : icon);
		p.setOpacity(opacity);
		const auto chevron = left + Scaled(kIconWidth);
		PaintChevron(
			p,
			QPointF(chevron + Scaled(kToggleWidth) / 2., rect.center().y() + 1),
			open,
			toggleFg->c);
		p.setPen(toggleFg);
		drawName(
			Zoomed(st::semiboldFont),
			chevron + Scaled(kToggleWidth) + Scaled(4),
			width() - Scaled(kPadding),
			1. - open); // A closed section tells what waits inside.
		return;
	}

	// Names line up under the folder name, past the folder icon slot.
	const auto icon = iconOf(line.iconKey);
	const auto size = AvatarSize();
	const auto cell = (line.kind == Kind::Topic);
	const auto nameLeft = cell
		? (line.left + Scaled(4) + size + Scaled(3))
		: (Scaled(kPadding)
			+ Scaled(kIconWidth)
			+ (indentDepth(line) + 1) * Scaled(kIndent));
	const auto avatar = QRect(
		cell ? (line.left + Scaled(4)) : AvatarLeft(nameLeft),
		top + (RowHeight() - size) / 2,
		size,
		size);
	const auto thread = line.thread.get();
	const auto history = (thread && line.kind == Kind::Chat)
		? thread->asHistory()
		: nullptr;
	const auto topic = thread ? thread->asTopic() : nullptr;
	if (!icon.isEmpty()) {
		p.setFont(Zoomed(st::dialogsTextFont));
		p.setPen(nameFg);
		p.drawText(avatar, Qt::AlignCenter, icon);
	} else if (topic) {
		// Telegram draws the topic's own picture, centered as in a narrow row,
		// at one fixed size, so the painter stretches it with the text.
		const auto base = Scaled(kRowHeight - 8);
		p.save();
		p.setRenderHint(QPainter::SmoothPixmapTransform);
		p.translate(QRectF(avatar).center());
		p.scale(IconScale(), IconScale());
		p.translate(-base / 2., -st::defaultDialogRow.height / 2.);
		topic->paintUserpic(p, _topicView, {
			.st = &st::defaultDialogRow,
			.currentBg = st::dialogsBg->b,
			.now = crl::now(),
			.width = base,
			.active = active,
			.selected = selected,
			.paused = true,
			.narrow = true,
		});
		p.restore();
	} else if (!history) {
		// The thread is gone, the next rebuild drops the row.
	} else if (history->peer->isSelf()) {
		Ui::EmptyUserpic::PaintSavedMessages(
			p,
			avatar.x(),
			avatar.y(),
			width(),
			size);
	} else if (history->peer->isRepliesChat()) {
		Ui::EmptyUserpic::PaintRepliesMessages(
			p,
			avatar.x(),
			avatar.y(),
			width(),
			size);
	} else {
		history->peer->paintUserpicLeft(
			p,
			_userpics[history->peer->id],
			avatar.x(),
			avatar.y(),
			width(),
			size);
	}
	if (line.expandable) {
		PaintChevron(
			p,
			QPointF(width() - Scaled(kPadding) - Scaled(kToggleWidth) / 2., rect.center().y() + 1),
			open,
			toggleFg->c);
	}

	const auto draft = thread
		&& !line.expandable
		&& thread != _active.get()
		&& HasDraft(thread);
	const auto nameRight = (cell
		? (line.left + line.width - Scaled(1))
		: (width() - Scaled(kPadding)))
		- (line.expandable ? Scaled(kToggleWidth) + 4 : 0)
		- (draft ? Scaled(kDraftWidth) : 0);
	p.setPen(nameFg);
	const auto nameEnd = drawName(
		(line.unread > 0 || line.quiet > 0)
			? Zoomed(st::semiboldFont)
			: Zoomed(st::dialogsTextFont),
		nameLeft,
		nameRight,
		1.);
	if (draft) {
		p.setFont(Zoomed(st::dialogsTextFont));
		p.setPen(nameFg);
		p.drawText(
			QRect(
				std::min(int(nameEnd), nameRight),
				top,
				Scaled(kDraftWidth),
				RowHeight()),
			Qt::AlignCenter,
			u"✏️"_q);
	}

	if (_dragging
		&& _dropTopic
		&& thread == _dropTopic.get()
		&& line.filterId == _dragFrom) {
		const auto thickness = Scaled(3);
		const auto x = _dropAfter
			? (line.left + line.width - thickness)
			: line.left;
		p.setPen(Qt::NoPen);
		p.setBrush(st::windowBgActive);
		p.drawRoundedRect(
			QRect(x, top + Scaled(3), thickness, RowHeight() - Scaled(6)),
			thickness / 2.,
			thickness / 2.);
	}
}

} // namespace Dialogs
