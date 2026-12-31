#pragma once

// The police menu's pages (mainmenu.cpp): the first page, with what's going on over the categories, the pages behind it,
// Settings, and the tabs of the MDT that show the same rows.

namespace mainmenu
{
void open();      // the first page
void openUnits(); // backup and units, over the first page: what the radio key opens
void setMdtTabs();
void lookCallOff(); // every frame: since when a transport can be called off
void reload();      // the keys in lpdfr.ini may have changed
}
