# ClassixInterfaceMenusFiles patches; included in Classix execution order.
  set(classix_menus_cpp "${classix_compat_dir}/InterfaceLib/Menus.cpp")
  file(READ ${classix_menus_cpp} classix_menus_text)
  classix_replace(
    "void InterfaceLib_GetMBarHeight(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_GetMBarHeight(InterfaceLib::Globals* globals, MachineState* state)
{
	InterfaceLib_LMGetMBarHeight(globals, state);
}]=]
    classix_menus_text "${classix_menus_text}")
  if(NOT classix_menus_text MATCHES "InterfaceLib_LMGetMBarHeight\\(globals, state\\)")
    message(FATAL_ERROR "Could not patch Classix GetMBarHeight")
  endif()
  classix_replace(
    "#include \"Todo.h\""
    [=[#include "Todo.h"
#include <cstring>
#include <stdexcept>
struct __attribute__((packed)) ClassixMenuBarHeader
{
	Common::UInt16 lastMenu;
	Common::SInt16 lastRight;
	Common::SInt16 mbResID;
};

struct __attribute__((packed)) ClassixMenuBarMenu
{
	Common::UInt32 menu;
	Common::SInt16 menuLeft;
};

struct __attribute__((packed)) ClassixHMenuBarHeader
{
	Common::UInt16 lastHMenu;
	Common::UInt32 menuTitleBits;
};

static_assert(sizeof(ClassixMenuBarHeader) == 6, "Unexpected MenuBarHeader size");
static_assert(sizeof(ClassixMenuBarMenu) == 6, "Unexpected MenuBarMenu size");
static_assert(sizeof(ClassixHMenuBarHeader) == 6, "Unexpected HMenuBarHeader size");

static uint32_t ClassixCopyMenuBar(InterfaceLib::Globals* globals, uint32_t handle)
{
	if (handle == 0) return 0;
	MachineState copy{};
	copy.r3 = handle;
	InterfaceLib_GetHandleSize(globals, &copy);
	const uint32_t size = copy.r3;
	const uint32_t source =
		globals->allocator.ToPointer<Common::UInt32>(handle)->Get();
	InterfaceLib_NewHandle(globals, &copy);
	const uint32_t destination =
		globals->allocator.ToPointer<Common::UInt32>(copy.r3)->Get();
	if (size != 0)
		std::memcpy(globals->allocator.ToPointer<void>(destination),
			globals->allocator.ToPointer<const void>(source), size);
	return copy.r3;
}

bool ClassixSetAppendedMenuMark(const InterfaceLib::Resources::MENU*, uint16_t, uint8_t);
bool ClassixSetAppendedMenuEnabled(const InterfaceLib::Resources::MENU*, uint16_t, bool);

void ClassixSetMenuItemEnabled(InterfaceLib::Globals* globals,
		MachineState* state, bool enabled)
{
	if (state->r3 == 0)
		throw std::invalid_argument("menu item state requires a menu handle");
	const uint16_t itemNumber = static_cast<uint16_t>(state->r4);
	Common::UInt32 menuAddressValue;
	if (!globals->allocator.ReadGuestMemory(state->r3, &menuAddressValue,
			sizeof(menuAddressValue)))
		throw std::runtime_error("menu item state received an unreadable menu handle");
	const uint32_t menuAddress = menuAddressValue.Get();
	const auto menuDetails = globals->allocator.GetDetails(menuAddress);
	if (menuAddress == 0 || !menuDetails)
		throw std::runtime_error("menu item state received an invalid menu handle");
	const uint32_t menuOffset = globals->allocator.GetAllocationOffset(menuAddress);
	if (menuOffset > menuDetails->Size() ||
			menuDetails->Size() - menuOffset < sizeof(InterfaceLib::Resources::MENU))
		throw std::runtime_error("menu item state received an incomplete menu");

	const auto* menu = globals->allocator.ToPointer<InterfaceLib::Resources::MENU>(
		menuAddress);
	auto* mutableMenu = globals->allocator.ToPointer<InterfaceLib::Resources::MENU>(
		menuAddress);
	const uint32_t mask = itemNumber < 32 ? uint32_t{1} << itemNumber : 0;
	if (itemNumber == 0) {
		const uint32_t flags = menu->enableFlags.Get();
		mutableMenu->enableFlags.Set(enabled ? flags | mask : flags & ~mask);
	} else {
		const size_t menuSize = menuDetails->Size() - menuOffset;
		auto* menuBytes = globals->allocator.ToPointer<uint8_t>(menuAddress);
		size_t itemOffset = sizeof(InterfaceLib::Resources::MENU) +
			menuBytes[sizeof(InterfaceLib::Resources::MENU) - 1];
		if (itemOffset >= menuSize)
			throw std::runtime_error("menu item state received an incomplete item list");

		size_t staticItemCount = 0;
		bool foundTerminator = false;
		while (itemOffset < menuSize) {
			const uint8_t titleLength = menuBytes[itemOffset];
			if (titleLength == 0) {
				foundTerminator = true;
				break;
			}
			const size_t itemSize = 1 + titleLength + 4;
			if (itemSize > menuSize - itemOffset)
				throw std::runtime_error("menu item state found a truncated item");
			++staticItemCount;
			if (staticItemCount == itemNumber) {
				if (itemNumber >= 32)
					throw std::runtime_error("menu item state exceeds the enable flag range");
				const uint32_t flags = menu->enableFlags.Get();
				const uint32_t itemMask = uint32_t{1} << itemNumber;
				mutableMenu->enableFlags.Set(
					enabled ? flags | itemMask : flags & ~itemMask);
				if (std::find(globals->menus.begin(), globals->menus.end(), menu) !=
						globals->menus.end())
					InterfaceLib_DrawMenuBar(globals, state);
				return;
			}
			itemOffset += itemSize;
		}
		if (!foundTerminator)
			throw std::runtime_error("menu item state found an unterminated item list");
		if (!ClassixSetAppendedMenuEnabled(menu,
				static_cast<uint16_t>(itemNumber - staticItemCount), enabled))
			throw std::runtime_error("menu item state references a missing item");
	}

	if (std::find(globals->menus.begin(), globals->menus.end(), menu) !=
			globals->menus.end())
		InterfaceLib_DrawMenuBar(globals, state);
}]=]
    classix_menus_text "${classix_menus_text}")
  classix_replace(
    "void InterfaceLib_GetMenuHandle(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_GetMenuHandle(InterfaceLib::Globals* globals, MachineState* state)
{
	InterfaceLib_GetMenu(globals, state);
}]=]
    classix_menus_text "${classix_menus_text}")
  classix_replace(
    "void InterfaceLib_GetMenuBar(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_GetMenuBar(InterfaceLib::Globals* globals, MachineState* state)
{
	state->r3 = ClassixCopyMenuBar(globals, globals->menuBarHandle);
}]=]
    classix_menus_text "${classix_menus_text}")
  classix_replace(
    "void InterfaceLib_GetNewMBar(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_GetNewMBar(InterfaceLib::Globals* globals, MachineState* state)
{
    	const uint16_t menuBarResourceId = static_cast<uint16_t>(state->r3);
    	auto* resource = globals->resources().GetRawResource(
    		Common::FourCharCode("MBAR"), menuBarResourceId);
    	if (resource == nullptr) {
    		state->r3 = 0;
    		return;
    	}

    	const uint8_t* resourceData = resource->begin();
    	const size_t resourceSize = static_cast<size_t>(resource->end() - resourceData);
    	if (resourceSize < sizeof(Common::UInt16))
    		throw std::runtime_error("GetNewMBar received an incomplete MBAR resource");
    	const uint16_t menuCount =
    		reinterpret_cast<const Common::UInt16*>(resourceData)->Get();
    	const size_t menuIdsSize =
    		sizeof(Common::UInt16) * (static_cast<size_t>(menuCount) + 1);
    	if (menuIdsSize > resourceSize)
    		throw std::runtime_error("GetNewMBar received a truncated MBAR resource");

    	std::vector<uint32_t> menuHandles;
    	menuHandles.reserve(menuCount);
    	for (uint16_t i = 0; i < menuCount; ++i) {
    		const uint16_t menuId = reinterpret_cast<const Common::UInt16*>(
    			resourceData + sizeof(Common::UInt16) * (static_cast<size_t>(i) + 1))->Get();
    		auto* menuResource = globals->resources().GetRawResource(
    			Common::FourCharCode("MENU"), menuId);
    		if (menuResource == nullptr)
    			throw std::runtime_error("GetNewMBar could not find a referenced MENU resource");
    		if (static_cast<size_t>(menuResource->end() - menuResource->begin()) <
    				sizeof(Resources::MENU))
    			throw std::runtime_error("GetNewMBar received an incomplete MENU resource");
    		menuHandles.push_back(globals->allocator.ToIntPtr(&menuResource->handle()));
    	}

    	const size_t lastMenuOffset = menuCount == 0 ? 0 :
    		sizeof(ClassixMenuBarHeader) +
    			(static_cast<size_t>(menuCount) - 1) * sizeof(ClassixMenuBarMenu);
    	if (lastMenuOffset > UINT16_MAX)
    		throw std::runtime_error("GetNewMBar menu bar exceeds the supported size");
    	const size_t dataSize = sizeof(ClassixMenuBarHeader) +
    		static_cast<size_t>(menuCount) * sizeof(ClassixMenuBarMenu) +
    		sizeof(ClassixHMenuBarHeader);

    	state->r3 = static_cast<uint32_t>(dataSize);
    	InterfaceLib_NewHandle(globals, state);
    	const uint32_t menuBarHandle = state->r3;
    	Common::UInt32 menuBarDataAddressValue;
    	if (!globals->allocator.ReadGuestMemory(menuBarHandle,
    			&menuBarDataAddressValue, sizeof(menuBarDataAddressValue)))
    		throw std::runtime_error("GetNewMBar could not read its new MenuBarHandle");
    	const uint32_t menuBarDataAddress = menuBarDataAddressValue.Get();
    	auto* header = globals->allocator.ToPointer<ClassixMenuBarHeader>(menuBarDataAddress);
    	header->lastMenu = static_cast<uint16_t>(lastMenuOffset);
    	header->lastRight = 0;
    	header->mbResID = static_cast<int16_t>(menuBarResourceId);

    	auto* menuEntries = globals->allocator.ToArray<ClassixMenuBarMenu>(
    		menuBarDataAddress + sizeof(ClassixMenuBarHeader), menuCount);
    	for (uint16_t i = 0; i < menuCount; ++i) {
    		menuEntries[i].menu = menuHandles[i];
    		menuEntries[i].menuLeft = 0;
    	}

    	auto* hierarchicalHeader = globals->allocator.ToPointer<ClassixHMenuBarHeader>(
    		menuBarDataAddress + sizeof(ClassixMenuBarHeader) +
    			static_cast<size_t>(menuCount) * sizeof(ClassixMenuBarMenu));
    	hierarchicalHeader->lastHMenu = 0;
    	hierarchicalHeader->menuTitleBits = 0;
    	state->r3 = menuBarHandle;
}]=]
    classix_menus_text "${classix_menus_text}")
  classix_replace(
    "void InterfaceLib_SetMenuBar(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_SetMenuBar(InterfaceLib::Globals* globals, MachineState* state)
{
	if (state->r3 == 0) {
		if (globals->menuBarHandle)
			globals->allocator.Deallocate(
				globals->allocator.ToPointer<void>(globals->menuBarHandle));
		globals->menuBarHandle = 0;
		globals->menus.clear();
		InterfaceLib_DrawMenuBar(globals, state);
		return;
	}

	Common::UInt32 menuBarDataAddressValue;
	if (!globals->allocator.ReadGuestMemory(state->r3, &menuBarDataAddressValue,
			sizeof(menuBarDataAddressValue)))
		throw std::runtime_error("SetMenuBar received an unreadable MenuBarHandle");
	const uint32_t dataAddress = menuBarDataAddressValue.Get();
	const auto dataDetails = globals->allocator.GetDetails(dataAddress);
	if (dataAddress == 0 || !dataDetails)
		throw std::runtime_error("SetMenuBar received an invalid MenuBarHandle");
	const uint32_t dataOffset = globals->allocator.GetAllocationOffset(dataAddress);
	if (dataOffset > dataDetails->Size() ||
			dataDetails->Size() - dataOffset < sizeof(ClassixMenuBarHeader))
		throw std::runtime_error("SetMenuBar received an incomplete MenuBarHandle");

	const size_t dataSize = dataDetails->Size() - dataOffset;
	ClassixMenuBarHeader header;
	if (!globals->allocator.ReadGuestMemory(dataAddress, &header, sizeof(header)))
		throw std::runtime_error("SetMenuBar could not read its MenuBarHeader");
	const size_t lastMenuOffset = header.lastMenu.Get();
	size_t menuCount = 0;
	if (lastMenuOffset != 0) {
		if (lastMenuOffset < sizeof(ClassixMenuBarHeader) ||
				(lastMenuOffset - sizeof(ClassixMenuBarHeader)) %
					sizeof(ClassixMenuBarMenu) != 0)
			throw std::runtime_error("SetMenuBar received an invalid last-menu offset");
		if (lastMenuOffset > dataSize ||
				sizeof(ClassixMenuBarMenu) > dataSize - lastMenuOffset)
			throw std::runtime_error("SetMenuBar received an incomplete menu list");
		menuCount = (lastMenuOffset - sizeof(ClassixMenuBarHeader)) /
			sizeof(ClassixMenuBarMenu) + 1;
	}

	std::vector<const Resources::MENU*> menus;
	menus.reserve(menuCount);
	for (size_t i = 0; i < menuCount; ++i) {
		const uint32_t menuEntryAddress = dataAddress +
			sizeof(ClassixMenuBarHeader) + i * sizeof(ClassixMenuBarMenu);
		ClassixMenuBarMenu menuEntry;
		if (!globals->allocator.ReadGuestMemory(menuEntryAddress, &menuEntry,
				sizeof(menuEntry)))
			throw std::runtime_error("SetMenuBar could not read a MenuBarMenu entry");
		const uint32_t menuHandleAddress = menuEntry.menu.Get();
		Common::UInt32 menuDataAddressValue;
		if (menuHandleAddress == 0 || !globals->allocator.ReadGuestMemory(
				menuHandleAddress, &menuDataAddressValue, sizeof(menuDataAddressValue)))
			throw std::runtime_error("SetMenuBar received an unreadable MenuRef");
		const uint32_t menuDataAddress = menuDataAddressValue.Get();
		const auto menuDetails = globals->allocator.GetDetails(menuDataAddress);
		if (menuDataAddress == 0 || !menuDetails)
			throw std::runtime_error("SetMenuBar received an invalid MenuRef");
		const uint32_t menuDataOffset =
			globals->allocator.GetAllocationOffset(menuDataAddress);
		if (menuDataOffset > menuDetails->Size() ||
				menuDetails->Size() - menuDataOffset < sizeof(Resources::MENU))
			throw std::runtime_error("SetMenuBar received an incomplete MENU resource");
		menus.push_back(globals->allocator.ToPointer<const Resources::MENU>(
			menuDataAddress));
	}

	const uint32_t installedHandle = ClassixCopyMenuBar(globals, state->r3);
	if (globals->menuBarHandle)
		globals->allocator.Deallocate(
			globals->allocator.ToPointer<void>(globals->menuBarHandle));
	globals->menuBarHandle = installedHandle;
	globals->menus.swap(menus);
	InterfaceLib_DrawMenuBar(globals, state);
}]=]
    classix_menus_text "${classix_menus_text}")
  classix_replace(
    "void InterfaceLib_DisposeMenu(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_DisposeMenu(InterfaceLib::Globals* globals, MachineState* state)
{
	if (state->r3 == 0)
		return;
	const uint32_t menuAddress =
		globals->allocator.ToPointer<Common::UInt32>(state->r3)->Get();
	if (menuAddress == 0)
		return;
	const auto* menu = globals->allocator.ToPointer<Resources::MENU>(menuAddress);
	const size_t previousCount = globals->menus.size();
	auto current = globals->menus.begin();
	while (current != globals->menus.end()) {
		if (*current == menu)
			current = globals->menus.erase(current);
		else
			++current;
	}
	if (globals->menus.size() != previousCount)
		InterfaceLib_DrawMenuBar(globals, state);
}]=]
    classix_menus_text "${classix_menus_text}")
  classix_replace(
    "void InterfaceLib_DisableItem(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_DisableItem(InterfaceLib::Globals* globals, MachineState* state)
{
	ClassixSetMenuItemEnabled(globals, state, false);
}]=]
    classix_menus_text "${classix_menus_text}")
  classix_replace(
    "void InterfaceLib_EnableItem(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_EnableItem(InterfaceLib::Globals* globals, MachineState* state)
{
	ClassixSetMenuItemEnabled(globals, state, true);
}]=]
    classix_menus_text "${classix_menus_text}")
  classix_replace(
    [=[void InterfaceLib_CheckItem(InterfaceLib::Globals* globals, MachineState* state)
{
	uint32_t pointerAddress = *globals->allocator.ToPointer<Common::UInt32>(state->r3);
	const Resources::MENU* menu = globals->allocator.ToPointer<Resources::MENU>(pointerAddress);
	
	uint16_t menuIndex = menu->menuId;
	uint16_t itemIndex = static_cast<uint16_t>(state->r4 - 1); // Classic menus are 1-based
	bool check = state->r5;
	globals->ipc().PerformAction<void>(IPCMessage::CheckItem, menuIndex, itemIndex, check);
}]=]
    [=[void InterfaceLib_CheckItem(InterfaceLib::Globals* globals, MachineState* state)
{
	MachineState mark = *state;
	mark.r5 = static_cast<uint8_t>(state->r5) ? 0x12 : 0;
	InterfaceLib_SetItemMark(globals, &mark);
}]=]
    classix_menus_text "${classix_menus_text}")
  classix_replace(
    "void InterfaceLib_SetItemMark(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_SetItemMark(InterfaceLib::Globals* globals, MachineState* state)
{
	if (state->r3 == 0)
		throw std::invalid_argument("SetItemMark requires a menu handle");
	const uint16_t itemNumber = static_cast<uint16_t>(state->r4);
	if (itemNumber == 0)
		return;
	const uint32_t menuAddress =
		globals->allocator.ToPointer<Common::UInt32>(state->r3)->Get();
	const auto menuDetails = globals->allocator.GetDetails(menuAddress);
	if (menuAddress == 0 || !menuDetails)
		throw std::runtime_error("SetItemMark received an invalid menu handle");
	const uint32_t menuOffset = globals->allocator.GetAllocationOffset(menuAddress);
	if (menuOffset > menuDetails->Size() ||
			menuDetails->Size() - menuOffset < sizeof(Resources::MENU))
		throw std::runtime_error("SetItemMark received an incomplete menu");
	const size_t menuSize = menuDetails->Size() - menuOffset;
	const auto* menu = globals->allocator.ToPointer<Resources::MENU>(menuAddress);
	auto* menuBytes = globals->allocator.ToPointer<uint8_t>(menuAddress);
	const auto publishMark = [&] {
		if (std::find(globals->menus.begin(), globals->menus.end(), menu) !=
				globals->menus.end())
			globals->ipc().PerformAction<void>(IPCMessage::CheckItem,
				static_cast<uint16_t>(menu->menuId), static_cast<uint16_t>(itemNumber - 1),
				static_cast<uint8_t>(state->r5) != 0);
	};
	const uint8_t menuTitleLength =
		menuBytes[sizeof(Resources::MENU) - 1];
	size_t itemOffset = sizeof(Resources::MENU) + menuTitleLength;
	if (itemOffset >= menuSize)
		throw std::runtime_error("SetItemMark received an incomplete menu item list");

	size_t staticItemCount = 0;
	bool foundTerminator = false;
	while (itemOffset < menuSize) {
		const uint8_t titleLength = menuBytes[itemOffset];
		if (titleLength == 0) {
			foundTerminator = true;
			break;
		}
		const size_t itemSize = 1 + titleLength + 4;
		if (itemSize > menuSize - itemOffset)
			throw std::runtime_error("SetItemMark found a truncated menu item");
		if (staticItemCount + 1 == itemNumber) {
			menuBytes[itemOffset + 1 + titleLength + 2] =
				static_cast<uint8_t>(state->r5);
			publishMark();
			return;
		}
		itemOffset += itemSize;
		++staticItemCount;
	}
	if (!foundTerminator)
		throw std::runtime_error("SetItemMark found an unterminated menu");

	const uint16_t appendedItemNumber =
		static_cast<uint16_t>(itemNumber - staticItemCount);
	if (ClassixSetAppendedMenuMark(menu, appendedItemNumber,
			static_cast<uint8_t>(state->r5)))
		publishMark();
}]=]
    classix_menus_text "${classix_menus_text}")
  file(WRITE ${classix_menus_cpp} "${classix_menus_text}")
  set(classix_mac_windows_cpp "${classix_compat_dir}/InterfaceLib/MacWindows.cpp")
  file(READ ${classix_mac_windows_cpp} classix_mac_windows_text)
  if(NOT classix_mac_windows_text MATCHES "ClassixFitInitialWindow")
    classix_prepend_once(classix_mac_windows_text "${classix_mac_windows_text}"
      "#include \"ClassixDesktop.h\"\n#include \"ClassixWindowStyle.h\"\n")
    classix_replace(
      "using namespace InterfaceLib::Resources;"
      [=[using namespace InterfaceLib::Resources;

static void ClassixFitInitialWindow(InterfaceLib::Rect& rect, uint16_t procID)
{
	if (classix_window_style(procID) != ClassixWindowStyle::Titled) return;
	const CGRect original = CGRectMake(rect.left.Get(), rect.top.Get(),
		rect.right.Get() - rect.left.Get(), rect.bottom.Get() - rect.top.Get());
	const CGRect placed = ClassixFitInitialTitledWindow(original,
		CGRectGetHeight(classix_desktop_bounds()), classix_desktop_menu_height());
	rect.top = static_cast<int16_t>(CGRectGetMinY(placed));
	rect.bottom = static_cast<int16_t>(CGRectGetMaxY(placed));
}]=]
      classix_mac_windows_text "${classix_mac_windows_text}")
    classix_replace(
      [=[	const InterfaceLib::Rect& rect = *globals->allocator.ToPointer<const InterfaceLib::Rect>(state->r4);]=]
      [=[	InterfaceLib::Rect rect = *globals->allocator.ToPointer<const InterfaceLib::Rect>(state->r4);
	ClassixFitInitialWindow(rect, static_cast<uint16_t>(state->r7));]=]
      classix_mac_windows_text "${classix_mac_windows_text}")
  endif()
  if(NOT classix_mac_windows_text MATCHES "ClassixFitInitialWindow\\(rect, static_cast<uint16_t>\\(state->r7\\)\\)")
    message(FATAL_ERROR "Could not constrain Classix initial window placement")
  endif()
  classix_replace(
    [=[	const char* pascalTitle = globals->allocator.ToPointer<const char>(state->r5);
	std::string cppTitle = PascalStringToCPPString(pascalTitle);]=]
    [=[	std::string cppTitle;
	if (state->r5 != 0) {
		uint8_t length = 0;
		if (!globals->allocator.ReadGuestMemory(state->r5, &length, 1))
			throw std::invalid_argument("NewCWindow received an inaccessible title");
		cppTitle.resize(length);
		if (length && (state->r5 == UINT32_MAX ||
				!globals->allocator.ReadGuestMemory(state->r5 + 1, cppTitle.data(), length)))
			throw std::invalid_argument("NewCWindow received a truncated title");
	}]=]
    classix_mac_windows_text "${classix_mac_windows_text}")
  classix_replace(
    "void InterfaceLib_InitWindows(InterfaceLib::Globals* globals, MachineState* state)\n{\n\t// nothing to do here\n}"
    [=[void InterfaceLib_InitWindows(InterfaceLib::Globals* globals, MachineState*)
{
	MachineState initialHeight{};
	initialHeight.r3 = 20;
	InterfaceLib_LMSetMBarHeight(globals, &initialHeight);
}]=]
    classix_mac_windows_text "${classix_mac_windows_text}")
  if(NOT classix_mac_windows_text MATCHES "InterfaceLib_LMSetMBarHeight\\(globals, &initialHeight\\)")
    message(FATAL_ERROR "Could not initialize Classix menu bar height")
  endif()
  if(NOT classix_mac_windows_text MATCHES "kernel/classix_window_record.h")
    classix_prepend_once(classix_mac_windows_text "${classix_mac_windows_text}" "#include \"kernel/classix_window_record.h\"\n")
  endif()
  if(NOT classix_mac_windows_text MATCHES "kernel/classix_region.h")
    classix_prepend_once(classix_mac_windows_text "${classix_mac_windows_text}" "#include \"kernel/classix_region.h\"\n")
  endif()
  if(NOT classix_mac_windows_text MATCHES "kernel/classix_window_manager.h")
    classix_prepend_once(classix_mac_windows_text "${classix_mac_windows_text}" "#include \"kernel/classix_window_manager.h\"\n")
  endif()
  if(NOT classix_mac_windows_text MATCHES "classix_init_desktop_pattern\\(globals\\)")
    classix_replace( "InterfaceLib_LMSetMBarHeight(globals, &initialHeight);"
      "InterfaceLib_LMSetMBarHeight(globals, &initialHeight);\n\tclassix_init_desktop_pattern(globals);"
      classix_mac_windows_text "${classix_mac_windows_text}")
  endif()
  if(NOT classix_mac_windows_text MATCHES "classix_init_gray_region")
    classix_replace( "InterfaceLib_LMSetMBarHeight(globals, &initialHeight);"
      "InterfaceLib_LMSetMBarHeight(globals, &initialHeight);\n\tif (globals->quickdrawGlobalsAddress) classix_init_gray_region(globals);"
      classix_mac_windows_text "${classix_mac_windows_text}")
  endif()
  classix_replace(
    "\n\tclassix_init_gray_region(globals);"
    "\n\tif (globals->quickdrawGlobalsAddress) classix_init_gray_region(globals);"
    classix_mac_windows_text "${classix_mac_windows_text}")
  classix_replace(
    "void InterfaceLib_GetGrayRgn(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    "void InterfaceLib_GetGrayRgn(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tclassix_get_gray_region(globals, state);\n}"
    classix_mac_windows_text "${classix_mac_windows_text}")
  if(NOT classix_mac_windows_text MATCHES "classix_init_gray_region" OR
     NOT classix_mac_windows_text MATCHES "classix_get_gray_region")
    message(FATAL_ERROR "Could not patch Classix Window Manager gray region")
  endif()
  classix_replace(
    "#include <sstream>"
    "#include <cstdio>\n#include <cstdlib>\n#include <cstring>\n#include <new>\n#include <sstream>\n#include <stdexcept>"
    classix_mac_windows_text "${classix_mac_windows_text}")
  classix_replace(
    "void InterfaceLib_InvalRect(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_InvalRect(InterfaceLib::Globals* globals, MachineState* state)
{
	if (state->r3 == 0)
		throw std::invalid_argument("InvalRect requires a rectangle");
	const auto rectDetails = globals->allocator.GetDetails(state->r3);
	if (!rectDetails)
		throw std::invalid_argument("InvalRect received an invalid rectangle");
	const size_t rectOffset =
		globals->allocator.GetAllocationOffset(state->r3);
	if (rectOffset > rectDetails->Size() ||
			rectDetails->Size() - rectOffset < sizeof(InterfaceLib::Rect))
		throw std::invalid_argument("InvalRect received a truncated rectangle");
	const InterfaceLib::Rect& rect =
		*globals->allocator.ToPointer<InterfaceLib::Rect>(state->r3);
	if (rect.left >= rect.right || rect.top >= rect.bottom)
		return;

	InterfaceLib::UGrafPort& port = globals->grafPorts.GetCurrentPort();
	CGContextRef context = globals->grafPorts.ContextOfGrafPort(port);
	if (context == nullptr)
		throw std::runtime_error("InvalRect requires a graphics context");
	const CGFloat top = static_cast<CGFloat>(rect.top);
	const CGFloat bottom = static_cast<CGFloat>(rect.bottom);
	const CGFloat left = static_cast<CGFloat>(rect.left);
	const CGFloat right = static_cast<CGFloat>(rect.right);
	const CGFloat contextHeight =
		static_cast<CGFloat>(CGBitmapContextGetHeight(context));
	const CGRect dirty = CGRectMake(left, contextHeight - bottom,
		right - left, bottom - top);
	const uint32_t key = globals->allocator.ToIntPtr(&port);
	if (!globals->grafPorts.UpdateRegion(port, dirty))
		globals->ipc().PerformAction<void>(
			InterfaceLib::IPCMessage::SetDirtyRect, key, dirty);
}]=]
    classix_mac_windows_text "${classix_mac_windows_text}")
  if(NOT classix_mac_windows_text MATCHES "InvalRect requires a rectangle")
    message(FATAL_ERROR "Could not patch Classix InvalRect")
  endif()
  if(NOT classix_mac_windows_text MATCHES "CLASSIX_INVAL_RECT_TRACE")
    classix_replace(
      "\tconst uint32_t key = globals->allocator.ToIntPtr(&port);\n\tif (!globals->grafPorts.UpdateRegion(port, dirty))"
      "\tconst uint32_t key = globals->allocator.ToIntPtr(&port);\n\tif (const char* trace = std::getenv(\"COCAINE_CLASSIX_TRACE_DRAWING\"); trace && *trace)\n\t\tstd::fprintf(stderr, \"CLASSIX_INVAL_RECT_TRACE port=0x%08x caller=0x%08x rect=(%d,%d,%d,%d)\\n\", key, state->lr, static_cast<int>(rect.left), static_cast<int>(rect.top), static_cast<int>(rect.right), static_cast<int>(rect.bottom));\n\tif (!globals->grafPorts.UpdateRegion(port, dirty))"
      classix_mac_windows_text "${classix_mac_windows_text}")
    if(NOT classix_mac_windows_text MATCHES "CLASSIX_INVAL_RECT_TRACE")
      message(FATAL_ERROR "Could not add invalidation diagnostics")
    endif()
    if(NOT classix_mac_windows_text MATCHES "classix_window_invalidation.h")
      classix_prepend_once(classix_mac_windows_text "${classix_mac_windows_text}" "#include \"kernel/classix_window_invalidation.h\"\n")
    endif()
    classix_replace(
      [=[	InterfaceLib::UGrafPort& port = globals->grafPorts.GetCurrentPort();
	CGContextRef context = globals->grafPorts.ContextOfGrafPort(port);
	if (context == nullptr)
		throw std::runtime_error("InvalRect requires a graphics context");
	const CGFloat top = static_cast<CGFloat>(rect.top);
	const CGFloat bottom = static_cast<CGFloat>(rect.bottom);
	const CGFloat left = static_cast<CGFloat>(rect.left);
	const CGFloat right = static_cast<CGFloat>(rect.right);
	const CGFloat contextHeight =
		static_cast<CGFloat>(CGBitmapContextGetHeight(context));
	const CGRect dirty = CGRectMake(left, contextHeight - bottom,
		right - left, bottom - top);
	const uint32_t key = globals->allocator.ToIntPtr(&port);
	if (const char* trace = std::getenv("COCAINE_CLASSIX_TRACE_DRAWING"); trace && *trace)
		std::fprintf(stderr, "CLASSIX_INVAL_RECT_TRACE port=0x%08x caller=0x%08x rect=(%d,%d,%d,%d)\n", key, state->lr, static_cast<int>(rect.left), static_cast<int>(rect.top), static_cast<int>(rect.right), static_cast<int>(rect.bottom));
	if (!globals->grafPorts.UpdateRegion(port, dirty))
		globals->ipc().PerformAction<void>(
			InterfaceLib::IPCMessage::SetDirtyRect, key, dirty);]=]
      [=[	InterfaceLib::UGrafPort& port = globals->grafPorts.GetCurrentPort();
	const uint32_t key = globals->allocator.ToIntPtr(&port);
	if (globals->windowRegionAllocations.find(key) ==
			globals->windowRegionAllocations.end())
		throw std::invalid_argument("InvalRect requires a window port");
	const InterfaceLib::Rect& bounds =
		port.IsColor() ? port.color.portRect : port.gray.portRect;
	const ClassixInvalidRect windowBounds{bounds.left, bounds.top, bounds.right, bounds.bottom};
	const ClassixInvalidRect invalid{rect.left, rect.top, rect.right, rect.bottom};
	if (!classix_invalidate_window(globals->windowInvalidations, key,
			windowBounds, invalid))
		return;
	const ClassixInvalidRect pending = globals->windowInvalidations.at(key).bounds;
	const uint32_t handleAddress =
		globals->allocator.ToPointer<Common::UInt32>(
			key + kWindowUpdateRegionHandleOffset)->Get();
	const uint32_t regionAddress =
		globals->allocator.ToPointer<Common::UInt32>(handleAddress)->Get();
	MacRegion& region = *globals->allocator.ToPointer<MacRegion>(regionAddress);
	region.rgnSize = sizeof(MacRegion);
	region.rgnBBox.left = pending.left;
	region.rgnBBox.top = pending.top;
	region.rgnBBox.right = pending.right;
	region.rgnBBox.bottom = pending.bottom;
	if (const char* trace = std::getenv("COCAINE_CLASSIX_TRACE_DRAWING"); trace && *trace)
		std::fprintf(stderr, "CLASSIX_INVAL_RECT_TRACE port=0x%08x caller=0x%08x rect=(%d,%d,%d,%d)\n", key, state->lr, static_cast<int>(rect.left), static_cast<int>(rect.top), static_cast<int>(rect.right), static_cast<int>(rect.bottom));
	globals->ipc().PerformAction<void>(InterfaceLib::IPCMessage::InvalidateWindow, key);]=]
      classix_mac_windows_text "${classix_mac_windows_text}")
    if(NOT classix_mac_windows_text MATCHES "IPCMessage::InvalidateWindow")
      message(FATAL_ERROR "Could not connect Classix window invalidation")
    endif()
  endif()
  classix_replace(
    "using namespace InterfaceLib::Resources;"
    [=[using namespace InterfaceLib::Resources;

namespace {
	constexpr size_t kWindowUpdateRegionHandleOffset =
		offsetof(ClassixWindowRecord, updateRgn);

	InterfaceLib::UGrafPort* ClassixAllocateWindowPort(
			InterfaceLib::Globals* globals, const InterfaceLib::Rect& rect,
			const InterfaceLib::Palette* palette, const std::string& title)
	{
		auto* port = classix_allocate_window_record(globals->allocator, rect, title);
		InterfaceLib::Rect localBounds{};
		localBounds.right = rect.right.Get() - rect.left.Get();
		localBounds.bottom = rect.bottom.Get() - rect.top.Get();
		globals->grafPorts.InitializeColorGrafPort(*port, localBounds, palette);
		const uint32_t portAddress = globals->allocator.ToIntPtr(port);

		auto& regionAllocations = globals->windowRegionAllocations[portAddress];
		const auto allocateRegion = [&](const char* name) {
			MacRegion* region = globals->allocator.Allocate<MacRegion>(name);
			region->rgnSize = sizeof(MacRegion);
			region->rgnBBox = localBounds;
			Common::UInt32* handle =
				globals->allocator.Allocate<Common::UInt32>(
					std::string(name) + " handle");
			handle->Set(globals->allocator.ToIntPtr(region));
			regionAllocations.push_back(globals->allocator.ToIntPtr(region));
			regionAllocations.push_back(globals->allocator.ToIntPtr(handle));
			return globals->allocator.ToIntPtr(handle);
		};
		port->color.visRgn.Set(allocateRegion("Window visible region"));
		const uint32_t clipRegionHandle = allocateRegion("Window clip region");
		MacRegion* clipRegion = globals->allocator.ToPointer<MacRegion>(
			globals->allocator.ToPointer<Common::UInt32>(clipRegionHandle)->Get());
		clipRegion->rgnBBox.left = INT16_MIN;
		clipRegion->rgnBBox.top = INT16_MIN;
		clipRegion->rgnBBox.right = INT16_MAX;
		clipRegion->rgnBBox.bottom = INT16_MAX;
		port->color.clipRgn.Set(clipRegionHandle);
		const uint32_t updateRegionHandle =
			allocateRegion("Window update region");
		MacRegion* updateRegion = globals->allocator.ToPointer<MacRegion>(
			globals->allocator.ToPointer<Common::UInt32>(
				updateRegionHandle)->Get());
		updateRegion->rgnBBox.top = 0;
		updateRegion->rgnBBox.left = 0;
		updateRegion->rgnBBox.bottom = 0;
		updateRegion->rgnBBox.right = 0;
		globals->allocator.ToPointer<Common::UInt32>(
			portAddress + kWindowUpdateRegionHandleOffset)->Set(
				updateRegionHandle);

		return port;
	}

	void ClassixSetWindowHilited(InterfaceLib::Globals* globals,
			uint32_t windowAddress, bool hilited)
	{
		uint8_t* windowRecord =
			globals->allocator.ToPointer<uint8_t>(windowAddress);
		const size_t hilitedFlagOffset = offsetof(ClassixWindowRecord, hilited);
		windowRecord[hilitedFlagOffset] = hilited ? 1 : 0;
	}

	void ClassixSetWindowVisible(InterfaceLib::Globals* globals,
			uint32_t windowAddress, bool visible)
	{
		uint8_t* windowRecord =
			globals->allocator.ToPointer<uint8_t>(windowAddress);
		const size_t visibleFlagOffset = offsetof(ClassixWindowRecord, visible);
		windowRecord[visibleFlagOffset] = visible ? 1 : 0;
	}

	void ClassixSetWindowUpdateRegion(InterfaceLib::Globals* globals,
			uint32_t windowAddress, bool updating)
	{
		Common::UInt32* windowUpdateRegion =
			globals->allocator.ToPointer<Common::UInt32>(
				windowAddress + kWindowUpdateRegionHandleOffset);
		if (windowUpdateRegion->Get() == 0)
		{
			MacRegion* region =
				globals->allocator.Allocate<MacRegion>("Window update region");
			region->rgnSize = sizeof(MacRegion);
			region->rgnBBox.top = 0;
			region->rgnBBox.left = 0;
			region->rgnBBox.bottom = 0;
			region->rgnBBox.right = 0;
			Common::UInt32* handle =
				globals->allocator.Allocate<Common::UInt32>(
					"Window update region handle");
			handle->Set(globals->allocator.ToIntPtr(region));
			windowUpdateRegion->Set(globals->allocator.ToIntPtr(handle));
			auto& allocations =
				globals->windowRegionAllocations[windowAddress];
			allocations.push_back(globals->allocator.ToIntPtr(region));
			allocations.push_back(globals->allocator.ToIntPtr(handle));
		}

		Common::UInt32* handle =
			globals->allocator.ToPointer<Common::UInt32>(
				windowUpdateRegion->Get());
		MacRegion* region =
			globals->allocator.ToPointer<MacRegion>(handle->Get());
		region->rgnSize = sizeof(MacRegion);
		if (updating)
		{
			UGrafPort& port =
				*globals->allocator.ToPointer<UGrafPort>(windowAddress);
			region->rgnBBox = port.IsColor() ?
				port.color.portRect : port.gray.portRect;
		}
		else
		{
			region->rgnBBox.top = 0;
			region->rgnBBox.left = 0;
			region->rgnBBox.bottom = 0;
			region->rgnBBox.right = 0;
		}
	}
}]=]
    classix_mac_windows_text "${classix_mac_windows_text}")
  classix_replace(
    [=[	constexpr size_t kClassicWindowRecordTailSize = 256;
	constexpr size_t kWindowStateDataHandleOffset = 130;
	constexpr size_t kWindowUpdateRegionHandleOffset = 122;]=]
    [=[	constexpr size_t kWindowUpdateRegionHandleOffset =
		offsetof(ClassixWindowRecord, updateRgn);]=]
    classix_mac_windows_text "${classix_mac_windows_text}")
  classix_replace(
    [=[		static_assert(sizeof(InterfaceLib::UGrafPort) <=
				kWindowStateDataHandleOffset);
		const size_t stateHandleOffset =
			(sizeof(InterfaceLib::UGrafPort) + kClassicWindowRecordTailSize + 3) &
				~size_t{3};
		const size_t stateDataOffset =
			stateHandleOffset + sizeof(Common::UInt32);
		const size_t allocationSize =
			stateDataOffset + 2 * sizeof(InterfaceLib::Rect);
		uint8_t* storage = globals->allocator.Allocate(
			"Window: \"" + title + "\"", allocationSize);
		std::memset(storage + sizeof(InterfaceLib::UGrafPort), 0,
				allocationSize - sizeof(InterfaceLib::UGrafPort));
		auto* port = new (storage) InterfaceLib::UGrafPort();]=]
    [=[		auto* port = classix_allocate_window_record(globals->allocator, rect, title);]=]
    classix_mac_windows_text "${classix_mac_windows_text}")
  classix_replace(
    [=[		auto* stateHandle =
			reinterpret_cast<Common::UInt32*>(storage + stateHandleOffset);
		auto* stateData =
			reinterpret_cast<InterfaceLib::Rect*>(storage + stateDataOffset);
		stateData[0] = rect;
		stateData[1] = rect;
		stateHandle->Set(globals->allocator.ToIntPtr(stateData));
		globals->allocator.ToPointer<Common::UInt32>(
				portAddress + kWindowStateDataHandleOffset)->Set(
						globals->allocator.ToIntPtr(stateHandle));
]=]
    "" classix_mac_windows_text "${classix_mac_windows_text}")
  if(classix_mac_windows_text MATCHES "kClassicWindowRecordTailSize|kWindowStateDataHandleOffset" OR
     NOT classix_mac_windows_text MATCHES "classix_allocate_window_record\\(")
    message(FATAL_ERROR "Could not replace the oversized Classix window-record tail")
  endif()
  if(NOT classix_mac_windows_text MATCHES "windowInvalidations.erase\\(windowAddress\\)" AND
     NOT classix_mac_windows_text MATCHES "classix_window_update_bounds\\(")
    classix_replace(
      [=[		if (updating)
		{
			UGrafPort& port =
				*globals->allocator.ToPointer<UGrafPort>(windowAddress);
			region->rgnBBox = port.IsColor() ?
				port.color.portRect : port.gray.portRect;
		}
		else
		{
			region->rgnBBox.top = 0;
			region->rgnBBox.left = 0;
			region->rgnBBox.bottom = 0;
			region->rgnBBox.right = 0;
		}]=]
      [=[		if (updating)
		{
			globals->windowInvalidations.erase(windowAddress);
			UGrafPort& port =
				*globals->allocator.ToPointer<UGrafPort>(windowAddress);
			region->rgnBBox = port.IsColor() ?
				port.color.portRect : port.gray.portRect;
		}
		else
		{
			const auto pending = globals->windowInvalidations.find(windowAddress);
			if (pending != globals->windowInvalidations.end()) {
				region->rgnBBox.left = pending->second.bounds.left;
				region->rgnBBox.top = pending->second.bounds.top;
				region->rgnBBox.right = pending->second.bounds.right;
				region->rgnBBox.bottom = pending->second.bounds.bottom;
			} else {
				region->rgnBBox.top = 0;
				region->rgnBBox.left = 0;
				region->rgnBBox.bottom = 0;
				region->rgnBBox.right = 0;
			}
		}]=]
      classix_mac_windows_text "${classix_mac_windows_text}")
    if(NOT classix_mac_windows_text MATCHES "windowInvalidations.erase\\(windowAddress\\)")
      message(FATAL_ERROR "Could not preserve Classix window invalidations during updates")
    endif()
  endif()
  foreach(classix_rect_edge IN ITEMS left top right bottom)
    classix_replace( "pending->second.${classix_rect_edge}"
      "pending->second.bounds.${classix_rect_edge}"
      classix_mac_windows_text "${classix_mac_windows_text}")
  endforeach()
  classix_replace(
    [=[		if (updating)
		{
			globals->windowInvalidations.erase(windowAddress);
			UGrafPort& port =
				*globals->allocator.ToPointer<UGrafPort>(windowAddress);
			region->rgnBBox = port.IsColor() ?
				port.color.portRect : port.gray.portRect;
		}
		else
		{
			const auto pending = globals->windowInvalidations.find(windowAddress);
			if (pending != globals->windowInvalidations.end()) {
				region->rgnBBox.left = pending->second.bounds.left;
				region->rgnBBox.top = pending->second.bounds.top;
				region->rgnBBox.right = pending->second.bounds.right;
				region->rgnBBox.bottom = pending->second.bounds.bottom;
			} else {
				region->rgnBBox.top = 0;
				region->rgnBBox.left = 0;
				region->rgnBBox.bottom = 0;
				region->rgnBBox.right = 0;
			}
		}]=]
    [=[		const ClassixInvalidRect bounds = classix_window_update_bounds(
			globals->windowInvalidations, windowAddress, updating);
		region->rgnBBox.left = bounds.left;
		region->rgnBBox.top = bounds.top;
		region->rgnBBox.right = bounds.right;
		region->rgnBBox.bottom = bounds.bottom;]=]
    classix_mac_windows_text "${classix_mac_windows_text}")
  if(NOT classix_mac_windows_text MATCHES "classix_window_update_bounds\\(")
    message(FATAL_ERROR "Could not correct Classix window update-region lifecycle")
  endif()
  classix_replace(
    "void InterfaceLib_CalcVis(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_CalcVis(InterfaceLib::Globals* globals, MachineState* state)
{
	if (!state->r3) return;
	UGrafPort port;
	if (!globals->allocator.ReadGuestMemory(state->r3, &port, sizeof(port)))
		throw std::invalid_argument("CalcVis received an invalid window port");
	if (!port.IsColor())
		throw std::invalid_argument("CalcVis requires a color window port");
	const uint32_t visibleRegionHandle = port.color.visRgn.Get();
	Common::UInt32 visibleRegionData;
	if (!globals->allocator.ReadGuestMemory(visibleRegionHandle, &visibleRegionData, sizeof(visibleRegionData)))
		throw std::invalid_argument("CalcVis found an invalid visible-region handle");
	MacRegion visibleRegion{};
	visibleRegion.rgnSize = sizeof(MacRegion);
	visibleRegion.rgnBBox = port.color.portRect;
	if (!globals->allocator.WriteGuestMemory(visibleRegionData.Get(), &visibleRegion, sizeof(visibleRegion)))
		throw std::invalid_argument("CalcVis found an invalid visible region");
}]=]
    classix_mac_windows_text "${classix_mac_windows_text}")
  classix_replace(
    "void InterfaceLib_CalcVisBehind(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_CalcVisBehind(InterfaceLib::Globals* globals, MachineState* state)
{
	classix_calc_vis_behind(globals, state);
}]=]
    classix_mac_windows_text "${classix_mac_windows_text}")
  classix_replace(
    "void InterfaceLib_CalcVisBehind(InterfaceLib::Globals*, MachineState* state)\n{\n\tif (state->r3 == 0)\n\t\treturn;\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    "void InterfaceLib_CalcVisBehind(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tclassix_calc_vis_behind(globals, state);\n}"
    classix_mac_windows_text "${classix_mac_windows_text}")
  classix_replace(
    "void InterfaceLib_PaintBehind(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    "void InterfaceLib_PaintBehind(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tclassix_paint_behind(globals, state);\n}"
    classix_mac_windows_text "${classix_mac_windows_text}")
  if(NOT classix_mac_windows_text MATCHES "classix_calc_vis_behind\\(globals, state\\)" OR
     NOT classix_mac_windows_text MATCHES "classix_paint_behind\\(globals, state\\)")
    message(FATAL_ERROR "Could not patch Classix window visibility and painting")
  endif()
  classix_replace(
    "void InterfaceLib_HiliteWindow(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_HiliteWindow(InterfaceLib::Globals* globals, MachineState* state)
{
    	ClassixSetWindowHilited(globals, state->r3, state->r4 != 0);
}]=]
    classix_mac_windows_text "${classix_mac_windows_text}")
  classix_replace(
    "port = &globals->grafPorts.AllocateColorGrafPort(rect, palette, title);\n\t\tportAddress = globals->allocator.ToIntPtr(port);"
    [=[port = ClassixAllocateWindowPort(globals, rect, palette, title);
		portAddress = globals->allocator.ToIntPtr(port);]=]
    classix_mac_windows_text "${classix_mac_windows_text}")
  classix_replace(
    "port = &globals->grafPorts.AllocateColorGrafPort(rect, nullptr, cppTitle);\n\t\tportAddress = globals->allocator.ToIntPtr(port);"
    [=[port = ClassixAllocateWindowPort(globals, rect, nullptr, cppTitle);
		portAddress = globals->allocator.ToIntPtr(port);]=]
    classix_mac_windows_text "${classix_mac_windows_text}")
  file(WRITE ${classix_mac_windows_cpp} "${classix_mac_windows_text}")
  set(classix_files_cpp "${classix_compat_dir}/InterfaceLib/Files.cpp")
  file(READ "${classix_SOURCE_DIR}/InterfaceLib/Files.cpp" classix_files_text)
  classix_replace(
    "#include \"Prototypes.h\""
    "#include \"Prototypes.h\"\n#include \"InterfaceLib.h\"\n#include \"kernel/classix_resource_fork.h\"\n#include \"kernel/classix_file_manager.h\"\n#include <cerrno>\n#include <cstdio>\n#include <cstdlib>\n#include <cstring>\n#include <fcntl.h>\n#include <limits>\n#include <limits.h>\n#include <string>\n#include <sys/stat.h>\n#include <sys/xattr.h>\n#include <unistd.h>"
    classix_files_text "${classix_files_text}")
  classix_replace(
    "#include <unistd.h>"
    [=[#include <unistd.h>

namespace {
	int16_t ClassixFileManagerError(int error)
	{
		switch (error) {
			case EEXIST: return -48;
			case ENOENT: return -43;
			case EACCES:
			case EPERM:
			case ELOOP: return -54;
			case ENOSPC: return -34;
			case EROFS: return -44;
			case EMFILE:
			case ENFILE: return -42;
			case ENOTDIR: return -120;
			case EINVAL: return -50;
			default: return -36;
		}
	}

	void ClassixSetOSErr(MachineState* state, int16_t error)
	{
		state->r3 = static_cast<uint32_t>(static_cast<int32_t>(error));
	}

	int ClassixOpenGuestRoot()
	{
		const char* sysroot = std::getenv("COCAINE_SYSROOT");
		if (sysroot == nullptr || sysroot[0] != '/') {
			errno = EINVAL;
			return -1;
		}

		const int sysrootFd =
			::open(sysroot, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
		if (sysrootFd < 0)
			return -1;
		if (::mkdirat(sysrootFd, ".cocaine", 0700) < 0 && errno != EEXIST) {
			const int error = errno;
			::close(sysrootFd);
			errno = error;
			return -1;
		}

		const int cocaineFd = ::openat(sysrootFd, ".cocaine",
			O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
		if (cocaineFd < 0) {
			const int error = errno;
			::close(sysrootFd);
			errno = error;
			return -1;
		}
		const int rootFd = ::openat(cocaineFd, "classix",
			O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
		if (rootFd >= 0) {
			::close(cocaineFd);
			::close(sysrootFd);
			return rootFd;
		}
		if (errno != ENOENT) {
			const int error = errno;
			::close(cocaineFd);
			::close(sysrootFd);
			errno = error;
			return -1;
		}
		if (::mkdirat(cocaineFd, "classix", 0700) < 0 && errno != EEXIST) {
			const int error = errno;
			::close(cocaineFd);
			::close(sysrootFd);
			errno = error;
			return -1;
		}
		const int createdRootFd = ::openat(cocaineFd, "classix",
			O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
		const int error = errno;
		::close(cocaineFd);
		::close(sysrootFd);
		if (createdRootFd < 0)
			errno = error;
		return createdRootFd;
	}

	bool ClassixReadFileName(InterfaceLib::Globals* globals,
		uint32_t address, std::string& name, int16_t& error)
	{
		uint8_t length = 0;
		if (!globals->allocator.ReadGuestMemory(address, &length, 1)) {
			error = -50;
			return false;
		}
		if (length == 0 || length > 31 ||
				static_cast<uint64_t>(address) + length + 1 >
					static_cast<uint64_t>(
							std::numeric_limits<uint32_t>::max()) + 1) {
			error = -37;
			return false;
		}
		std::array<char, 31> bytes = {};
		if (!globals->allocator.ReadGuestMemory(address + 1, bytes.data(), length)) {
			error = -50;
			return false;
		}
		name.assign(bytes.data(), length);
		for (unsigned char character : name) {
			if (character == 0 || character == '/' || character == ':') {
				error = -37;
				return false;
			}
		}
		if (name == "." || name == "..") {
			error = -37;
			return false;
		}
		return true;
	}
	int16_t ClassixReadFSSpec(InterfaceLib::Globals* globals,
		uint32_t address, std::string& name, uint32_t& directory)
	{
		uint8_t spec[6];
		if (!globals->allocator.ReadGuestMemory(address, spec, sizeof(spec)) ||
				address > std::numeric_limits<uint32_t>::max() - sizeof(spec))
			return -50;
		const int16_t volume = static_cast<int16_t>(
			(static_cast<uint16_t>(spec[0]) << 8) | spec[1]);
		directory =
			(static_cast<uint32_t>(spec[2]) << 24) |
			(static_cast<uint32_t>(spec[3]) << 16) |
			(static_cast<uint32_t>(spec[4]) << 8) | spec[5];
		if (volume != 0 && volume != -100)
			return -35;
		int16_t error = 0;
		if (!ClassixReadFileName(globals, address + sizeof(spec), name, error))
			return error;
		name = classix_mac_filename(name);
		return classix_filename_error(globals, directory, name);
	}
	std::array<uint8_t, 414> ClassixEmptyResourceFork()
	{
	std::array<uint8_t, 414> fork = {};
	auto store16 = [&fork](size_t offset, uint16_t value) {
		fork[offset] = static_cast<uint8_t>(value >> 8);
		fork[offset + 1] = static_cast<uint8_t>(value);
	};
	auto store32 = [&fork](size_t offset, uint32_t value) {
		fork[offset] = static_cast<uint8_t>(value >> 24);
		fork[offset + 1] = static_cast<uint8_t>(value >> 16);
		fork[offset + 2] = static_cast<uint8_t>(value >> 8);
		fork[offset + 3] = static_cast<uint8_t>(value);
	};
	constexpr size_t kMapOffset = 384;
	store32(0, kMapOffset);
	store32(4, kMapOffset);
	store32(8, 0);
	store32(12, 30);
	for (size_t index = 0; index < 16; ++index)
		fork[kMapOffset + index] = fork[index];
	store32(kMapOffset + 16, 0);
	store16(kMapOffset + 20, 0);
	store16(kMapOffset + 22, 0);
	store16(kMapOffset + 24, 28);
	store16(kMapOffset + 26, 30);
	store16(kMapOffset + 28, 0xffff);
	return fork;
	}
}

int16_t ClassixHCreateResourceFork(InterfaceLib::Globals* globals,
		MachineState* state)
{
	auto spec = globals->allocator.AllocateAuto("HCreateResFile specification", 70);
	MachineState make = *state;
	make.r6 = globals->allocator.ToIntPtr(spec.ToPointer<void>());
	classix_make_fsspec(globals, &make, ClassixOpenGuestRoot);
	const int16_t makeError = static_cast<int16_t>(make.r3);
	if (makeError && makeError != -43) return makeError;
	std::string name;
	uint32_t directory;
	const int16_t specError = ClassixReadFSSpec(globals, make.r6, name, directory);
	if (specError) return specError;
	const int16_t nameError =
		classix_writable_filename_error(globals, directory, name, ClassixOpenGuestRoot);
	if (nameError) return nameError;

	const int rootFd = classix_open_writable_directory(globals, directory, ClassixOpenGuestRoot);
	if (rootFd < 0)
		return ClassixFileManagerError(errno);
	int fileFd = ::openat(rootFd, name.c_str(),
		O_RDWR | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
	if (fileFd < 0 && errno == EEXIST)
		fileFd = classix_open_item(globals, directory, rootFd, name,
			O_RDWR, ClassixOpenGuestRoot, true);
	if (fileFd < 0) {
		const int error = errno;
		::close(rootFd);
		return ClassixFileManagerError(error);
	}
	struct stat status {};
	if (::fstat(fileFd, &status) < 0) {
		const int error = errno;
		::close(fileFd);
		::close(rootFd);
		return ClassixFileManagerError(error);
	}
	if (!S_ISREG(status.st_mode) || status.st_nlink != 1) {
		::close(fileFd);
		::close(rootFd);
		return -54;
	}

	const auto fork = ClassixEmptyResourceFork();

	if (::fsetxattr(fileFd, "com.apple.ResourceFork", fork.data(),
			fork.size(), 0, XATTR_CREATE) < 0) {
		if (errno != EEXIST) {
			const int error = errno;
			::close(fileFd);
			::close(rootFd);
			return ClassixFileManagerError(error);
		}
		std::array<uint8_t, 286> existing = {};
		const ssize_t existingSize = ::fgetxattr(fileFd,
			"com.apple.ResourceFork", nullptr, 0, 0, 0);
		if (existingSize < 0) {
			const int error = errno;
			::close(fileFd);
			::close(rootFd);
			return ClassixFileManagerError(error);
		}
		if (existingSize != static_cast<ssize_t>(existing.size())) {
			::close(fileFd);
			::close(rootFd);
			return 0;
		}
		const ssize_t readSize = ::fgetxattr(fileFd, "com.apple.ResourceFork", existing.data(),
				existing.size(), 0, 0);
		if (readSize != existingSize) {
			const int error = errno;
			::close(fileFd);
			::close(rootFd);
			return readSize < 0 ? ClassixFileManagerError(error) : -36;
		}
		std::array<uint8_t, 286> previousFork = {};
		auto storePrevious16 = [&previousFork](size_t offset, uint16_t value) {
			previousFork[offset] = static_cast<uint8_t>(value >> 8);
			previousFork[offset + 1] = static_cast<uint8_t>(value);
		};
		auto storePrevious32 = [&previousFork](size_t offset, uint32_t value) {
			previousFork[offset] = static_cast<uint8_t>(value >> 24);
			previousFork[offset + 1] = static_cast<uint8_t>(value >> 16);
			previousFork[offset + 2] = static_cast<uint8_t>(value >> 8);
			previousFork[offset + 3] = static_cast<uint8_t>(value);
		};
		constexpr size_t kPreviousMapOffset = 256;
		storePrevious32(0, kPreviousMapOffset);
		storePrevious32(4, kPreviousMapOffset);
		storePrevious32(12, 30);
		for (size_t index = 0; index < 16; ++index)
			previousFork[kPreviousMapOffset + index] = previousFork[index];
		storePrevious32(kPreviousMapOffset + 16, 0);
		storePrevious16(kPreviousMapOffset + 20, 0);
		storePrevious16(kPreviousMapOffset + 22, 0);
		storePrevious16(kPreviousMapOffset + 24, 28);
		storePrevious16(kPreviousMapOffset + 26, 30);
		storePrevious16(kPreviousMapOffset + 28, 0xffff);
		if (existingSize == static_cast<ssize_t>(existing.size()) &&
				existing == previousFork) {
			if (::fsetxattr(fileFd, "com.apple.ResourceFork", fork.data(),
					fork.size(), 0, 0) < 0) {
				const int error = errno;
				::close(fileFd);
				::close(rootFd);
				return ClassixFileManagerError(error);
			}
		} else {
			::close(fileFd);
			::close(rootFd);
			return 0;
		}
	}
	if (::fsync(fileFd) < 0) {
		const int error = errno;
		::close(fileFd);
		::close(rootFd);
		return ClassixFileManagerError(error);
	}
	::close(fileFd);
	::close(rootFd);
	return 0;
}

int16_t ClassixFSpCreateResourceFork(InterfaceLib::Globals* globals,
		MachineState* state)
{
	std::string name;
	uint32_t directory;
	const int16_t specError = ClassixReadFSSpec(globals, state->r3, name, directory);
	if (specError) return specError;
	const int16_t script = static_cast<int16_t>(state->r6);
	if (script < -1 || script > 127)
		return -50;

	const int rootFd = classix_open_writable_directory(globals, directory, ClassixOpenGuestRoot);
	if (rootFd < 0)
		return ClassixFileManagerError(errno);
	bool created = false;
	int fileFd = ::openat(rootFd, name.c_str(),
		O_RDWR | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
	if (fileFd >= 0)
		created = true;
	else if (errno == EEXIST)
		fileFd = classix_open_item(globals, directory, rootFd, name,
			O_RDWR, ClassixOpenGuestRoot, true);
	if (fileFd < 0) {
		const int error = errno;
		::close(rootFd);
		return ClassixFileManagerError(error);
	}

	int16_t result = 0;
	bool forkCreated = false;
	bool finderChanged = false;
	bool hadFinderInfo = false;
	uint8_t originalFinderInfo[32] = {};
	struct stat status {};
	if (::fstat(fileFd, &status) < 0)
		result = ClassixFileManagerError(errno);
	else if (!S_ISREG(status.st_mode))
		result = -50;
	else {
		const ssize_t size = ::fgetxattr(fileFd, "com.apple.ResourceFork",
			nullptr, 0, 0, 0);
		if (size < 0 && errno != ENOATTR)
			result = ClassixFileManagerError(errno);
		else if (size <= 0) {
			uint8_t finderInfo[32] = {};
			const ssize_t infoSize = ::fgetxattr(fileFd, "com.apple.FinderInfo",
				finderInfo, sizeof(finderInfo), 0, 0);
			if (infoSize < 0 && errno != ENOATTR)
				result = ClassixFileManagerError(errno);
			else if (infoSize >= 0 && infoSize != sizeof(finderInfo))
				result = -36;
			else {
				hadFinderInfo = infoSize >= 0;
				std::memcpy(originalFinderInfo, finderInfo, sizeof(finderInfo));
				for (size_t i = 0; i < 4; ++i) {
					finderInfo[i] = static_cast<uint8_t>(state->r5 >> ((3 - i) * 8));
					finderInfo[i + 4] = static_cast<uint8_t>(state->r4 >> ((3 - i) * 8));
				}
				finderInfo[24] = static_cast<uint8_t>(0x80 | (script < 0 ? 0 : script));
				const auto fork = ClassixEmptyResourceFork();
				if (::fsetxattr(fileFd, "com.apple.ResourceFork", fork.data(),
						fork.size(), 0, XATTR_CREATE) < 0)
					result = ClassixFileManagerError(errno);
				else {
					forkCreated = true;
					if (::fsetxattr(fileFd, "com.apple.FinderInfo", finderInfo,
							sizeof(finderInfo), 0, 0) < 0)
						result = ClassixFileManagerError(errno);
					else {
						finderChanged = true;
						if (::fsync(fileFd) < 0)
							result = ClassixFileManagerError(errno);
					}
				}
			}
		}
	}
	if (result && finderChanged && !created) {
		const int restored = hadFinderInfo
			? ::fsetxattr(fileFd, "com.apple.FinderInfo", originalFinderInfo,
				sizeof(originalFinderInfo), 0, 0)
			: ::fremovexattr(fileFd, "com.apple.FinderInfo", 0);
		if (restored < 0)
			std::fprintf(stderr, "Classix: could not restore Finder metadata: %s\n",
				std::strerror(errno));
	}
	if (result && forkCreated && !created &&
			::fremovexattr(fileFd, "com.apple.ResourceFork", 0) < 0)
		std::fprintf(stderr, "Classix: could not roll back resource fork: %s\n",
			std::strerror(errno));
	if (result && created) {
		struct stat current {};
		if (::fstat(fileFd, &status) < 0 ||
				::fstatat(rootFd, name.c_str(), &current, AT_SYMLINK_NOFOLLOW) < 0 ||
				status.st_dev != current.st_dev || status.st_ino != current.st_ino) {
			std::fprintf(stderr, "Classix: failed resource file changed before cleanup\n");
		} else if (::unlinkat(rootFd, name.c_str(), 0) < 0) {
			std::fprintf(stderr, "Classix: could not remove failed resource file: %s\n",
				std::strerror(errno));
		}
	}
	::close(fileFd);
	::close(rootFd);
	return result;
}

int16_t ClassixFSpOpenResourceFork(InterfaceLib::Globals* globals,
		MachineState* state, int16_t& error)
{
	std::string name;
	uint32_t directory;
	error = ClassixReadFSSpec(globals, state->r3, name, directory);
	if (error) return -1;
	const int8_t permission = static_cast<int8_t>(state->r4);
	if (permission < 0 || permission > 4) {
		error = -50;
		return -1;
	}
	bool writable = permission != 1;
	int rootFd = writable
		? classix_open_writable_directory(globals, directory, ClassixOpenGuestRoot)
		: classix_open_directory(globals, directory, ClassixOpenGuestRoot);
	if (rootFd < 0 && permission == 0) {
		writable = false;
		rootFd = classix_open_directory(globals, directory, ClassixOpenGuestRoot);
	}
	if (rootFd < 0) {
		error = ClassixFileManagerError(errno);
		return -1;
	}
	int fileFd = classix_open_item(globals, directory, rootFd, name,
		writable ? O_RDWR : O_RDONLY, ClassixOpenGuestRoot, writable);
	if (fileFd < 0 && permission == 0 &&
			(errno == EACCES || errno == EPERM || errno == EROFS)) {
		writable = false;
		fileFd = classix_open_item(globals, directory, rootFd, name,
			O_RDONLY, ClassixOpenGuestRoot, false);
	}
	if (fileFd < 0) {
		error = ClassixFileManagerError(errno);
		::close(rootFd);
		return -1;
	}
	struct stat status {};
	if (::fstat(fileFd, &status) < 0)
		error = ClassixFileManagerError(errno);
	else if (!S_ISREG(status.st_mode))
		error = -50;
	std::vector<uint8_t> fork;
	if (!error) {
		error = classix_read_resource_fork(fileFd, fork);
		if (!error && !classix_valid_resource_fork(fork))
			error = -199;
	}
	if (error) {
		::close(fileFd);
		::close(rootFd);
		return -1;
	}
	char directoryPath[PATH_MAX];
	if (::fcntl(rootFd, F_GETPATH, directoryPath) < 0) {
		error = ClassixFileManagerError(errno);
		::close(fileFd);
		::close(rootFd);
		return -1;
	}
	const std::string path = std::string(directoryPath) + "/" + name;
	int16_t reference;
	try {
		reference = globals->resources().LoadFileResources(path, &fork, fileFd);
	} catch (const std::logic_error& exception) {
		std::fprintf(stderr, "Classix: cannot load resource fork: %s\n", exception.what());
		::close(fileFd);
		::close(rootFd);
		error = -36;
		return -1;
	}
	globals->resources().UseResourceFile(reference);
	globals->resourceFileWritable[reference] = writable;
	const uint8_t* spec = globals->allocator.ToPointer<const uint8_t>(state->r3);
	classix_register_resource_fork(globals, reference, directory,
		std::string(reinterpret_cast<const char*>(spec + 7), spec[6]), fileFd, writable,
		permission == 4);
	::close(fileFd);
	::close(rootFd);
	return reference;
}

void ClassixHOpenResourceFork(InterfaceLib::Globals* globals,
		MachineState* state)
{
	const int16_t volume = static_cast<int16_t>(state->r3);
	if ((volume != 0 && volume != -100) ||
			static_cast<int32_t>(state->r4) != 2) {
		state->r3 = static_cast<uint32_t>(-1);
		return;
	}

	std::string name;
	int16_t nameError = 0;
	if (!ClassixReadFileName(globals, state->r5, name, nameError)) {
		state->r3 = static_cast<uint32_t>(-1);
		return;
	}
	const char* sysroot = std::getenv("COCAINE_SYSROOT");
	const int rootFd = ClassixOpenGuestRoot();
	if (rootFd < 0 || sysroot == nullptr) {
		if (rootFd >= 0)
			::close(rootFd);
		state->r3 = static_cast<uint32_t>(-1);
		return;
	}
	const int fileFd = ::openat(rootFd, name.c_str(),
		O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
	if (fileFd < 0) {
		::close(rootFd);
		state->r3 = static_cast<uint32_t>(-1);
		return;
	}
	struct stat fileStatus {};
	if (::fstat(fileFd, &fileStatus) < 0 || !S_ISREG(fileStatus.st_mode)) {
		::close(fileFd);
		::close(rootFd);
		state->r3 = static_cast<uint32_t>(-1);
		return;
	}

	const std::string path =
		std::string(sysroot) + "/.cocaine/classix/" + name;
	const int16_t resourceReference =
		globals->resources().LoadFileResources(path);
	classix_register_resource_fork(globals, resourceReference, 2, name, fileFd, false, false);
	::close(fileFd);
	::close(rootFd);
	state->r3 = static_cast<uint32_t>(resourceReference);
}]=]
    classix_files_text "${classix_files_text}")
  classix_replace(
    [=[void InterfaceLib_GetVol(InterfaceLib::Globals* globals, MachineState* state)
{
	throw PPCVM::NotImplementedException(__func__);
}]=]
    [=[void InterfaceLib_GetVol(InterfaceLib::Globals* globals, MachineState* state)
{
	const uint32_t volume_name_address = state->r3;
	const uint32_t volume_reference_address = state->r4;
	if (volume_name_address != 0) {
		constexpr char kVolumeName[] = "Macintosh HD";
		uint8_t* output =
			globals->allocator.ToPointer<uint8_t>(volume_name_address);
		output[0] = static_cast<uint8_t>(sizeof(kVolumeName) - 1);
		for (uint32_t index = 0; index + 1 < sizeof(kVolumeName); ++index)
			output[index + 1] = static_cast<uint8_t>(kVolumeName[index]);
	}
	if (volume_reference_address != 0)
		globals->allocator.ToPointer<Common::UInt16>(volume_reference_address)->Set(
			static_cast<uint16_t>(-100));
	state->r3 = 0;
}]=]
    classix_files_text "${classix_files_text}")
  classix_replace(
    "void InterfaceLib_FlushVol(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_FlushVol(InterfaceLib::Globals*, MachineState* state)
{
	const int16_t volumeReference = static_cast<int16_t>(state->r4);
	if (volumeReference != 0 && volumeReference != -100) {
    		ClassixSetOSErr(state, -35);
		return;
	}
    	const int rootFd = ClassixOpenGuestRoot();
    	if (rootFd < 0) {
    		ClassixSetOSErr(state, ClassixFileManagerError(errno));
    		return;
    	}
    	if (::fsync(rootFd) < 0) {
    		const int error = errno;
    		::close(rootFd);
    		ClassixSetOSErr(state, ClassixFileManagerError(error));
    		return;
    	}
    	::close(rootFd);
    	ClassixSetOSErr(state, 0);
}]=]
    classix_files_text "${classix_files_text}")
  classix_replace(
    "void InterfaceLib_HCreate(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_HCreate(InterfaceLib::Globals* globals, MachineState* state)
{
	const int16_t volumeReference = static_cast<int16_t>(state->r3);
	if (volumeReference != 0 && volumeReference != -100) {
		ClassixSetOSErr(state, -35);
		return;
	}
	if (static_cast<int32_t>(state->r4) != 2) {
		ClassixSetOSErr(state, -120);
		return;
	}

	std::string name;
	int16_t nameError = 0;
	if (!ClassixReadFileName(globals, state->r5, name, nameError)) {
		ClassixSetOSErr(state, nameError);
		return;
	}

	const int rootFd = ClassixOpenGuestRoot();
	if (rootFd < 0) {
		ClassixSetOSErr(state, ClassixFileManagerError(errno));
		return;
	}
	const int fileFd = ::openat(rootFd, name.c_str(),
		O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
	if (fileFd < 0) {
		const int error = errno;
		::close(rootFd);
		ClassixSetOSErr(state, ClassixFileManagerError(error));
		return;
	}

	uint8_t finderInfo[32] = {};
	for (size_t index = 0; index < 4; ++index) {
		finderInfo[index] =
			static_cast<uint8_t>(state->r7 >> ((3 - index) * 8));
		finderInfo[index + 4] =
			static_cast<uint8_t>(state->r6 >> ((3 - index) * 8));
	}
	if (::fsetxattr(fileFd, "com.apple.FinderInfo", finderInfo,
			sizeof(finderInfo), 0, 0) < 0) {
		const int error = errno;
		::close(fileFd);
		::unlinkat(rootFd, name.c_str(), 0);
		::close(rootFd);
		ClassixSetOSErr(state, ClassixFileManagerError(error));
		return;
	}
	if (::close(fileFd) < 0) {
		const int error = errno;
		::unlinkat(rootFd, name.c_str(), 0);
		::close(rootFd);
		ClassixSetOSErr(state, ClassixFileManagerError(error));
		return;
	}
	::close(rootFd);
	ClassixSetOSErr(state, 0);
}]=]
    classix_files_text "${classix_files_text}")
  classix_replace(
    "void InterfaceLib_PBGetFCBInfoSync(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_PBGetFCBInfoSync(InterfaceLib::Globals* globals, MachineState* state)
{
	classix_get_fcb_info(globals, state);
}]=]
    classix_files_text "${classix_files_text}")
  if(NOT classix_files_text MATCHES "classix_get_fcb_info\\(globals, state\\)")
    message(FATAL_ERROR "Could not patch Classix PBGetFCBInfoSync")
  endif()
  classix_replace(
    "void InterfaceLib_PBGetCatInfoSync(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_PBGetCatInfoSync(InterfaceLib::Globals* globals, MachineState* state)
{
	classix_get_cat_info(globals, state, ClassixOpenGuestRoot);
}]=]
    classix_files_text "${classix_files_text}")
  if(NOT classix_files_text MATCHES "classix_get_cat_info\\(globals, state, ClassixOpenGuestRoot\\)")
    message(FATAL_ERROR "Could not patch Classix PBGetCatInfoSync")
  endif()
  classix_replace(
    "void InterfaceLib_FSpGetFInfo(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_FSpGetFInfo(InterfaceLib::Globals* globals, MachineState* state)
{
	classix_get_finfo(globals, state, ClassixOpenGuestRoot);
}]=]
    classix_files_text "${classix_files_text}")
  if(NOT classix_files_text MATCHES "classix_get_finfo\\(globals, state, ClassixOpenGuestRoot\\)")
    message(FATAL_ERROR "Could not patch Classix FSpGetFInfo")
  endif()
  classix_replace(
    "void InterfaceLib_FSpSetFInfo(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_FSpSetFInfo(InterfaceLib::Globals* globals, MachineState* state)
{
	classix_set_finfo(globals, state, ClassixOpenGuestRoot);
}]=]
    classix_files_text "${classix_files_text}")
  if(NOT classix_files_text MATCHES "classix_set_finfo\\(globals, state, ClassixOpenGuestRoot\\)")
    message(FATAL_ERROR "Could not patch Classix FSpSetFInfo")
  endif()
  classix_replace(
    "void InterfaceLib_FSMakeFSSpec(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_FSMakeFSSpec(InterfaceLib::Globals* globals, MachineState* state)
{
	classix_make_fsspec(globals, state, ClassixOpenGuestRoot);
}]=]
    classix_files_text "${classix_files_text}")
  if(NOT classix_files_text MATCHES "classix_make_fsspec\\(globals, state, ClassixOpenGuestRoot\\)")
    message(FATAL_ERROR "Could not patch Classix FSMakeFSSpec")
  endif()
  classix_append_once(classix_files_text "${classix_files_text}" [=[

void InterfaceLib_ResolveAliasFile(InterfaceLib::Globals* globals, MachineState* state)
{
	classix_resolve_alias_file(globals, state, ClassixOpenGuestRoot);
}

void InterfaceLib_NewAlias(InterfaceLib::Globals* globals, MachineState* state)
{
	classix_new_alias(globals, state, ClassixOpenGuestRoot, false);
}

void InterfaceLib_NewAliasMinimal(InterfaceLib::Globals* globals, MachineState* state)
{
	classix_new_alias(globals, state, ClassixOpenGuestRoot, true);
}

void InterfaceLib_ResolveAlias(InterfaceLib::Globals* globals, MachineState* state)
{
	classix_resolve_alias(globals, state, ClassixOpenGuestRoot);
}
]=])
  file(WRITE ${classix_files_cpp} "${classix_files_text}")
  classix_patch_sound_file_opens("${classix_files_cpp}")
  file(READ "${classix_files_cpp}" classix_files_text)
  classix_replace(
    "void InterfaceLib_GetEOF(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    "void InterfaceLib_GetEOF(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tclassix_get_eof(globals, state);\n}"
    classix_files_text "${classix_files_text}")
  if(NOT classix_files_text MATCHES "classix_get_eof\\(globals, state\\)")
    message(FATAL_ERROR "Could not patch Classix GetEOF")
  endif()
  file(WRITE "${classix_files_cpp}" "${classix_files_text}")
  include("${CMAKE_SOURCE_DIR}/cmake/ClassixFileIO.cmake")
  classix_patch_file_io("${classix_files_cpp}")
  set(classix_aliases_cpp "${classix_compat_dir}/InterfaceLib/Aliases.cpp")
  file(READ "${classix_aliases_cpp}" classix_aliases_text)
  classix_replace(
    "void InterfaceLib_ResolveAliasFile(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    ""
    classix_aliases_text "${classix_aliases_text}")
  foreach(classix_alias_function NewAlias NewAliasMinimal ResolveAlias)
    classix_replace(
      "void InterfaceLib_${classix_alias_function}(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
      ""
      classix_aliases_text "${classix_aliases_text}")
    if(classix_aliases_text MATCHES "void InterfaceLib_${classix_alias_function}\\(")
      message(FATAL_ERROR "Could not replace Classix ${classix_alias_function}")
    endif()
  endforeach()
  if(classix_aliases_text MATCHES "void InterfaceLib_ResolveAliasFile\\(")
    message(FATAL_ERROR "Could not replace Classix ResolveAliasFile")
  endif()
  file(WRITE "${classix_aliases_cpp}" "${classix_aliases_text}")
