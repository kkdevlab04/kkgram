// Which of Telegram's own tab strips stay on screen next to the left tree.
#pragma once

#include <rpl/producer.h>

namespace Dialogs {

[[nodiscard]] bool FolderTabsShown(); // Folder tabs above the chat list.
[[nodiscard]] bool TopicTabsShown(); // Topic tabs inside a group forum.
void SetFolderTabsShown(bool shown);
void SetTopicTabsShown(bool shown);
[[nodiscard]] rpl::producer<> ViewOptionsChanges();

} // namespace Dialogs
