#include "dialogs/dialogs_tree_widget.h"

#include "dialogs/dialogs_tree_widget_common.h"
#include "dialogs/dialogs_view_options.h"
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

} // namespace

using namespace Tree;

// Inset from the column edges, a topic cell only from its neighbors.
QRect TreeWidget::PillRect(const Line &line, int top) {
	const auto skip = Scaled((line.kind == Kind::Topic) ? 1 : kPillSkip);
	return QRect(line.left, top, line.width, line.height).marginsRemoved(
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
	if (_lines.empty() && !_query.isEmpty()) {
		p.setFont(Zoomed(st::dialogsTextFont));
		p.setPen(st::dialogsTextFg);
		p.drawText(
			QRect(0, headerHeight(), width(), 2 * RowHeight()),
			Qt::AlignCenter,
			u"맞는 방이 없어요"_q);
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
			if (top <= clip.bottom() && top + _lines[i].height > clip.top()) {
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
	if (line.apart) {
		auto color = st::dialogsTextFg->c;
		color.setAlphaF(0.22);
		p.fillRect(
			QRect(
				Scaled(kPadding),
				top - Scaled(kRoomGap) / 2 - 1,
				width() - 2 * Scaled(kPadding),
				Scaled(1)),
			color);
	}
	const auto id = IdOf(line);
	const auto rect = QRect(0, top, width(), line.height);
	const auto pill = PillRect(line, top);
	const auto radius = Scaled(kPillRadius);
	const auto selected = (index == _selected);
	const auto restore = gsl::finally([&, was = p.opacity()] {
		p.setOpacity(was);
	});
	if (_dragging
		&& ((_dragTopic && line.thread.get() == _dragTopic.get())
			|| (_dragHistory && line.thread.get() == _dragHistory))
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
			+ (line.depth - 2) * Scaled(kIndent)) + AvatarSize() / 2;
		const auto from = top + (first ? Scaled(2) : 0);
		const auto till = top + line.height - (last ? Scaled(6) : 0);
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
		PaintChevron(
			p,
			QPointF(left + Scaled(kToggleWidth) / 2., rect.center().y() + 1),
			open,
			toggleFg->c);
		// A picked folder icon takes room, an empty slot does not.
		const auto slot = icon.isEmpty() ? 0 : Scaled(kIconWidth);
		if (slot) {
			p.setFont(Zoomed(st::semiboldFont));
			p.setPen(nameFg);
			p.drawText(
				QRect(left + Scaled(kToggleWidth), top, slot, RowHeight()),
				Qt::AlignCenter,
				icon);
		}
		const auto addsBots = (line.key == SectionKey(line.filterId, "m"));
		if (addsBots) {
			p.setFont(Zoomed(st::normalFont));
			p.setPen(st::windowActiveTextFg);
			p.drawText(
				QRect(NewBotLeft(width()), top, width(), RowHeight()),
				Qt::AlignLeft | Qt::AlignVCenter,
				kNewBotLabel);
		}
		p.setPen(toggleFg);
		drawName(
			Zoomed(st::semiboldFont),
			left + Scaled(kToggleWidth) + slot + Scaled(4),
			addsBots ? NewBotLeft(width()) : (width() - Scaled(kPadding)),
			1. - open); // A closed section tells what waits inside.
		return;
	}

	const auto icon = iconOf(line.iconKey);
	const auto size = AvatarSize();
	const auto cell = (line.kind == Kind::Topic);
	const auto stacked = cell && TopicStacked();
	const auto nameLeft = cell
		? (line.left + Scaled(4) + size + Scaled(3))
		: (Scaled(kPadding) + (line.depth + 1) * Scaled(kIndent));
	// Anything unread in an error topic tints the whole cell, muted or not.
	const auto alert = cell
		&& !active
		&& (line.unread > 0 || line.quiet > 0)
		&& line.text.contains(u"에러"_q);
	if (alert) {
		auto bg = st::attentionButtonFg->c;
		bg.setAlphaF(0.25);
		p.setPen(Qt::NoPen);
		p.setBrush(bg);
		p.drawRoundedRect(
			QRect(
				line.left,
				top + Scaled(2),
				line.width - Scaled(1),
				line.height - Scaled(4)),
			Scaled(kPillRadius),
			Scaled(kPillRadius));
	}
	const auto avatar = QRect(
		stacked
			? (line.left + (line.width - size) / 2)
			: cell
			? (line.left + Scaled(4))
			: AvatarLeft(nameLeft),
		top + (stacked ? Scaled(2) : (line.height - size) / 2),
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
	const auto room = (cell
		? (line.left + line.width - Scaled(1))
		: (width() - Scaled(kPadding)))
		- (line.expandable ? Scaled(kToggleWidth) + 4 : 0)
		- (draft ? Scaled(kDraftWidth) : 0);
	// In a narrow column the name stays, its mark waits for the mouse.
	auto status = cell ? _marks.text(thread) : QString();
	if (!status.isEmpty()) {
		const auto label = TopicLabel(line.text);
		const auto least = Zoomed(st::semiboldFont)->width(
			(label.size() > 2) ? (label.left(2) + u"…"_q) : label);
		if (room - nameLeft - MarkSpace(status) < least) {
			status = QString();
		}
	}
	const auto nameRight = room - MarkSpace(status);
	p.setPen(alert ? st::attentionButtonFg : nameFg);
	const auto &nameFont = (line.unread > 0 || line.quiet > 0)
		? st::semiboldFont
		: st::dialogsTextFont;
	if (stacked) {
		const auto font = Zoomed(nameFont);
		const auto under = avatar.y() + avatar.height();
		const auto inner = std::max(line.width - Scaled(2), 0);
		p.setFont(font);
		p.drawText(
			QRect(line.left, under, line.width, font->height),
			Qt::AlignCenter,
			font->elided(TopicLabel(line.text), inner));
		// The mark and the draft sign go under the name, whatever its width.
		auto note = _marks.text(thread);
		if (draft) {
			note = u"✏️"_q + note;
		}
		if (!note.isEmpty()) {
			p.setFont(BadgeFont());
			p.setPen(active ? st::dialogsNameFgActive : st::dialogsTextFg);
			p.drawText(
				QRect(
					line.left,
					under + font->height,
					line.width,
					BadgeFont()->height),
				Qt::AlignCenter,
				BadgeFont()->elided(note, inner));
		}
		status = QString();
	}
	const auto nameEnd = stacked ? 0. : drawName(
		Zoomed(nameFont),
		nameLeft,
		nameRight,
		0.); // The count sits on the picture.
	if (draft && !stacked) {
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
	if (!status.isEmpty()) {
		p.setFont(BadgeFont());
		p.setPen(active ? st::dialogsNameFgActive : st::dialogsTextFg);
		p.drawText(
			QRect(
				std::min(int(nameEnd), nameRight)
					+ (draft ? Scaled(kDraftWidth) : 0),
				top,
				MarkSpace(status),
				RowHeight()),
			Qt::AlignCenter,
			status);
	}

	const auto &count = loudLabel.isEmpty() ? quietLabel : loudLabel;
	if (!count.isEmpty()) {
		const auto small = BadgeFont();
		const auto font = style::font(
			small->size() - Scaled(1),
			small->flags(),
			small->family());
		const auto height = font->height - Scaled(1);
		const auto wide = std::max(height, font->width(count) + Scaled(5));
		const auto badge = QRect(
			avatar.x() + avatar.width() - wide + Scaled(5),
			std::max(top, avatar.y() - Scaled(3)),
			wide,
			height);
		auto faint = st::dialogsUnreadBgMuted->c;
		p.setPen(QPen(
			(active ? st::dialogsBgActive : st::dialogsBg)->c,
			Scaled(3) / 2.));
		p.setBrush(loudLabel.isEmpty() ? faint : st::attentionButtonFg->c);
		p.drawRoundedRect(badge, height / 2., height / 2.);
		p.setFont(font);
		p.setPen(st::dialogsUnreadFg);
		p.drawText(badge, Qt::AlignCenter, count);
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
			QRect(x, top + Scaled(3), thickness, line.height - Scaled(6)),
			thickness / 2.,
			thickness / 2.);
	}
	if (_dragging
		&& _dropChat
		&& thread
		&& line.filterId == _dragFrom
		&& thread->owningHistory() == _dropChat) {
		const auto next = (index + 1 < int(_lines.size()))
			? _lines[index + 1].thread.get()
			: nullptr;
		// Before a chat marks its own row, after it marks the last topic.
		if (_dropAfter
			? (!next || next->owningHistory() != _dropChat)
			: (line.kind == Kind::Chat)) {
			const auto thickness = Scaled(3);
			p.setPen(Qt::NoPen);
			p.setBrush(st::windowBgActive);
			p.drawRoundedRect(
				QRect(
					Scaled(kPadding),
					_dropAfter ? (top + line.height - thickness) : top,
					width() - 2 * Scaled(kPadding),
					thickness),
				thickness / 2.,
				thickness / 2.);
		}
	}
}

} // namespace Dialogs
