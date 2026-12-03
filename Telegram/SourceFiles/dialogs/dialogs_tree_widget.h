// Left-column folder tree: folder sections, BOT subsections, forum topics.
#pragma once

#include "base/unique_qptr.h"
#include "dialogs/dialogs_common.h"
#include "ui/rp_widget.h"

#include <QtCore/QString>
#include <QtGui/QImage>
#include <QtCore/QStringList>
#include <vector>

class QKeyEvent;
class QContextMenuEvent;

namespace Ui {
class PopupMenu;
} // namespace Ui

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

	// Returns true when the key was used by the tree.
	bool processKey(QKeyEvent *e);
	// Row rectangle of the keyboard selection, null when nothing is selected.
	[[nodiscard]] QRect selectedRect() const;

protected:
	void paintEvent(QPaintEvent *e) override;
	void mousePressEvent(QMouseEvent *e) override;
	void leaveEventHook(QEvent *e) override;
	void mouseMoveEvent(QMouseEvent *e) override;
	void contextMenuEvent(QContextMenuEvent *e) override;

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
		QString iconKey; // Icon key for Chat rows.
		bool expandable = false;
		bool expanded = false;
		int unread = 0;
		bool mention = false;
		Data::Thread *thread = nullptr;
	};

	[[nodiscard]] int lineIndexAt(QPoint position) const;
	[[nodiscard]] bool isCollapsed(const QString &key) const;
	void toggleCollapsed(const QString &key);
	void moveSelection(int delta);
	void openLine(int index);
	void saveState();
	void zoom(int delta);
	[[nodiscard]] QString iconOf(const QString &key) const;
	void setIcon(const QString &key, const QString &icon);
	void openIconMenu(const QString &key);
	[[nodiscard]] int rowHeight() const;

	const not_null<Window::SessionController*> _controller;
	FilterId _filterId = 0;
	std::vector<Line> _lines;
	QStringList _collapsed;
	int _hovered = -1;
	int _selected = -1;
	int _zoom = 0; // Font size step, changed with Ctrl +/-.
	base::unique_qptr<Ui::PopupMenu> _menu;
};

} // namespace Dialogs
