// How the left tree is laid out and which of Telegram's tab strips stay.
#pragma once

#include <rpl/producer.h>

namespace Dialogs {

[[nodiscard]] bool FolderTabsShown(); // Folder tabs above the chat list.
[[nodiscard]] bool TopicTabsShown(); // Topic tabs inside a group forum.
void SetFolderTabsShown(bool shown);
void SetTopicTabsShown(bool shown);
[[nodiscard]] int TopicColumns(); // 2 to 8, zero follows the width.
void SetTopicColumns(int columns);
[[nodiscard]] bool TopicStacked(); // The name goes under the picture.
void SetTopicStacked(bool stacked);
[[nodiscard]] rpl::producer<> ViewOptionsChanges();

} // namespace Dialogs
