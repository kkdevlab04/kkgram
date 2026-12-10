// How the left tree is laid out and which of Telegram's tab strips stay.
#pragma once

#include <rpl/producer.h>

namespace Dialogs {

[[nodiscard]] bool FolderTabsShown(); // Folder tabs above the chat list.
[[nodiscard]] bool TopicTabsShown(); // Topic tabs inside a group forum.
void SetFolderTabsShown(bool shown);
void SetTopicTabsShown(bool shown);
[[nodiscard]] int TopicColumns(); // 2 or 3, zero follows the width.
void SetTopicColumns(int columns);
[[nodiscard]] rpl::producer<> ViewOptionsChanges();

} // namespace Dialogs
