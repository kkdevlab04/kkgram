// Left-column folder tree: folder sections, BOT subsections, forum topics.
#pragma once

#include "dialogs/dialogs_common.h"
#include "ui/rp_widget.h"

#include <QtCore/QString>
#include <QtCore/QStringList>
#include <vector>

namespace Window {
class SessionController;
} // namespace Window

namespace Data {
class Thread;
} // namespace Data

namespace Dialogs {

class TreeWidget final : public Ui::RpWidget {
public:
	TreeWidget(
		QWidget *parent,
		not_null<Window::SessionController*> controller);

	// 0 means "all chats": every folder is shown as its own section.
	void setFilter(FilterId filterId);
	void rebuild();

protected:
	void paintEvent(QPaintEvent *e) override;
	void mousePressEvent(QMouseEvent *e) override;
	void leaveEventHook(QEvent *e) override;
	void mouseMoveEvent(QMouseEvent *e) override;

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
		bool expandable = false;
		bool expanded = false;
		int unread = 0;
		bool mention = false;
		Data::Thread *thread = nullptr;
	};

	[[nodiscard]] int lineIndexAt(QPoint position) const;
	[[nodiscard]] bool isCollapsed(const QString &key) const;
	void toggleCollapsed(const QString &key);

	const not_null<Window::SessionController*> _controller;
	FilterId _filterId = 0;
	std::vector<Line> _lines;
	QStringList _collapsed;
	int _hovered = -1;
};

} // namespace Dialogs
