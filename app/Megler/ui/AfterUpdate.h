// Update All by itself at the first start of a new Megler that finds apps made by another (shell/AfterUpdate.h decides): the
// Library's own Update All, its progress in the Library, once for each version and resumed at the next start if Megler was
// closed in the middle of it; waiting, and saying why in the Library, while the battery is low and the phone not charging
// or an app runs in Megler. Or, as Settings or the testers' list say, only the listed apps (shell/AfterUpdate.h, Scope).
#pragma once

#include "shell/AfterUpdate.h"

#include <string>
#include <vector>

namespace megler::app::ui {
class AppShell;
}

namespace megler::app::ui::afterUpdate {

/// Megler, at every poll (UI thread): looks about once a second until it is done for this version.
void tick(AppShell& shell);
/// What the Library says while it waits; empty when it does not.
std::string waiting();
/// Which apps are updated by themselves now: as Settings say (settings::afterUpdate), else as the testers' list is there or not.
megler::app::afterUpdate::Scope scope();
/// The packages the testers' list names (empty where there is none, or before it is read).
std::vector<std::string> listed();

} // namespace megler::app::ui::afterUpdate
