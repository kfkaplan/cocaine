#pragma once

template <typename Publish>
void classix_update_menu_visibility(InterfaceLib::Globals* globals, Publish publish)
{
	if (!globals->menuBarInitialized) return;
	const bool hidden = globals->allocator.ToPointer<Common::SInt16>(0x0baa)->Get() == 0;
	if (hidden == globals->publishedMenuHidden) return;
	publish(hidden);
	globals->publishedMenuHidden = hidden;
}

inline void classix_sync_menu_visibility(InterfaceLib::Globals* globals)
{
	if (!globals->uiChannel) return;
	classix_update_menu_visibility(globals, [globals](bool hidden) {
		globals->ipc().PerformAction<void>(InterfaceLib::IPCMessage::SetMenuBarHidden, hidden);
	});
}
