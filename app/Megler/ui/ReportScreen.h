// A compatibility report's form (docs/REPORTS.md): what is sent of the device and the app, the user's answer to how it
// works and a comment, the log as it will go (made ready while the form is open: shell/Report.h), "View What Will Be Sent"
// with the summary and every line of the scrubbed log, and Send, which alone sends anything. Opened from an app's page
// (Report How It Works), from the end of an app that ended with a fault (Send the Log), and from the Log screen (Send All
// Logs).
#pragma once

#include "shell/Report.h"
#include "ui/AppShell.h"

namespace megler::app::ui {

std::shared_ptr<Page> makeReportScreen(AppShell& shell, report::Subject subject);

/// Megler's Settings' section of the reports: on or off, the Windows Hello key, where the queue stands.
winrt::Windows::UI::Xaml::UIElement reportsSettingsSection(AppShell& shell, std::function<void()> rebuild);

} // namespace megler::app::ui
