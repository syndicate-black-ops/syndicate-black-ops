//========= SBO VGUI2: text field base =========//
//
// Purpose: the base of SBO's text fields (chat line, server browser, options, server menus, editors, GM search).
//          vgui2::TextEntry scrolls a line that is wider than the field and remembers how many characters are off to
//          the left. When a selection is erased, it moves the cursor back but not that scroll position, so the text
//          typed next lands in the hidden part. This class scrolls back to the cursor after each of those edits.
//
// SDK world (hl1_source_sdk headers).
//=================================================================//

#ifndef SBO_VGUI2_SBO_TEXT_ENTRY_H
#define SBO_VGUI2_SBO_TEXT_ENTRY_H

#include <vgui_controls/TextEntry.h>

class CSboTextEntry : public vgui2::TextEntry
{
	DECLARE_CLASS_SIMPLE(CSboTextEntry, vgui2::TextEntry);

public:
	CSboTextEntry(vgui2::Panel *pParent, const char *pName)
	    : BaseClass(pParent, pName)
	{
	}

	//! A selection erased: Backspace, Ctrl+X, Cut in the menu, typing or pasting over it
	void DeleteSelected() override
	{
		BaseClass::DeleteSelected();
		ScrollLeft();
	}
	//! The Delete key
	void Delete() override
	{
		BaseClass::Delete();
		ScrollLeft();
	}
	//! Ctrl+Z puts the cursor back too, to either side of what the field shows now
	void Undo() override
	{
		BaseClass::Undo();
		ScrollLeft();
		ScrollRight();
	}
};

#endif // SBO_VGUI2_SBO_TEXT_ENTRY_H
