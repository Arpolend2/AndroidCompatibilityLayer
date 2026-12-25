// An app started again once its process has ended (megler_restart_asked: an app that restarts its own process, as
// ProcessPhoenix does -- Viber). One process runs one app here, and a process cannot start its own package again while it is
// alive: Windows hands the activation to the running process. So the app's own package, ending, asks Windows to restart it
// (CoreApplication.RequestRestartAsync, Windows 10 1709 on: a PC's) or, where Windows cannot (Windows 10 Mobile's 15063 API),
// asks Megler's own package (megler:relaunch?package=), which waits for the app's process to have ended and then starts the
// app again (player/SystemHost.cpp, startAgain; ui/AppShell.cpp, openLink).
//
// How Megler knows the process has ended: the ending process holds a file of the shared folder, relaunch\<package>, open and
// shared with no one until it ends -- Windows closes the handle as the process goes -- and Megler opens it unshared once it
// can. The two packages are of one publisher: the shared folder is the one place both reach.
//
// What is here is plain Win32, tested on a PC (core/tests/mg_shell_windows.cpp).
#pragma once

#include <string>

namespace megler::app::relaunch {

/// The file an app's process holds while it ends to be started again: <shared>\relaunch\<package>. Empty for a name that
/// is not a package's (letters, digits, '.' and '_' only) or with no shared folder.
std::wstring holdFile(const std::wstring& shared, const std::string& package);

/// Opens the file, made if need be, shared with no one, and keeps it open for the rest of the process: its end lets go of it.
/// The handle, or nullptr when it could not be (the reason in GetLastError).
void* hold(const std::wstring& shared, const std::string& package);

/// Lets go of a handle hold gave (the tests: a process lets go by ending).
void release(void* held);

/// Waits until nobody holds the file, at most `ms` milliseconds, looking every 50: true when nobody does (or there is no such
/// file), and the file is removed then; false when it is still held.
bool waitForEnd(const std::wstring& shared, const std::string& package, unsigned ms);

} // namespace megler::app::relaunch
