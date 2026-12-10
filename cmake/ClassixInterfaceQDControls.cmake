# ClassixInterfaceQDControls patches; included in Classix execution order.
  set(classix_controls_cpp "${classix_compat_dir}/InterfaceLib/Controls.cpp")
  file(READ ${classix_controls_cpp} classix_controls_text)
  classix_replace(
    "#include \"NotImplementedException.h\""
    [=[#include "NotImplementedException.h"
#include "InterfaceLib.h"
#include "kernel/classix_control_record.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <unordered_set>

namespace
{
	std::unordered_map<uint32_t, uint32_t> controlListHeads;
	std::unordered_map<uint32_t, uint16_t> controlProcedureIDs;
}

ClassixControlRecord* classix_control_record(InterfaceLib::Globals* globals, uint32_t handle)
{
	if (!handle || !globals->allocator.IsGuestMemoryAccessible(handle, sizeof(Common::UInt32)))
		return nullptr;
	const uint32_t address = globals->allocator.ToPointer<Common::UInt32>(handle)->Get();
	if (!address || !globals->allocator.IsGuestMemoryAccessible(address, sizeof(ClassixControlRecord)))
		return nullptr;
	return globals->allocator.ToPointer<ClassixControlRecord>(address);
}]=]
    classix_controls_text "${classix_controls_text}")
  classix_replace(
    "void InterfaceLib_NewControl(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void classix_new_control(InterfaceLib::Globals* globals, MachineState* state, uint32_t reference)
{
	if (state->r4 == 0)
		throw std::invalid_argument("NewControl requires a bounds rectangle");

	auto* handle = globals->allocator.AllocateVariableSize<Common::UInt32, uint8_t>(
			"Classic ControlRecord Handle", sizeof(ClassixControlRecord));
	auto* record = reinterpret_cast<ClassixControlRecord*>(handle + 1);
	handle->Set(globals->allocator.ToIntPtr(record));
	std::memset(record, 0, sizeof(*record));
	record->owner.Set(state->r3);
	record->bounds = *globals->allocator.ToPointer<InterfaceLib::Rect>(state->r4);
	record->visible = state->r6 != 0;
	record->value = static_cast<int16_t>(state->r7);
	record->minimum = static_cast<int16_t>(state->r8);
	record->maximum = static_cast<int16_t>(state->r9);
	record->reference.Set(static_cast<int32_t>(reference));
	const uint32_t controlHandle = globals->allocator.ToIntPtr(handle);
	if (state->r3 != 0)
	{
		record->nextControl.Set(controlListHeads[state->r3]);
		controlListHeads[state->r3] = controlHandle;
		controlProcedureIDs[controlHandle] = static_cast<uint16_t>(state->r10);
	}

	if (state->r3 != 0 && record->visible != 0)
	{
		bool supported = true;
		InterfaceLib::Control::Type type;
		switch (state->r10)
		{
			case 0:
				type = InterfaceLib::Control::Button;
				break;
			case 1:
				type = InterfaceLib::Control::CheckBox;
				break;
			case 2:
				type = InterfaceLib::Control::RadioButton;
				break;
			default:
				supported = false;
				break;
		}

		if (supported)
		{
			std::string title;
			if (state->r5 != 0)
				title = InterfaceLib::PascalStringToCPPString(
						globals->allocator.ToPointer<const char>(state->r5));
			globals->ipc().PerformAction<void>(
					InterfaceLib::IPCMessage::CreateControl, state->r3, type, true,
					record->bounds, title);
		}
	}

	state->r3 = controlHandle;
}

void InterfaceLib_NewControl(InterfaceLib::Globals* globals, MachineState* state)
{
	if (state->r1 > UINT32_MAX - 56 ||
			!globals->allocator.IsGuestMemoryAccessible(state->r1 + 56, 4))
		throw std::invalid_argument("NewControl requires an accessible refCon stack argument");
	classix_new_control(globals, state,
			globals->allocator.ToPointer<Common::UInt32>(state->r1 + 56)->Get());
}]=]
    classix_controls_text "${classix_controls_text}")
  classix_replace(
    "void InterfaceLib_FindControl(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_FindControl(InterfaceLib::Globals* globals, MachineState* state)
{
	const uint32_t packedPoint = state->r3;
	const uint32_t window = state->r4;
	const uint32_t outputControl = state->r5;
	const int32_t v = static_cast<int16_t>(packedPoint >> 16);
	const int32_t h = static_cast<int16_t>(packedPoint & 0xffff);

	if (outputControl != 0)
		globals->allocator.ToPointer<Common::UInt32>(outputControl)->Set(0);
	state->r3 = 0;

	auto list = controlListHeads.find(window);
	if (list == controlListHeads.end())
		return;

	std::unordered_set<uint32_t> visited;
	for (uint32_t handle = list->second; handle != 0; )
	{
		if (!visited.insert(handle).second)
			throw std::runtime_error("FindControl encountered a cyclic control list");

		auto* control = classix_control_record(globals, handle);
		if (!control) throw std::runtime_error("FindControl encountered an invalid control handle");
		const uint32_t next = control->nextControl.Get();
		if (control->owner.Get() == window && control->visible != 0)
		{
			const int32_t top = control->bounds.top.Get();
			const int32_t left = control->bounds.left.Get();
			const int32_t bottom = control->bounds.bottom.Get();
			const int32_t right = control->bounds.right.Get();
			if (top <= v && v < bottom && left <= h && h < right)
			{
				const auto procedure = controlProcedureIDs.find(handle);
				const uint16_t procedureID = procedure == controlProcedureIDs.end()
					? 0xffff : procedure->second;
				uint32_t part = 0;
				switch (procedureID)
				{
					case 0:
						part = 10; // inButton
						break;
					case 1:
					case 2:
						part = 11; // inCheckBox / inRadioButton
						break;
					case 16:
					{
						const bool vertical = bottom - top >= right - left;
						if (vertical)
						{
							if (v < top + 16)
								part = 20; // inUpButton
							else if (v >= bottom - 16)
								part = 21; // inDownButton
						}
						else
						{
							if (h < left + 16)
								part = 20; // inUpButton
							else if (h >= right - 16)
								part = 21; // inDownButton
						}
						break;
					}
				}
				if (part != 0)
				{
					if (outputControl != 0)
						globals->allocator.ToPointer<Common::UInt32>(outputControl)->Set(handle);
					state->r3 = part;
					return;
				}
			}
		}
		handle = next;
	}
}]=]
    classix_controls_text "${classix_controls_text}")
  classix_replace(
    "void InterfaceLib_GetControlValue(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_GetControlValue(InterfaceLib::Globals* globals, MachineState* state)
{
	if (state->r3 == 0)
		throw std::invalid_argument("GetControlValue requires a control reference");

	auto* control = classix_control_record(globals, state->r3);
	if (!control) throw std::invalid_argument("GetControlValue received an invalid control handle");
	state->r3 = static_cast<uint32_t>(static_cast<int32_t>(control->value.Get()));
}]=]
    classix_controls_text "${classix_controls_text}")
  classix_replace(
    "void InterfaceLib_SetControlValue(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_SetControlValue(InterfaceLib::Globals* globals, MachineState* state)
{
	if (state->r3 == 0)
		throw std::invalid_argument("SetControlValue requires a control reference");

	auto* control = classix_control_record(globals, state->r3);
	if (!control) throw std::invalid_argument("SetControlValue received an invalid control handle");
	control->value.Set(static_cast<int16_t>(state->r4));
}]=]
    classix_controls_text "${classix_controls_text}")
  if(NOT classix_controls_text MATCHES "#include <cstdio>")
    classix_replace(
      "#include <cstring>"
      "#include <cstdio>\n#include <cstdlib>\n#include <cstring>"
      classix_controls_text "${classix_controls_text}")
  endif()
  if(NOT classix_controls_text MATCHES "CLASSIX_CONTROL_NEW_TRACE")
    classix_replace(
      "record->reference.Set(static_cast<int32_t>(reference));"
      [=[record->reference.Set(static_cast<int32_t>(reference));
	if (const char* trace = std::getenv("COCAINE_CLASSIX_TRACE_DRAWING");
			trace != nullptr && *trace != '\0' && *trace != '0') {
		static unsigned int controlTraceCount = 0;
		if (controlTraceCount++ < 64)
			std::fprintf(stderr,
				"CLASSIX_CONTROL_NEW_TRACE handle=0x%08x owner=0x%08x "
				"proc=%u visible=%u bounds=(%d,%d,%d,%d)\n",
				globals->allocator.ToIntPtr(handle), state->r3,
				static_cast<unsigned int>(state->r10),
				static_cast<unsigned int>(record->visible),
				record->bounds.top.Get(), record->bounds.left.Get(),
				record->bounds.bottom.Get(), record->bounds.right.Get());
	}]=]
      classix_controls_text "${classix_controls_text}")
    if(NOT classix_controls_text MATCHES "CLASSIX_CONTROL_NEW_TRACE")
      message(FATAL_ERROR "Could not add Classix Control Manager tracing")
    endif()
  endif()
  classix_replace(
    "void InterfaceLib_DrawControls(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_DrawControls(InterfaceLib::Globals*, MachineState*)
{
	// Standard controls are host-native views and AppKit draws them automatically.
}]=]
    classix_controls_text "${classix_controls_text}")
  classix_replace(
    "void InterfaceLib_Draw1Control(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_Draw1Control(InterfaceLib::Globals*, MachineState*)
{
	// Standard controls are host-native views and AppKit draws them automatically.
}]=]
    classix_controls_text "${classix_controls_text}")
  classix_replace(
    "void InterfaceLib_HiliteControl(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_HiliteControl(InterfaceLib::Globals* globals, MachineState* state)
{
	if (state->r3 == 0)
		throw std::invalid_argument("HiliteControl requires a control reference");

	auto* control = classix_control_record(globals, state->r3);
	if (!control) throw std::invalid_argument("HiliteControl received an invalid control handle");
	control->hilite = static_cast<int8_t>(static_cast<int16_t>(state->r4));
}]=]
    classix_controls_text "${classix_controls_text}")
  classix_prepend_once(classix_controls_text "${classix_controls_text}"
    "#include \"kernel/classix_scrollbar.h\"\n")
  classix_replace(
    [=[void InterfaceLib_DrawControls(InterfaceLib::Globals*, MachineState*)
{
	// Standard controls are host-native views and AppKit draws them automatically.
}]=]
    [=[void InterfaceLib_DrawControls(InterfaceLib::Globals* globals, MachineState* state)
{
	const auto list = controlListHeads.find(state->r3);
	if (list == controlListHeads.end()) return;
	std::unordered_set<uint32_t> visited;
	for (uint32_t handle = list->second; handle;) {
		if (!visited.insert(handle).second)
			throw std::runtime_error("DrawControls encountered a cyclic control list");
		auto* control = classix_control_record(globals, handle);
		if (!control) throw std::runtime_error("DrawControls encountered an invalid control handle");
		if (classix_control_procedure(handle) == 16)
			classix_draw_scrollbar(globals, *control);
		handle = control->nextControl.Get();
	}
}]=]
    classix_controls_text "${classix_controls_text}")
  classix_replace(
    [=[void InterfaceLib_Draw1Control(InterfaceLib::Globals*, MachineState*)
{
	// Standard controls are host-native views and AppKit draws them automatically.
}]=]
    [=[void InterfaceLib_Draw1Control(InterfaceLib::Globals* globals, MachineState* state)
{
	if (classix_control_procedure(state->r3) == 16) {
		auto* control = classix_control_record(globals, state->r3);
		if (!control) throw std::invalid_argument("Draw1Control received an invalid control handle");
		classix_draw_scrollbar(globals, *control);
	}
}]=]
    classix_controls_text "${classix_controls_text}")
  classix_replace(
    [=[					case 16:
					{
						const bool vertical = bottom - top >= right - left;
						if (vertical)
						{
							if (v < top + 16)
								part = 20; // inUpButton
							else if (v >= bottom - 16)
								part = 21; // inDownButton
						}
						else
						{
							if (h < left + 16)
								part = 20; // inUpButton
							else if (h >= right - 16)
								part = 21; // inDownButton
						}
						break;
					}]=]
    [=[					case 16:
						part = classix_scrollbar_part(*control, h, v);
						break;]=]
    classix_controls_text "${classix_controls_text}")
  classix_replace(
    "\tstate->r3 = controlHandle;\n}"
    "\tif (state->r10 == 16) classix_draw_scrollbar(globals, *record);\n\tstate->r3 = controlHandle;\n}"
    classix_controls_text "${classix_controls_text}")
  classix_replace(
    "\tcontrol->value.Set(static_cast<int16_t>(state->r4));"
    [=[	control->value.Set(static_cast<int16_t>(state->r4));
	if (classix_control_procedure(state->r3) == 16) classix_draw_scrollbar(globals, *control);]=]
    classix_controls_text "${classix_controls_text}")
  classix_replace(
    "\tcontrol->hilite = static_cast<int8_t>(static_cast<int16_t>(state->r4));"
    "\tcontrol->hilite = static_cast<int8_t>(static_cast<int16_t>(state->r4));\n\tif (classix_control_procedure(state->r3) == 16) classix_draw_scrollbar(globals, *control);"
    classix_controls_text "${classix_controls_text}")
  classix_append_once(classix_controls_text "${classix_controls_text}" [=[

uint16_t classix_control_procedure(uint32_t control)
{
	const auto found = controlProcedureIDs.find(control);
	return found == controlProcedureIDs.end() ? 0xffff : found->second;
}
]=])
  if(NOT classix_controls_text MATCHES "classix_dispose_dialog_controls")
    classix_append_once(classix_controls_text "${classix_controls_text}" [=[

void classix_dispose_dialog_controls(InterfaceLib::Globals* globals, uint32_t window)
{
	auto list = controlListHeads.find(window);
	if (list == controlListHeads.end()) return;
	uint32_t current = list->second;
	controlListHeads.erase(list);
	std::unordered_set<uint32_t> visited;
	while (current) {
		if (!visited.insert(current).second)
			throw std::runtime_error("Cyclic dialog control list");
		auto* control = classix_control_record(globals, current);
		if (!control) throw std::runtime_error("Invalid dialog control handle");
		const uint32_t next = control->nextControl.Get();
		controlProcedureIDs.erase(current);
		globals->allocator.Deallocate(globals->allocator.ToPointer<void>(current));
		current = next;
	}
}
]=])
  endif()
  file(WRITE ${classix_controls_cpp} "${classix_controls_text}")
