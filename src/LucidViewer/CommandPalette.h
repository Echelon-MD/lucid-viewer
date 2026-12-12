#pragma once

class CKeyMap;

// Searchable command palette (Ctrl+Shift+P) listing Lucid Viewer actions with their shortcuts.
namespace CommandPalette {

	// Shows the modal command palette centered on hParent.
	// Returns the chosen command ID (IDM_*), or 0 if cancelled.
	int Show(HWND hParent, CKeyMap* pKeyMap);
}
