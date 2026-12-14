#pragma once

#include <functional>

// The host's window around the editor (14-12-2026). In Live a double click on its title bar filled the whole screen,
// width and all; the user wants the window as tall as the screen with the plugin's proportion kept, as the old
// «Alt. máx.» button did. Windows only: elsewhere hook() does nothing.
namespace HostWindow
{
// `nativeChild` is the editor's own native window. Its top-level window is hooked only when it is a window of the
// editor alone (its inside the editor's size, give or take its borders), never a host's main window. A double click on
// its title bar, or its Maximise, call `onMaximise` instead; a window already maximised is restored as usual.
// Returns the window hooked (nullptr: none).
void* hook (void* nativeChild, int editorWidth, int editorHeight, std::function<void()> onMaximise);
void unhook (void* window);
// The top-level window of a native window (nullptr elsewhere than Windows).
void* topLevelOf (void* nativeChild);
// The room the inside of `window` has on its monitor (the monitor's work area less the window's own frame and title
// bar), in the same pixels as its inside now: false when unknown. The host's title bar is not the same height everywhere
// (14-12-2026: on a 4K screen Live's is three times the 36 px once assumed, and the window ran off the bottom).
bool roomFor (void* window, int& insideWidth, int& insideHeight, int& roomWidth, int& roomHeight);
// The window moved up (or left) so that all of it is on its monitor's work area, if it fits.
void keepOnScreen (void* window);
}
