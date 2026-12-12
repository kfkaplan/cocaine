# ClassixInterfaceTextEvents patches; included in Classix execution order.
  set(classix_textedit_cpp "${classix_compat_dir}/InterfaceLib/TextEdit.cpp")
  file(READ ${classix_textedit_cpp} classix_textedit_text)
  classix_replace( "#include \"Prototypes.h\""
    [=[#include "Prototypes.h"
#include "InterfaceLib.h"
    #include <CoreGraphics/CoreGraphics.h>
#include <CoreText/CoreText.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <vector>
#include "kernel/classix_text_font.h"
#include "kernel/classix_text_layout.h"

namespace {
	struct __attribute__((packed)) ClassixTERecord {
		InterfaceLib::Rect destRect;
		InterfaceLib::Rect viewRect;
		InterfaceLib::Rect selRect;
		Common::SInt16 lineHeight;
		Common::SInt16 fontAscent;
		InterfaceLib::Point selPoint;
		Common::SInt16 selStart;
		Common::SInt16 selEnd;
		Common::SInt16 active;
		Common::UInt32 wordBreak;
		Common::UInt32 clickLoop;
		Common::UInt32 clickTime;
		Common::SInt16 clickLoc;
		Common::UInt32 caretTime;
		Common::SInt16 caretState;
		Common::SInt16 just;
		Common::SInt16 teLength;
		Common::UInt32 hText;
		Common::UInt32 hDispatchRec;
		Common::SInt16 clikStuff;
		Common::SInt16 crOnly;
		Common::SInt16 txFont;
		Common::SInt16 txFace;
		Common::SInt16 txMode;
		Common::SInt16 txSize;
		Common::UInt32 inPort;
		Common::UInt32 highHook;
		Common::UInt32 caretHook;
		Common::SInt16 nLines;
		Common::SInt16 lineStarts[16001];
	};
	static_assert(sizeof(ClassixTERecord) == 32098);

	ClassixTERecord* ClassixGetTERecord(InterfaceLib::Globals* globals,
			uint32_t handleAddress)
	{
		const auto handleDetails = globals->allocator.GetDetails(handleAddress);
		if (handleAddress == 0 || !handleDetails)
			throw std::invalid_argument("TextEdit received an invalid handle");
		const size_t handleOffset =
			globals->allocator.GetAllocationOffset(handleAddress);
		if (handleOffset > handleDetails->Size() ||
				handleDetails->Size() - handleOffset < sizeof(Common::UInt32))
			throw std::invalid_argument("TextEdit received an incomplete handle");
		const uint32_t recordAddress =
			globals->allocator.ToPointer<Common::UInt32>(handleAddress)->Get();
		const auto recordDetails = globals->allocator.GetDetails(recordAddress);
		if (recordAddress == 0 || !recordDetails)
			throw std::invalid_argument("TextEdit handle has no record");
		const size_t recordOffset =
			globals->allocator.GetAllocationOffset(recordAddress);
		if (recordOffset > recordDetails->Size() ||
				recordDetails->Size() - recordOffset < sizeof(ClassixTERecord))
			throw std::invalid_argument("TextEdit handle has an incomplete record");
		return globals->allocator.ToPointer<ClassixTERecord>(recordAddress);
	}

	uint8_t* ClassixGetTEText(InterfaceLib::Globals* globals,
			ClassixTERecord* record)
	{
		const uint32_t handleAddress = record->hText.Get();
		const auto handleDetails = globals->allocator.GetDetails(handleAddress);
		if (handleAddress == 0 || !handleDetails ||
				globals->allocator.GetAllocationOffset(handleAddress) >
					handleDetails->Size() ||
				handleDetails->Size() -
					globals->allocator.GetAllocationOffset(handleAddress) <
					sizeof(Common::UInt32))
			throw std::invalid_argument("TextEdit record has an invalid text handle");
		const uint32_t textAddress =
			globals->allocator.ToPointer<Common::UInt32>(handleAddress)->Get();
		const auto textDetails = globals->allocator.GetDetails(textAddress);
		const int32_t textLength = record->teLength.Get();
		if (textAddress == 0 || !textDetails || textLength < 0)
			throw std::invalid_argument("TextEdit handle has invalid text");
		const size_t textOffset =
			globals->allocator.GetAllocationOffset(textAddress);
		if (textOffset > textDetails->Size() ||
				static_cast<size_t>(textLength) >
					textDetails->Size() - textOffset)
			throw std::invalid_argument("TextEdit text exceeds its allocation");
		return globals->allocator.ToPointer<uint8_t>(textAddress);
	}

	std::vector<int16_t> ClassixLayoutTEText(InterfaceLib::Globals* globals,
			ClassixTERecord* record, const uint8_t* text, size_t length)
	{
		const uint32_t portAddress = record->inPort.Get();
		InterfaceLib::UGrafPort& port = portAddress == 0
			? globals->grafPorts.GetCurrentPort()
			: *globals->allocator.ToPointer<InterfaceLib::UGrafPort>(portAddress);
		CGContextRef context = globals->grafPorts.ContextOfGrafPort(port);
		if (!context)
			throw std::runtime_error("TextEdit requires a graphics context");
		std::vector<float> advances(length);
		const CGPoint previousPosition = CGContextGetTextPosition(context);
		CGContextSaveGState(context);
		CGContextSetTextDrawingMode(context, kCGTextInvisible);
		CGContextSelectFont(context, classix_text_font_name(record->txFont.Get()),
			std::max<int16_t>(1, record->txSize.Get()), kCGEncodingMacRoman);
		CGContextSetTextPosition(context, 0, 0);
		for (size_t index = 0; index < length; ++index) {
			if (text[index] == '\r')
				continue;
			const CGFloat before = CGContextGetTextPosition(context).x;
			CGContextShowText(context,
				reinterpret_cast<const char*>(text + index), 1);
			advances[index] = CGContextGetTextPosition(context).x - before;
		}
		CGContextRestoreGState(context);
		CGContextSetTextPosition(context, previousPosition.x, previousPosition.y);
		return classix_text_line_starts(text, advances.data(), length,
			record->destRect.right.Get() - record->destRect.left.Get());
	}

	void ClassixDrawTELine(CGContextRef context, const uint8_t* text,
			size_t length, CGFloat left, CGFloat right, CGFloat baseline,
			int16_t alignment)
	{
		if (!length)
			return;
		CGFloat x = left;
		if (alignment == 1 || alignment == -1) {
			CGContextSetTextDrawingMode(context, kCGTextInvisible);
			CGContextSetTextPosition(context, 0, baseline);
			CGContextShowText(context, reinterpret_cast<const char*>(text), length);
			const CGFloat width = CGContextGetTextPosition(context).x;
			CGContextSetTextDrawingMode(context, kCGTextFill);
			x += (right - left - width) / (alignment == 1 ? 2 : 1);
		}
		CGContextSetTextPosition(context, x, baseline);
		CGContextShowText(context, reinterpret_cast<const char*>(text), length);
	}

	void ClassixReplaceTEText(InterfaceLib::Globals* globals,
			ClassixTERecord* record, int32_t start, int32_t end,
			const uint8_t* inserted, size_t insertedLength)
	{
		const int32_t oldLength = record->teLength.Get();
		if (oldLength < 0 || start < 0 || end < start || end > oldLength)
			throw std::invalid_argument("TextEdit received an invalid replacement range");
		const size_t newLength = static_cast<size_t>(oldLength - (end - start)) +
			insertedLength;
		if (newLength > 32767)
			throw std::invalid_argument("TextEdit text exceeds its supported length");
		const uint8_t* oldText = ClassixGetTEText(globals, record);
		std::vector<uint8_t> replacement(newLength);
		if (start != 0)
			std::memcpy(replacement.data(), oldText, static_cast<size_t>(start));
		if (insertedLength != 0)
			std::memcpy(replacement.data() + start, inserted, insertedLength);
		const size_t suffixLength = static_cast<size_t>(oldLength - end);
		if (suffixLength != 0)
			std::memcpy(replacement.data() + start + insertedLength, oldText + end,
				suffixLength);
		const auto lines = ClassixLayoutTEText(globals, record,
			replacement.data(), newLength);
		auto* textHandle = globals->allocator.ToPointer<Common::UInt32>(
			record->hText.Get());
		const uint32_t previousAddress = textHandle->Get();
		auto* text = globals->allocator.Allocate("TextEdit text",
			std::max<size_t>(newLength, 1));
		if (newLength != 0)
			std::memcpy(text, replacement.data(), newLength);
		if (newLength == 0)
			text[0] = 0;

		textHandle->Set(globals->allocator.ToIntPtr(text));
		record->teLength.Set(static_cast<int16_t>(newLength));
		record->selStart.Set(static_cast<int16_t>(start + insertedLength));
		record->selEnd.Set(static_cast<int16_t>(start + insertedLength));
		for (size_t index = 0; index < lines.size(); ++index)
			record->lineStarts[index].Set(lines[index]);
		record->nLines.Set(static_cast<int16_t>(lines.size()));
		globals->allocator.Deallocate(
			globals->allocator.ToPointer<uint8_t>(previousAddress));
	}

	void ClassixRedrawTE(InterfaceLib::Globals* globals, uint32_t handleAddress,
			ClassixTERecord* record)
	{
		MachineState updateState {};
		updateState.r3 = globals->allocator.ToIntPtr(&record->viewRect);
		updateState.r4 = handleAddress;
		InterfaceLib_TEUpdate(globals, &updateState);
	}

	struct ClassixTEPortScope {
		InterfaceLib::Globals* globals;
		InterfaceLib::UGrafPort& previous;

		~ClassixTEPortScope()
		{
			globals->grafPorts.SetCurrentPort(previous);
		}
	};

	int32_t ClassixTEOffsetAtPoint(InterfaceLib::Globals* globals,
			ClassixTERecord* record, int16_t pointV, int16_t pointH)
	{
		const int32_t lineHeight = std::max<int16_t>(1, record->lineHeight.Get());
		const int32_t lineCount = record->nLines.Get();
		const int32_t textLength = record->teLength.Get();
		if (lineCount < 1 || lineCount > 16001 || textLength < 0)
			throw std::runtime_error("TEClick received invalid TextEdit state");

		const int32_t viewTop = record->destRect.top.Get();
		const int32_t line = std::clamp(
			(static_cast<int32_t>(pointV) - viewTop) / lineHeight,
			0, lineCount - 1);
		const int32_t start = record->lineStarts[line].Get();
		const int32_t next = line + 1 < lineCount
			? record->lineStarts[line + 1].Get() : textLength;
		if (start < 0 || next < start || next > textLength)
			throw std::runtime_error("TEClick received invalid line offsets");
		const uint8_t* text = ClassixGetTEText(globals, record);
		const int32_t end = next > start && text[next - 1] == '\r'
			? next - 1 : next;
		const int32_t viewLeft = record->destRect.left.Get();
		if (pointH <= viewLeft)
			return start;
		const uint32_t portAddress = record->inPort.Get();
		InterfaceLib::UGrafPort& port = portAddress == 0
			? globals->grafPorts.GetCurrentPort()
			: *globals->allocator.ToPointer<InterfaceLib::UGrafPort>(portAddress);
		CGContextRef context = globals->grafPorts.ContextOfGrafPort(port);
		CGContextSaveGState(context);
		CGContextSetTextDrawingMode(context, kCGTextInvisible);
		CGContextSelectFont(context, classix_text_font_name(record->txFont.Get()),
			std::max<int16_t>(1, record->txSize.Get()), kCGEncodingMacRoman);
		CGContextSetTextPosition(context, viewLeft, 0);
		int32_t offset = start;
		for (int32_t index = start; index < end; ++index) {
			const CGFloat before = CGContextGetTextPosition(context).x;
			CGContextShowText(context,
				reinterpret_cast<const char*>(text + index), 1);
			const CGFloat after = CGContextGetTextPosition(context).x;
			if (pointH < (before + after) / 2) {
				offset = index;
				break;
			}
			offset = index + 1;
		}
		CGContextRestoreGState(context);
		return offset;
	}

	bool ClassixTEIsWordCharacter(uint8_t character)
	{
		return character >= 0x80 || character == '_' ||
			(character >= '0' && character <= '9') ||
			(character >= 'A' && character <= 'Z') ||
			(character >= 'a' && character <= 'z');
	}
}]=]
    classix_textedit_text "${classix_textedit_text}")
  classix_replace(
    "void InterfaceLib_TETextBox(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    "#include \"ClassixTETextBox.h\""
    classix_textedit_text "${classix_textedit_text}")
  if(NOT classix_textedit_text MATCHES "#include \"ClassixTETextBox.h\"")
    message(FATAL_ERROR "Could not patch Classix TETextBox")
  endif()
  classix_replace(
    "void InterfaceLib_TECalText(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_TECalText(InterfaceLib::Globals* globals, MachineState* state)
{
	ClassixTERecord* record = ClassixGetTERecord(globals, state->r3);
	const uint8_t* text = ClassixGetTEText(globals, record);
	const auto lines = ClassixLayoutTEText(globals, record, text,
		static_cast<size_t>(record->teLength.Get()));
	for (size_t index = 0; index < lines.size(); ++index)
		record->lineStarts[index].Set(lines[index]);
	record->nLines.Set(static_cast<int16_t>(lines.size()));
}]=]
    classix_textedit_text "${classix_textedit_text}")
  classix_replace(
    "void InterfaceLib_TEDispose(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_TEDispose(InterfaceLib::Globals* globals, MachineState* state)
{
	const uint32_t recordHandleAddress = state->r3;
	ClassixTERecord* record =
		ClassixGetTERecord(globals, recordHandleAddress);
	uint8_t* text = ClassixGetTEText(globals, record);
	const uint32_t textHandleAddress = record->hText.Get();
	auto* textHandle =
		globals->allocator.ToPointer<Common::UInt32>(textHandleAddress);
	globals->allocator.Deallocate(text);
	globals->allocator.Deallocate(textHandle);
	globals->allocator.Deallocate(record);
	globals->allocator.Deallocate(
		globals->allocator.ToPointer<Common::UInt32>(recordHandleAddress));
}]=]
    classix_textedit_text "${classix_textedit_text}")
  classix_replace(
    "void InterfaceLib_TENew(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_TENew(InterfaceLib::Globals* globals, MachineState* state)
{
	const auto* destination =
		globals->allocator.ToPointer<InterfaceLib::Rect>(state->r3);
	const auto* view =
		globals->allocator.ToPointer<InterfaceLib::Rect>(state->r4);
	auto& currentPort = globals->grafPorts.GetCurrentPort();
	const int16_t font = currentPort.IsColor()
		? currentPort.color.txFont : currentPort.gray.txFont;
	const int16_t size = currentPort.IsColor()
		? currentPort.color.txSize : currentPort.gray.txSize;
	const auto face = currentPort.IsColor()
		? currentPort.color.style : currentPort.gray.txFace;
	const int16_t mode = currentPort.IsColor()
		? currentPort.color.txMode : currentPort.gray.txMode;
	CFStringRef fontName = CFStringCreateWithCString(
		kCFAllocatorDefault, classix_text_font_name(font), kCFStringEncodingUTF8);
	if (!fontName)
		throw std::runtime_error("TENew could not create font name");
	CTFontRef fontRef = CTFontCreateWithName(fontName, std::max<int16_t>(1, size), nullptr);
	CFRelease(fontName);
	if (!fontRef)
		throw std::runtime_error("TENew could not create font");
	const int16_t ascent = static_cast<int16_t>(std::ceil(CTFontGetAscent(fontRef)));
	const int16_t descent = static_cast<int16_t>(std::ceil(CTFontGetDescent(fontRef)));
	const int16_t leading = static_cast<int16_t>(std::ceil(CTFontGetLeading(fontRef)));
	CFRelease(fontRef);
	auto* record = reinterpret_cast<ClassixTERecord*>(
		globals->allocator.Allocate("TextEdit record", sizeof(ClassixTERecord)));
	std::memset(record, 0, sizeof(ClassixTERecord));
	std::memcpy(&record->destRect, destination, sizeof(InterfaceLib::Rect));
	std::memcpy(&record->viewRect, view, sizeof(InterfaceLib::Rect));
	record->lineHeight.Set(std::max<int>(1, ascent + descent + leading));
	record->fontAscent.Set(ascent);
	record->txFont.Set(font);
	record->txFace.Set(static_cast<uint16_t>(face) << 8);
	record->txMode.Set(mode);
	record->txSize.Set(size);
	record->nLines.Set(1);
	record->lineStarts[0].Set(0);
	record->inPort.Set(globals->allocator.ToIntPtr(&currentPort));

	auto* text = globals->allocator.Allocate("TextEdit text", 1);
	*text = 0;
	auto* textHandle = globals->allocator.Allocate("TextEdit text handle",
		sizeof(Common::UInt32));
	auto* textHandlePointer =
		reinterpret_cast<Common::UInt32*>(textHandle);
	textHandlePointer->Set(globals->allocator.ToIntPtr(text));
	record->hText.Set(globals->allocator.ToIntPtr(textHandlePointer));

	auto* recordHandle = globals->allocator.Allocate("TextEdit handle",
		sizeof(Common::UInt32));
	auto* recordHandlePointer =
		reinterpret_cast<Common::UInt32*>(recordHandle);
	recordHandlePointer->Set(globals->allocator.ToIntPtr(record));
	state->r3 = globals->allocator.ToIntPtr(recordHandlePointer);
}]=]
    classix_textedit_text "${classix_textedit_text}")
  classix_replace(
    "void InterfaceLib_TESetText(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_TESetText(InterfaceLib::Globals* globals, MachineState* state)
{
	const int32_t signedLength = static_cast<int32_t>(state->r4);
	if (signedLength < 0 || signedLength > 32767)
		throw std::invalid_argument("TESetText received an unsupported length");
	const size_t length = static_cast<size_t>(signedLength);
	const uint8_t* source = nullptr;
	if (length != 0) {
		const auto sourceDetails = globals->allocator.GetDetails(state->r3);
		if (state->r3 == 0 || !sourceDetails)
			throw std::invalid_argument("TESetText received an invalid text pointer");
		const size_t sourceOffset =
			globals->allocator.GetAllocationOffset(state->r3);
		if (sourceOffset > sourceDetails->Size() ||
				length > sourceDetails->Size() - sourceOffset)
			throw std::invalid_argument("TESetText text exceeds its allocation");
		source = globals->allocator.ToPointer<uint8_t>(state->r3);
	}
	ClassixTERecord* record = ClassixGetTERecord(globals, state->r5);
	const auto lines = ClassixLayoutTEText(globals, record, source, length);
	auto* textHandle =
		globals->allocator.ToPointer<Common::UInt32>(record->hText.Get());
	auto* text = globals->allocator.Allocate("TextEdit text",
		std::max<size_t>(length, 1));
	if (length != 0)
		std::memcpy(text, source, length);
	else
		text[0] = 0;
	const uint32_t previousTextAddress = textHandle->Get();
	textHandle->Set(globals->allocator.ToIntPtr(text));
	record->teLength.Set(static_cast<int16_t>(length));
	record->selStart.Set(0);
	record->selEnd.Set(0);
	for (size_t index = 0; index < lines.size(); ++index)
		record->lineStarts[index].Set(lines[index]);
	record->nLines.Set(static_cast<int16_t>(lines.size()));
	if (previousTextAddress != 0)
		globals->allocator.Deallocate(
			globals->allocator.ToPointer<uint8_t>(previousTextAddress));
}]=]
    classix_textedit_text "${classix_textedit_text}")
  classix_replace(
    "void InterfaceLib_TESetSelect(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_TESetSelect(InterfaceLib::Globals* globals, MachineState* state)
{
	const int32_t start = static_cast<int32_t>(state->r3);
	const int32_t end = static_cast<int32_t>(state->r4);
	ClassixTERecord* record = ClassixGetTERecord(globals, state->r5);
	const int16_t textLength = record->teLength.Get();
	if (start < 0 || end < start || end > textLength)
		throw std::invalid_argument("TESetSelect received an invalid text range");
	record->selStart.Set(static_cast<int16_t>(start));
	record->selEnd.Set(static_cast<int16_t>(end));
	ClassixRedrawTE(globals, state->r5, record);
}]=]
    classix_textedit_text "${classix_textedit_text}")
  classix_replace(
    "void InterfaceLib_TEClick(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_TEClick(InterfaceLib::Globals* globals, MachineState* state)
{
	ClassixTERecord* record = ClassixGetTERecord(globals, state->r5);
	const int16_t pointH = static_cast<int16_t>(state->r3 & 0xffff);
	const int16_t pointV = static_cast<int16_t>(state->r3 >> 16);
	const int32_t clickedOffset =
		ClassixTEOffsetAtPoint(globals, record, pointV, pointH);
    	MachineState tickState {};
    	InterfaceLib_TickCount(globals, &tickState);
    	const uint32_t clickTime = static_cast<uint32_t>(tickState.r3);
    	const uint32_t previousClickTime = record->clickTime.Get();
    	const int32_t previousClickLoc = record->clickLoc.Get();
    	const bool doubleClick = previousClickTime != 0 &&
    		clickTime - previousClickTime <= 30 &&
    		clickedOffset >= previousClickLoc - 1 &&
    		clickedOffset <= previousClickLoc + 1;
    	const uint8_t* text = ClassixGetTEText(globals, record);
    	const int32_t textLength = record->teLength.Get();
    	int32_t doubleClickStart = clickedOffset;
    	int32_t doubleClickEnd = clickedOffset;
    	if (doubleClick && textLength > 0) {
    		const int32_t character = std::min(clickedOffset, textLength - 1);
    		doubleClickStart = character;
    		doubleClickEnd = character + 1;
    		if (ClassixTEIsWordCharacter(text[character])) {
    			while (doubleClickStart > 0 &&
    					text[doubleClickStart - 1] != '\r' &&
    					ClassixTEIsWordCharacter(text[doubleClickStart - 1]))
    				--doubleClickStart;
    			while (doubleClickEnd < textLength &&
    					text[doubleClickEnd] != '\r' &&
    					ClassixTEIsWordCharacter(text[doubleClickEnd]))
    				++doubleClickEnd;
    		}
    	}
    	record->clickTime.Set(clickTime);
    	record->clickLoc.Set(static_cast<int16_t>(clickedOffset));
	const bool extend = state->r4 != 0;
	const int32_t anchor = extend ? record->selStart.Get() : clickedOffset;
	auto setSelection = [record, anchor](int32_t offset) {
		record->selStart.Set(static_cast<int16_t>(std::min(anchor, offset)));
		record->selEnd.Set(static_cast<int16_t>(std::max(anchor, offset)));
	};
    	if (doubleClick && !extend && doubleClickEnd > doubleClickStart) {
    		record->selStart.Set(static_cast<int16_t>(doubleClickStart));
    		record->selEnd.Set(static_cast<int16_t>(doubleClickEnd));
    	} else {
    		setSelection(clickedOffset);
    	}
	record->active.Set(1);
	record->caretState.Set(1);
	record->caretTime.Set(tickState.r3);

	InterfaceLib::UGrafPort& previousPort =
		globals->grafPorts.GetCurrentPort();
	ClassixTEPortScope portScope{globals, previousPort};
	const uint32_t portAddress = record->inPort.Get();
	if (portAddress != 0)
		globals->grafPorts.SetCurrentPort(
			*globals->allocator.ToPointer<InterfaceLib::UGrafPort>(portAddress));
	ClassixRedrawTE(globals, state->r5, record);
	int16_t lastH = pointH;
	int16_t lastV = pointV;
	for (;;) {
		MachineState stillDownState {};
		InterfaceLib_StillDown(globals, &stillDownState);
		if (stillDownState.r3 == 0)
			break;

		MachineState mouseState {};
		mouseState.r3 = globals->allocator.ToIntPtr(&record->selPoint);
		InterfaceLib_GetMouse(globals, &mouseState);
		const int16_t mouseH = record->selPoint.h.Get();
		const int16_t mouseV = record->selPoint.v.Get();
		if (mouseH == lastH && mouseV == lastV)
			continue;
		lastH = mouseH;
		lastV = mouseV;

		const int32_t offset =
			ClassixTEOffsetAtPoint(globals, record, mouseV, mouseH);
		const int32_t nextStart = std::min(anchor, offset);
		const int32_t nextEnd = std::max(anchor, offset);
		if (nextStart != record->selStart.Get() ||
				nextEnd != record->selEnd.Get()) {
			setSelection(offset);
			ClassixRedrawTE(globals, state->r5, record);
		}
	}
	ClassixRedrawTE(globals, state->r5, record);
	if (const char* trace = std::getenv("COCAINE_CLASSIX_TRACE_DRAWING");
			trace != nullptr && *trace != '\0') {
		static unsigned int traceCount = 0;
		if (traceCount++ < 16)
			std::fprintf(stderr,
				"CLASSIX_TEXTEDIT click handle=0x%08x active=%d "
				"selection=%d..%d caret=%d\n", state->r5,
				record->active.Get(), record->selStart.Get(),
				record->selEnd.Get(), record->caretState.Get());
	}
}]=]
    classix_textedit_text "${classix_textedit_text}")
  classix_replace(
    "void InterfaceLib_TEDelete(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_TEDelete(InterfaceLib::Globals* globals, MachineState* state)
{
	const uint32_t handleAddress = state->r3;
	ClassixTERecord* record = ClassixGetTERecord(globals, handleAddress);
	const int16_t start = record->selStart.Get();
	const int16_t end = record->selEnd.Get();
	if (start == end)
		return;
	ClassixReplaceTEText(globals, record, start, end, nullptr, 0);
	ClassixRedrawTE(globals, handleAddress, record);
}]=]
    classix_textedit_text "${classix_textedit_text}")
  classix_replace(
    "void InterfaceLib_TEInsert(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_TEInsert(InterfaceLib::Globals* globals, MachineState* state)
{
	const int32_t signedLength = static_cast<int32_t>(state->r4);
	if (signedLength < 0 || signedLength > 32767)
		throw std::invalid_argument("TEInsert received an unsupported length");
	const size_t length = static_cast<size_t>(signedLength);
	const uint8_t* source = nullptr;
	if (length != 0) {
		const auto details = globals->allocator.GetDetails(state->r3);
		if (state->r3 == 0 || !details)
			throw std::invalid_argument("TEInsert received an invalid text pointer");
		const size_t offset =
			globals->allocator.GetAllocationOffset(state->r3);
		if (offset > details->Size() || length > details->Size() - offset)
			throw std::invalid_argument("TEInsert text exceeds its allocation");
		source = globals->allocator.ToPointer<uint8_t>(state->r3);
	}
	const uint32_t handleAddress = state->r5;
	ClassixTERecord* record = ClassixGetTERecord(globals, handleAddress);
	ClassixReplaceTEText(globals, record, record->selStart.Get(),
		record->selEnd.Get(), source, length);
	ClassixRedrawTE(globals, handleAddress, record);
}]=]
    classix_textedit_text "${classix_textedit_text}")
  classix_replace(
    "void InterfaceLib_TEKey(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_TEKey(InterfaceLib::Globals* globals, MachineState* state)
{
	const uint32_t handleAddress = state->r4;
	ClassixTERecord* record = ClassixGetTERecord(globals, handleAddress);
	const uint8_t input = static_cast<uint8_t>(state->r3);
	const uint8_t character = input == '\n' ? '\r' : input;
	int16_t start = record->selStart.Get();
	int16_t end = record->selEnd.Get();
	if ((character == 0x08 || character == 0x7f) && start == end) {
		if (start == 0)
			return;
		--start;
	} else if (character < 0x20 && character != '\r') {
		return;
	}
	if (character == '\r' && record->crOnly.Get() != 0)
		return;
	const bool deletes = character == 0x08 || character == 0x7f;
	ClassixReplaceTEText(globals, record, start, end,
		deletes ? nullptr : &character, deletes ? 0 : 1);
	record->caretState.Set(1);
	MachineState tickState {};
	InterfaceLib_TickCount(globals, &tickState);
	record->caretTime.Set(tickState.r3);
	ClassixRedrawTE(globals, handleAddress, record);
}]=]
    classix_textedit_text "${classix_textedit_text}")
  classix_replace(
    "void InterfaceLib_TEActivate(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_TEActivate(InterfaceLib::Globals* globals, MachineState* state)
{
	ClassixTERecord* record = ClassixGetTERecord(globals, state->r3);
	MachineState tickState {};
	InterfaceLib_TickCount(globals, &tickState);
	record->caretTime.Set(tickState.r3);
	record->caretState.Set(1);
	record->active.Set(1);
	ClassixRedrawTE(globals, state->r3, record);
	if (const char* trace = std::getenv("COCAINE_CLASSIX_TRACE_DRAWING");
			trace != nullptr && *trace != '\0')
		std::fprintf(stderr, "CLASSIX_TEXTEDIT activate handle=0x%08x\n",
			state->r3);
}]=]
    classix_textedit_text "${classix_textedit_text}")
  classix_replace(
    "void InterfaceLib_TEDeactivate(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_TEDeactivate(InterfaceLib::Globals* globals, MachineState* state)
{
	ClassixTERecord* record = ClassixGetTERecord(globals, state->r3);
	record->caretState.Set(0);
	record->active.Set(0);
	ClassixRedrawTE(globals, state->r3, record);
}]=]
    classix_textedit_text "${classix_textedit_text}")
  classix_replace(
    "void InterfaceLib_TEIdle(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_TEIdle(InterfaceLib::Globals* globals, MachineState* state)
{
	ClassixTERecord* record = ClassixGetTERecord(globals, state->r3);
	if (record->active.Get() == 0 ||
			record->selStart.Get() != record->selEnd.Get())
		return;

	MachineState tickState {};
	InterfaceLib_TickCount(globals, &tickState);
	const uint32_t now = tickState.r3;
	if (now - record->caretTime.Get() >= 30) {
		record->caretTime.Set(now);
		record->caretState.Set(record->caretState.Get() == 0 ? 1 : 0);
		ClassixRedrawTE(globals, state->r3, record);
		if (const char* trace = std::getenv("COCAINE_CLASSIX_TRACE_DRAWING");
				trace != nullptr && *trace != '\0') {
			static unsigned int traceCount = 0;
			if (traceCount++ < 16)
				std::fprintf(stderr,
					"CLASSIX_TEXTEDIT idle handle=0x%08x caret=%d\n",
					state->r3, record->caretState.Get());
		}
	}
}]=]
    classix_textedit_text "${classix_textedit_text}")
  classix_replace(
    "void InterfaceLib_TEUpdate(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_TEUpdate(InterfaceLib::Globals* globals, MachineState* state)
{
	ClassixTERecord* record = ClassixGetTERecord(globals, state->r4);
	if (const char* trace = std::getenv("COCAINE_CLASSIX_TRACE_DRAWING");
			trace != nullptr && *trace != '\0') {
		static unsigned int traceCount = 0;
		if (traceCount++ < 32)
			std::fprintf(stderr,
				"CLASSIX_TEXTEDIT update handle=0x%08x active=%d "
				"selection=%d..%d caret=%d length=%d lines=%d "
				"view=(%d,%d,%d,%d) dest=(%d,%d,%d,%d) port=0x%08x\n", state->r4,
				record->active.Get(), record->selStart.Get(),
				record->selEnd.Get(), record->caretState.Get(),
				record->teLength.Get(), record->nLines.Get(),
				record->viewRect.left.Get(), record->viewRect.top.Get(),
				record->viewRect.right.Get(), record->viewRect.bottom.Get(),
				record->destRect.left.Get(), record->destRect.top.Get(),
				record->destRect.right.Get(), record->destRect.bottom.Get(),
				record->inPort.Get());
	}
	const int32_t textLength = record->teLength.Get();
	const int32_t lineCount = record->nLines.Get();
	if (textLength < 0 || lineCount < 1 || lineCount > 16001)
		throw std::runtime_error("TEUpdate received invalid TextEdit state");

	const uint32_t textHandleAddress = record->hText.Get();
	const uint32_t textAddress =
		globals->allocator.ToPointer<Common::UInt32>(textHandleAddress)->Get();
	const auto textDetails = globals->allocator.GetDetails(textAddress);
	if (textAddress == 0 || !textDetails)
		throw std::runtime_error("TEUpdate received an invalid text handle");
	const size_t textOffset = globals->allocator.GetAllocationOffset(textAddress);
	if (textOffset > textDetails->Size() ||
			static_cast<size_t>(textLength) > textDetails->Size() - textOffset)
		throw std::runtime_error("TEUpdate text exceeds its allocation");
	const uint8_t* text = globals->allocator.ToPointer<uint8_t>(textAddress);

	const InterfaceLib::Rect& view = record->viewRect;
	const int32_t viewLeft = view.left.Get();
	const int32_t viewTop = view.top.Get();
	const int32_t viewRight = view.right.Get();
	const int32_t viewBottom = view.bottom.Get();
	if (viewRight <= viewLeft || viewBottom <= viewTop)
		return;

	InterfaceLib::UGrafPort& previousPort = globals->grafPorts.GetCurrentPort();
	const uint32_t portAddress = record->inPort.Get();
	InterfaceLib::UGrafPort& port = portAddress == 0
		? previousPort : *globals->allocator.ToPointer<InterfaceLib::UGrafPort>(
			portAddress);
	globals->grafPorts.SetCurrentPort(port);
	CGContextRef context = globals->grafPorts.ContextOfGrafPort(port);
	const CGFloat contextHeight = CGBitmapContextGetHeight(context);
	CGRect viewBounds = CGRectMake(viewLeft, contextHeight - viewBottom,
		viewRight - viewLeft, viewBottom - viewTop);
	CGRect updateBounds = viewBounds;
	if (state->r3 != 0) {
		const InterfaceLib::Rect& update =
			*globals->allocator.ToPointer<InterfaceLib::Rect>(state->r3);
		updateBounds = CGRectMake(update.left.Get(),
			contextHeight - update.bottom.Get(),
			update.right.Get() - update.left.Get(),
			update.bottom.Get() - update.top.Get());
	}
	const CGRect drawingBounds = CGRectIntersection(viewBounds, updateBounds);
	if (CGRectIsNull(drawingBounds) || CGRectIsEmpty(drawingBounds)) {
		globals->grafPorts.SetCurrentPort(previousPort);
		return;
	}

	CGContextSaveGState(context);
	CGContextClipToRect(context, drawingBounds);
	if (port.IsColor()) {
		const InterfaceLib::RGBColor& background = port.color.rgbBgColor;
		CGContextSetRGBFillColor(context,
			background.red / 65535.0, background.green / 65535.0,
			background.blue / 65535.0, 1);
	} else {
		const uint32_t background = static_cast<uint32_t>(port.gray.bkColor);
		CGContextSetRGBFillColor(context,
			((background >> 16) & 0xff) / 255.0,
			((background >> 8) & 0xff) / 255.0,
			(background & 0xff) / 255.0, 1);
	}
	CGContextFillRect(context, drawingBounds);
	CGContextSelectFont(context, classix_text_font_name(record->txFont.Get()),
		std::max<int16_t>(1, record->txSize.Get()), kCGEncodingMacRoman);
	CGFloat textForegroundRed;
	CGFloat textForegroundGreen;
	CGFloat textForegroundBlue;
	if (port.IsColor()) {
		const InterfaceLib::RGBColor& foreground = port.color.rgbFgColor;
		textForegroundRed = foreground.red / 65535.0;
		textForegroundGreen = foreground.green / 65535.0;
		textForegroundBlue = foreground.blue / 65535.0;
	} else {
		const uint32_t foreground = static_cast<uint32_t>(port.gray.fgColor);
		textForegroundRed = ((foreground >> 16) & 0xff) / 255.0;
		textForegroundGreen = ((foreground >> 8) & 0xff) / 255.0;
		textForegroundBlue = (foreground & 0xff) / 255.0;
	}
	CGContextSetRGBFillColor(context, textForegroundRed,
		textForegroundGreen, textForegroundBlue, 1);

	const int32_t lineHeight = std::max<int16_t>(1, record->lineHeight.Get());
	const int32_t fontAscent = record->fontAscent.Get();
	const int32_t drawAscent = fontAscent + 1;
	if (const char* trace = std::getenv("COCAINE_CLASSIX_TRACE_DRAWING");
			trace != nullptr && *trace != '\0') {
		static unsigned int boundsTraceCount = 0;
		if (boundsTraceCount++ < 32)
			std::fprintf(stderr,
				"CLASSIX_TEXTEDIT_BOUNDS handle=0x%08x updateArg=0x%08x "
				"view=(%.1f,%.1f,%.1f,%.1f) update=(%.1f,%.1f,%.1f,%.1f) "
				"drawing=(%.1f,%.1f,%.1f,%.1f) lineHeight=%d "
				"fontAscent=%d baselineAscent=%d "
				"selection=%d..%d active=%d\n",
				state->r4, state->r3, viewBounds.origin.x,
				viewBounds.origin.y, viewBounds.size.width,
				viewBounds.size.height, updateBounds.origin.x,
				updateBounds.origin.y, updateBounds.size.width,
				updateBounds.size.height, drawingBounds.origin.x,
				drawingBounds.origin.y, drawingBounds.size.width,
				drawingBounds.size.height, lineHeight, fontAscent, drawAscent,
				record->selStart.Get(), record->selEnd.Get(),
				record->active.Get());
	}
	for (int32_t line = 0; line < lineCount; ++line) {
		const int32_t start = record->lineStarts[line].Get();
		const int32_t next = line + 1 < lineCount
			? record->lineStarts[line + 1].Get() : textLength;
		if (start < 0 || next < start || next > textLength) {
			CGContextRestoreGState(context);
			globals->grafPorts.SetCurrentPort(previousPort);
			throw std::runtime_error("TEUpdate received invalid line offsets");
		}
	}
	for (int32_t line = 0; line < lineCount; ++line) {
		const int32_t start = record->lineStarts[line].Get();
		const int32_t next = line + 1 < lineCount
			? record->lineStarts[line + 1].Get() : textLength;
		const int32_t end = next > start && text[next - 1] == '\r'
			? next - 1 : next;
		if (end == start)
			continue;
		const CGFloat baseline = contextHeight -
			(record->destRect.top.Get() + drawAscent + line * lineHeight);
		ClassixDrawTELine(context, text + start, end - start,
			record->destRect.left.Get(), record->destRect.right.Get(), baseline, 0);
	}
	const int32_t selectionStart = std::clamp<int32_t>(
		record->selStart.Get(), 0, textLength);
	const int32_t selectionEnd = std::clamp<int32_t>(
		record->selEnd.Get(), selectionStart, textLength);
	if (selectionStart < selectionEnd) {
		const bool active = record->active.Get() != 0;
		for (int32_t line = 0; line < lineCount; ++line) {
			const int32_t start = record->lineStarts[line].Get();
			const int32_t next = line + 1 < lineCount
				? record->lineStarts[line + 1].Get() : textLength;
			const int32_t end = next > start && text[next - 1] == '\r'
				? next - 1 : next;
			const int32_t selectedStart = std::max(selectionStart, start);
			const int32_t selectedEnd = std::min(selectionEnd, end);
			if (selectedStart >= selectedEnd)
				continue;

			const CGFloat baseline = contextHeight -
				(record->destRect.top.Get() + drawAscent + line * lineHeight);
			CGContextSetTextPosition(context, record->destRect.left.Get(), baseline);
			if (selectedStart > start)
				CGContextShowText(context,
					reinterpret_cast<const char*>(text + start),
					selectedStart - start);
			const CGPoint selectionOrigin = CGContextGetTextPosition(context);
			CGContextShowText(context,
				reinterpret_cast<const char*>(text + selectedStart),
				selectedEnd - selectedStart);
			const CGPoint selectionFinish = CGContextGetTextPosition(context);
			const CGFloat highlightBottom = baseline -
				std::max(0, lineHeight - fontAscent);
			const CGFloat highlightHeight = std::max(1, lineHeight);
			CGContextSetRGBFillColor(context,
				active ? 0.0 : 0.65, active ? 0.2 : 0.65,
				active ? 0.8 : 0.65, 1);
			CGContextFillRect(context, CGRectMake(selectionOrigin.x,
				highlightBottom,
				std::max<CGFloat>(1, selectionFinish.x - selectionOrigin.x),
				highlightHeight));
			CGContextSetRGBFillColor(context,
				active ? 1 : textForegroundRed,
				active ? 1 : textForegroundGreen,
				active ? 1 : textForegroundBlue, 1);
			CGContextSetTextPosition(context, selectionOrigin.x, baseline);
			CGContextShowText(context,
				reinterpret_cast<const char*>(text + selectedStart),
				selectedEnd - selectedStart);
			CGContextSetRGBFillColor(context, textForegroundRed,
				textForegroundGreen, textForegroundBlue, 1);
		}
	}
	if (record->active.Get() != 0 && record->caretState.Get() != 0 &&
			selectionStart == record->selEnd.Get() &&
			selectionStart >= 0 && selectionStart <= textLength) {
		for (int32_t line = 0; line < lineCount; ++line) {
			const int32_t start = record->lineStarts[line].Get();
			const int32_t next = line + 1 < lineCount
				? record->lineStarts[line + 1].Get() : textLength;
			const int32_t end = next > start && text[next - 1] == '\r'
				? next - 1 : next;
			if (selectionStart < start || selectionStart > end)
				continue;

			const CGFloat baseline = contextHeight -
				(record->destRect.top.Get() + drawAscent + line * lineHeight);
			CGContextSetTextPosition(context, record->destRect.left.Get(), baseline);
			if (selectionStart > start)
				CGContextShowText(context,
					reinterpret_cast<const char*>(text + start),
					selectionStart - start);
			const CGPoint caret = CGContextGetTextPosition(context);
			CGContextSetRGBStrokeColor(context, textForegroundRed,
				textForegroundGreen, textForegroundBlue, 1);
			CGContextSetLineWidth(context, 1);
			CGContextBeginPath(context);
			CGContextMoveToPoint(context, caret.x,
				baseline - std::max(0, lineHeight - fontAscent));
			CGContextAddLineToPoint(context, caret.x,
				baseline + std::max(1, fontAscent));
			CGContextStrokePath(context);
			break;
		}
	}
	CGContextRestoreGState(context);
	CGContextFlush(context);
	const uint32_t key = globals->allocator.ToIntPtr(&port);
	if (!globals->grafPorts.UpdateRegion(port, drawingBounds))
		globals->ipc().PerformAction<void>(
			InterfaceLib::IPCMessage::SetDirtyRect, key, drawingBounds);
	globals->grafPorts.SetCurrentPort(previousPort);
}]=]
    classix_textedit_text "${classix_textedit_text}")
  classix_replace(
    "const CGRect drawingBounds = CGRectIntersection(viewBounds, updateBounds);"
    "// Glyph antialiasing can extend one pixel above the guest update rect.\n\tif (updateBounds.size.height > 0)\n\t\tupdateBounds.size.height += 1;\n\tconst CGRect drawingBounds = CGRectIntersection(viewBounds, updateBounds);"
    classix_textedit_text "${classix_textedit_text}")
  classix_replace(
    "// Glyph antialiasing can extend one pixel above the guest update rect.\n\tif (updateBounds.size.height > 0)\n\t\tupdateBounds.size.height += 1;\n\t// Glyph antialiasing can extend one pixel above the guest update rect.\n\tif (updateBounds.size.height > 0)\n\t\tupdateBounds.size.height += 1;\n\tconst CGRect drawingBounds = CGRectIntersection(viewBounds, updateBounds);"
    "// Glyph antialiasing can extend one pixel above the guest update rect.\n\tif (updateBounds.size.height > 0)\n\t\tupdateBounds.size.height += 1;\n\tconst CGRect drawingBounds = CGRectIntersection(viewBounds, updateBounds);"
    classix_textedit_text "${classix_textedit_text}")
  file(WRITE ${classix_textedit_cpp} "${classix_textedit_text}")
  set(classix_folders_cpp "${classix_compat_dir}/InterfaceLib/Folders.cpp")
  file(READ ${classix_folders_cpp} classix_folders_text)
  classix_replace( "#include \"Prototypes.h\""
    "#include \"Prototypes.h\"\n#include \"InterfaceLib.h\""
    classix_folders_text "${classix_folders_text}")
  classix_replace(
    "void InterfaceLib_FindFolder(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_FindFolder(InterfaceLib::Globals* globals, MachineState* state)
{
    	// The current Classix filesystem exposes one guest volume and root directory.
	if (state->r6 != 0)
		globals->allocator.ToPointer<Common::SInt16>(state->r6)->Set(-100);
	if (state->r7 != 0)
		globals->allocator.ToPointer<Common::SInt32>(state->r7)->Set(2);
	state->r3 = 0;
}]=]
    classix_folders_text "${classix_folders_text}")
  file(WRITE ${classix_folders_cpp} "${classix_folders_text}")
  set(classix_number_formatting_cpp
    "${classix_compat_dir}/InterfaceLib/NumberFormatting.cpp")
  file(READ ${classix_number_formatting_cpp} classix_number_formatting_text)
  classix_replace( "#include \"Prototypes.h\""
    "#include \"Prototypes.h\"\n#include \"InterfaceLib.h\"\n#include <array>\n#include <cstring>\n#include <stdexcept>\n#include <string>"
    classix_number_formatting_text "${classix_number_formatting_text}")
  classix_replace(
    "void InterfaceLib_NumToString(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_NumToString(InterfaceLib::Globals* globals, MachineState* state)
{
	if (state->r4 == 0)
		throw std::invalid_argument("NumToString requires an output string");

	const std::string number = std::to_string(static_cast<int32_t>(state->r3));
	uint8_t* output = globals->allocator.ToPointer<uint8_t>(state->r4);
	output[0] = static_cast<uint8_t>(number.size());
	std::memcpy(output + 1, number.data(), number.size());
}]=]
    classix_number_formatting_text "${classix_number_formatting_text}")
  classix_replace(
    "void InterfaceLib_StringToNum(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_StringToNum(InterfaceLib::Globals* globals, MachineState* state)
{
	auto& allocator = globals->allocator;
	std::array<uint8_t, 256> input{};
	if (!allocator.ReadGuestMemory(state->r3, input.data(), 1))
		throw std::runtime_error("Invalid StringToNum input");
	const size_t length = input[0];
	if (!allocator.ReadGuestMemory(state->r3, input.data(), length + 1))
		throw std::runtime_error("Invalid StringToNum input");

	// Inside Macintosh, Text: StringToNum uses each character's low nibble
	// and wraps the 32-bit result, with an optional leading sign.
	size_t index = 1;
	const bool negative = length && input[index] == '-';
	if (length && (input[index] == '-' || input[index] == '+')) ++index;
	uint32_t value = 0;
	for (; index <= length; ++index)
		value = value * 10u + (input[index] & 0x0fu);
	if (negative) value = 0u - value;
	const uint8_t output[] = {static_cast<uint8_t>(value >> 24),
		static_cast<uint8_t>(value >> 16), static_cast<uint8_t>(value >> 8),
		static_cast<uint8_t>(value)};
	if (!allocator.WriteGuestMemory(state->r4, output, sizeof(output)))
		throw std::runtime_error("Invalid StringToNum output");
}]=]
    classix_number_formatting_text "${classix_number_formatting_text}")
  if(NOT classix_number_formatting_text MATCHES "Invalid StringToNum output")
    message(FATAL_ERROR "Could not patch Classix StringToNum")
  endif()
  file(WRITE ${classix_number_formatting_cpp} "${classix_number_formatting_text}")
  set(classix_osutils_cpp "${classix_compat_dir}/InterfaceLib/OSUtils.cpp")
  file(READ ${classix_osutils_cpp} classix_osutils_text)
  classix_replace( "#include \"NotImplementedException.h\""
    "#include \"NotImplementedException.h\"\n#include \"kernel/classix_delay.h\"\n#include \"kernel/classix_sound.h\"\n#include <chrono>\n#include <stdexcept>\n#include <thread>\nvoid InterfaceLib_ServiceVBLTasks(InterfaceLib::Globals*, MachineState*);"
    classix_osutils_text "${classix_osutils_text}")
  classix_replace(
    "void InterfaceLib_Delay(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_Delay(InterfaceLib::Globals* globals, MachineState* state)
{
	const uint32_t output = state->r4;
	if (output == 0 || output > UINT32_MAX - 3 ||
			!globals->allocator.IsGuestMemoryAccessible(output, 4))
		throw std::invalid_argument("Delay requires a writable finalTicks pointer");
	const uint32_t requested = state->r3;
	auto readTicks = [&] {
		MachineState tickState{};
		InterfaceLib_TickCount(globals, &tickState);
		return static_cast<uint32_t>(tickState.r3);
	};
	const uint32_t finalTicks = classix_delay_ticks(requested, readTicks, [&] {
		classix_service_mixed_mode_vbl(globals, state);
		classix_service_double_buffer(globals, state);
		InterfaceLib_ServiceVBLTasks(globals, state);
		if (globals->uiChannel)
			globals->ipc().PerformAction<void>(IPCMessage::RefreshWindows);
	}, [] {
		std::this_thread::sleep_for(std::chrono::milliseconds(16));
	});
	const uint8_t bytes[] = {static_cast<uint8_t>(finalTicks >> 24),
		static_cast<uint8_t>(finalTicks >> 16),
		static_cast<uint8_t>(finalTicks >> 8), static_cast<uint8_t>(finalTicks)};
	if (!globals->allocator.WriteGuestMemory(output, bytes, sizeof(bytes)))
		throw std::runtime_error("Delay finalTicks pointer became invalid");
}]=]
    classix_osutils_text "${classix_osutils_text}")
  classix_replace(
    "void InterfaceLib_TickCount(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_TickCount(InterfaceLib::Globals*, MachineState* state)
{
	static const auto start = std::chrono::steady_clock::now();
	const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
		std::chrono::steady_clock::now() - start).count();
	state->r3 = static_cast<uint32_t>(static_cast<uint64_t>(elapsed) * 60 / 1000);
}]=]
    classix_osutils_text "${classix_osutils_text}")
  if(NOT classix_osutils_text MATCHES "classix_delay_ticks\\(requested")
    message(FATAL_ERROR "Could not patch Classix Delay")
  endif()
  file(WRITE ${classix_osutils_cpp} "${classix_osutils_text}")
  set(classix_palettes_cpp "${classix_compat_dir}/InterfaceLib/Palettes.cpp")
  file(READ ${classix_palettes_cpp} classix_palettes_text)
  classix_replace(
    "void InterfaceLib_HasDepth(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_HasDepth(InterfaceLib::Globals* globals, MachineState* state)
{
	state->r3 = state->r3 == globals->mainDeviceHandle && state->r4 == 8 ? 1 : 0;
}]=]
    classix_palettes_text "${classix_palettes_text}")
  classix_replace(
    "void InterfaceLib_GetNewPalette(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_GetNewPalette(InterfaceLib::Globals* globals, MachineState* state)
{
	auto* resource = globals->resources().GetRawResource(
		"pltt", static_cast<uint16_t>(state->r3));
	state->r3 = resource == nullptr ? 0 : globals->allocator.ToIntPtr(&resource->handle());
}]=]
    classix_palettes_text "${classix_palettes_text}")
  classix_replace(
    "void InterfaceLib_Palette2CTab(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tconst InterfaceLib::Palette* palette = globals->allocator.ToPointer<InterfaceLib::Palette>(state->r3);\n\tconst Common::UInt32& cTabPtr = *globals->allocator.ToPointer<Common::UInt32>(state->r4);\n\tInterfaceLib::ColorTable* cTab = globals->allocator.ToPointer<InterfaceLib::ColorTable>(cTabPtr);\n\tcTab->count = palette->pmEntries;\n\t\n\tfor (int16_t i = 0; i < palette->pmEntries; i++)\n\t{\n\t\tconst InterfaceLib::ColorInfo& input = palette->pmInfo[i];\n\t\tInterfaceLib::ColorSpec& output = cTab->table[i];\n\t\toutput.value = i;\n\t\toutput.rgb = input.ciRGB;\n\t}\n}"
    [=[void InterfaceLib_Palette2CTab(InterfaceLib::Globals* globals, MachineState* state)
{
	if (state->r3 == 0 || state->r4 == 0)
		throw std::invalid_argument("Palette2CTab requires palette and color table handles");

	const uint32_t paletteAddress =
		globals->allocator.ToPointer<Common::UInt32>(state->r3)->Get();
	const uint32_t colorTableAddress =
		globals->allocator.ToPointer<Common::UInt32>(state->r4)->Get();
	const auto paletteDetails = globals->allocator.GetDetails(paletteAddress);
	const auto colorTableDetails = globals->allocator.GetDetails(colorTableAddress);
	if (!paletteDetails || !colorTableDetails)
		throw std::invalid_argument("Palette2CTab received an invalid handle");

	const uint32_t paletteOffset = globals->allocator.GetAllocationOffset(paletteAddress);
	const uint32_t colorTableOffset = globals->allocator.GetAllocationOffset(colorTableAddress);
	if (paletteOffset > paletteDetails->Size() ||
			paletteDetails->Size() - paletteOffset < sizeof(InterfaceLib::Palette))
		throw std::invalid_argument("Palette2CTab received an incomplete palette");

	const InterfaceLib::Palette& palette =
		*globals->allocator.ToPointer<InterfaceLib::Palette>(paletteAddress);
	const int16_t entries = palette.pmEntries;
	if (entries < 0)
		throw std::invalid_argument("Palette2CTab received a negative entry count");

	const size_t paletteSize = sizeof(InterfaceLib::Palette) +
		static_cast<size_t>(entries) * sizeof(InterfaceLib::ColorInfo);
	const size_t colorTableSize = sizeof(InterfaceLib::ColorTable) +
		static_cast<size_t>(entries) * sizeof(InterfaceLib::ColorSpec);
	if (paletteSize > paletteDetails->Size() - paletteOffset)
		throw std::invalid_argument("Palette2CTab palette data is truncated");
	if (colorTableOffset > colorTableDetails->Size() ||
			colorTableSize > colorTableDetails->Size() - colorTableOffset)
		throw std::length_error("Palette2CTab color table has insufficient capacity");

	InterfaceLib::ColorTable& colorTable =
		*globals->allocator.ToPointer<InterfaceLib::ColorTable>(colorTableAddress);
	colorTable.count = static_cast<int16_t>(entries - 1);
	for (int16_t i = 0; i < entries; ++i) {
		const InterfaceLib::ColorInfo& input = palette.pmInfo[i];
		InterfaceLib::ColorSpec& output = colorTable.table[i];
		output.value = i;
		output.rgb = input.ciRGB;
	}
}]=]
    classix_palettes_text "${classix_palettes_text}")
  classix_replace(
    "void InterfaceLib_SetPalette(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_SetPalette(InterfaceLib::Globals* globals, MachineState* state)
{
	if (state->r4 == 0)
		throw std::invalid_argument("SetPalette requires a PaletteHandle");
	const uint32_t paletteAddress =
		globals->allocator.ToPointer<Common::UInt32>(state->r4)->Get();
	const InterfaceLib::Palette& palette =
		*globals->allocator.ToPointer<InterfaceLib::Palette>(paletteAddress);
	InterfaceLib::UGrafPort& port = state->r3 == 0 || state->r3 == 0xffffffff
		? globals->grafPorts.GetCurrentPort()
		: *globals->allocator.ToPointer<InterfaceLib::UGrafPort>(state->r3);
	globals->grafPorts.SetGrafPortPalette(port, palette);
}]=]
    classix_palettes_text "${classix_palettes_text}")
  classix_replace( "#include <CoreGraphics/CoreGraphics.h>"
    "#include <CoreGraphics/CoreGraphics.h>\n#include <stdexcept>"
    classix_palettes_text "${classix_palettes_text}")
  classix_replace(
    [=[	InterfaceLib::UGrafPort& port = state->r3 == 0 || state->r3 == 0xffffffff
		? globals->grafPorts.GetCurrentPort()
		: *globals->allocator.ToPointer<InterfaceLib::UGrafPort>(state->r3);]=]
    [=[	if (state->r3 == 0xffffffff) {
		auto& destination = globals->grafPorts.GetDefaultPalette();
		const auto sourceDetails = globals->allocator.GetDetails(paletteAddress);
		const auto destinationDetails = globals->allocator.GetDetails(
			globals->allocator.ToIntPtr(&destination));
		if (!sourceDetails || !destinationDetails)
			throw std::invalid_argument("SetPalette received an invalid default palette");
		const size_t offset = globals->allocator.GetAllocationOffset(paletteAddress);
		if (offset > sourceDetails->Size() ||
				sizeof(InterfaceLib::Palette) > sourceDetails->Size() - offset)
			throw std::invalid_argument("SetPalette received a truncated default palette");
		const int entries = palette.pmEntries.Get();
		if (entries < 0)
			throw std::invalid_argument("SetPalette received a negative palette size");
		const size_t size = sizeof(InterfaceLib::Palette) +
			static_cast<size_t>(entries) * sizeof(InterfaceLib::ColorInfo);
		if (size > sourceDetails->Size() - offset ||
				size > destinationDetails->Size())
			throw std::invalid_argument("SetPalette default palette exceeds its allocation");
		PPCVM::MachineState deviceState{};
		InterfaceLib_GetMainDevice(globals, &deviceState);
		std::memmove(&destination, &palette, size);
		return;
	}
	InterfaceLib::UGrafPort& port = state->r3 == 0
		? globals->grafPorts.GetCurrentPort()
		: *globals->allocator.ToPointer<InterfaceLib::UGrafPort>(state->r3);]=]
    classix_palettes_text "${classix_palettes_text}")
  classix_replace( "if (colorIndex >= table->count)"
    "if (colorIndex < 0 || colorIndex > table->count)"
    classix_palettes_text "${classix_palettes_text}")
  file(WRITE ${classix_palettes_cpp} "${classix_palettes_text}")
  set(classix_events_cpp "${classix_compat_dir}/InterfaceLib/Events.cpp")
  file(READ ${classix_events_cpp} classix_events_text)
  classix_replace(
    "void InterfaceLib_PostEvent(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_PostEvent(InterfaceLib::Globals* globals, MachineState* state)
{
	const uint16_t kind = static_cast<uint16_t>(state->r3);
	if (kind == 0 || kind > 15) {
		state->r3 = static_cast<uint32_t>(-50);
		return;
	}
	globals->ipc().PerformAction<void>(IPCMessage::PostEvent, kind, state->r4);
	state->r3 = 0;
}]=]
    classix_events_text "${classix_events_text}")
  if(NOT classix_events_text MATCHES "IPCMessage::PostEvent")
    message(FATAL_ERROR "Could not patch Classix PostEvent")
  endif()
  classix_replace(
    "#include \"NotImplementedException.h\""
    "#include \"NotImplementedException.h\"\n#include \"kernel/classix_sound.h\"\n#include <cstdio>\n#include <cstdlib>\n#include <cstring>\n#include <stdexcept>\nvoid InterfaceLib_ServiceVBLTasks(InterfaceLib::Globals* globals, MachineState* state);\nbool InterfaceLib_HasVBLTasks(InterfaceLib::Globals* globals);"
    classix_events_text "${classix_events_text}")
  classix_replace(
    "void InterfaceLib_GetKeys(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_GetKeys(InterfaceLib::Globals* globals, MachineState* state)
{
	if (state->r3 == 0)
		throw std::invalid_argument("GetKeys requires a KeyMap output pointer");
	std::memset(globals->allocator.ToPointer<uint8_t>(state->r3), 0, 16);
}]=]
    classix_events_text "${classix_events_text}")
  if(NOT classix_events_text MATCHES "IPCMessage::GetKeyMap")
    classix_replace( "#include <cstring>" "#include <cstring>\n#include <array>"
      classix_events_text "${classix_events_text}")
    classix_replace(
      [=[	if (state->r3 == 0)
		throw std::invalid_argument("GetKeys requires a KeyMap output pointer");
	std::memset(globals->allocator.ToPointer<uint8_t>(state->r3), 0, 16);]=]
      [=[	if (!globals->allocator.IsGuestMemoryAccessible(state->r3, 16))
		throw std::invalid_argument("GetKeys requires an accessible KeyMap output");
	const auto keys = globals->ipc().PerformAction<std::array<uint8_t, 16>>(
		IPCMessage::GetKeyMap);
	std::memcpy(globals->allocator.ToPointer<uint8_t>(state->r3), keys.data(), keys.size());]=]
      classix_events_text "${classix_events_text}")
  endif()
  if(NOT classix_events_text MATCHES "IPCMessage::GetKeyMap")
    message(FATAL_ERROR "Could not connect Classix GetKeys to host keyboard state")
  endif()
  if(NOT classix_events_text MATCHES "GetKeys requires an initialized window server")
    classix_replace(
      "\tconst auto keys = globals->ipc().PerformAction<std::array<uint8_t, 16>>("
      "\tif (!globals->uiChannel)\n\t\tthrow std::runtime_error(\"GetKeys requires an initialized window server\");\n\tconst auto keys = globals->ipc().PerformAction<std::array<uint8_t, 16>>("
      classix_events_text "${classix_events_text}")
  endif()
  classix_replace(
    "\t\tthrow std::runtime_error(\"GetKeys requires an initialized window server\");\n\tconst auto keys"
    "\t\tthrow std::runtime_error(\"GetKeys requires an initialized window server\");\n\tclassix_publish_window_pixels(globals);\n\tconst auto keys"
    classix_events_text "${classix_events_text}")
  classix_replace(
    "void InterfaceLib_GetMouse(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_GetMouse(InterfaceLib::Globals* globals, MachineState* state)
{
	if (state->r3 == 0)
		throw std::invalid_argument("GetMouse requires a point output pointer");

	MacRegion empty;
	empty.rgnSize = 10;
	empty.rgnBBox.top = 0;
	empty.rgnBBox.left = 0;
	empty.rgnBBox.right = 0;
	empty.rgnBBox.bottom = 0;
	const EventRecord event = globals->ipc().PerformAction<EventRecord>(
		IPCMessage::PeekNextEvent, EventMask::noEvent, 0, empty);
	*globals->allocator.ToPointer<Point>(state->r3) = event.where;
	InterfaceLib_GlobalToLocal(globals, state);
}]=]
    classix_events_text "${classix_events_text}")
  classix_replace(
    "void InterfaceLib_StillDown(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_StillDown(InterfaceLib::Globals* globals, MachineState* state)
{
	InterfaceLib_Button(globals, state);
}]=]
    classix_events_text "${classix_events_text}")
  classix_replace(
    "void InterfaceLib_EventAvail(InterfaceLib::Globals* globals, MachineState* state)\n{\n\t// same as GetNextEvent, but without discarding the event if it's matched, and without a timeout\n\tglobals->ipc().PerformAction<void>(IPCMessage::RefreshWindows);\n\t\n\tEventMask mask = static_cast<EventMask>(state->r3);\n\tMacRegion empty;\n\tempty.rgnSize = 10;\n\tempty.rgnBBox.top = 0;\n\tempty.rgnBBox.left = 0;\n\tempty.rgnBBox.right = 0;\n\tempty.rgnBBox.bottom = 0;\n\t\n\tEventRecord nextEvent = globals->ipc().PerformAction<EventRecord>(IPCMessage::PeekNextEvent, mask, 0, empty);\n\t\n\t*globals->allocator.ToPointer<EventRecord>(state->r4) = nextEvent;\n\tstate->r3 = nextEvent.what != 0;\n}"
    [=[void InterfaceLib_EventAvail(InterfaceLib::Globals* globals, MachineState* state)
{
	globals->ipc().PerformAction<void>(IPCMessage::RefreshWindows);
	classix_service_mixed_mode_vbl(globals);
	InterfaceLib_ServiceVBLTasks(globals, state);

	EventMask mask = static_cast<EventMask>(state->r3);
	MacRegion empty;
	empty.rgnSize = 10;
	empty.rgnBBox.top = 0;
	empty.rgnBBox.left = 0;
	empty.rgnBBox.right = 0;
	empty.rgnBBox.bottom = 0;

	EventRecord nextEvent = globals->ipc().PerformAction<EventRecord>(
		IPCMessage::PeekNextEvent, mask, 0, empty);
	*globals->allocator.ToPointer<EventRecord>(state->r4) = nextEvent;
	state->r3 = nextEvent.what != 0;
	classix_service_mixed_mode_vbl(globals);
	InterfaceLib_ServiceVBLTasks(globals, state);
}]=]
    classix_events_text "${classix_events_text}")
  classix_replace(
    "void InterfaceLib_GetNextEvent(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tglobals->ipc().PerformAction<void>(IPCMessage::RefreshWindows);\n\t\n\tEventMask mask = static_cast<EventMask>(state->r3);\n\tuint32_t timeout = 0xffffffff;\n\t\n\tMacRegion empty;\n\tempty.rgnSize = 10;\n\tempty.rgnBBox.top = 0;\n\tempty.rgnBBox.left = 0;\n\tempty.rgnBBox.right = 0;\n\tempty.rgnBBox.bottom = 0;\n\t\n\tEventRecord nextEvent = globals->ipc().PerformAction<EventRecord>(IPCMessage::PeekNextEvent, mask, timeout, empty);\n\tglobals->ipc().PerformAction<void>(IPCMessage::DequeueNextEvent, mask);\n\t\n\t*globals->allocator.ToPointer<EventRecord>(state->r4) = nextEvent;\n\tstate->r3 = nextEvent.what != 0;\n}"
    [=[void InterfaceLib_GetNextEvent(InterfaceLib::Globals* globals, MachineState* state)
{
	globals->ipc().PerformAction<void>(IPCMessage::RefreshWindows);
	classix_service_mixed_mode_vbl(globals);
	InterfaceLib_ServiceVBLTasks(globals, state);

	EventMask mask = static_cast<EventMask>(state->r3);
	uint32_t timeout = 0xffffffff;
	if (classix_mixed_mode_vbl_active(globals) ||
			InterfaceLib_HasVBLTasks(globals))
		timeout = 1;

	MacRegion empty;
	empty.rgnSize = 10;
	empty.rgnBBox.top = 0;
	empty.rgnBBox.left = 0;
	empty.rgnBBox.right = 0;
	empty.rgnBBox.bottom = 0;

	EventRecord nextEvent = globals->ipc().PerformAction<EventRecord>(
		IPCMessage::PeekNextEvent, mask, timeout, empty);
	globals->ipc().PerformAction<void>(IPCMessage::DequeueNextEvent, mask);
	*globals->allocator.ToPointer<EventRecord>(state->r4) = nextEvent;
	state->r3 = nextEvent.what != 0;
	classix_service_mixed_mode_vbl(globals);
	InterfaceLib_ServiceVBLTasks(globals, state);
}]=]
    classix_events_text "${classix_events_text}")
  classix_replace(
    "void InterfaceLib_SystemTask(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tglobals->ipc().PerformAction<void>(IPCMessage::RefreshWindows);\n}"
    [=[void InterfaceLib_SystemTask(InterfaceLib::Globals* globals, MachineState* state)
{
	classix_service_mixed_mode_vbl(globals);
	InterfaceLib_ServiceVBLTasks(globals, state);
	globals->ipc().PerformAction<void>(IPCMessage::RefreshWindows);
}]=]
    classix_events_text "${classix_events_text}")
  classix_replace(
    "void InterfaceLib_WaitNextEvent(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tglobals->ipc().PerformAction<void>(IPCMessage::RefreshWindows);\n\t\n\tMacRegion emptyRegion;\n\temptyRegion.rgnSize = 10;\n\t\n\tEventMask mask = static_cast<EventMask>(state->r3);\n\tuint32_t ticksTimeout = state->r5; // tick = 1/60s\n\tMacRegion* region;\n\tif (state->r6 != 0)\n\t{\n\t\tCommon::UInt32* regionHandle = globals->allocator.ToPointer<Common::UInt32>(state->r6);\n\t\tregion = globals->allocator.ToPointer<MacRegion>(*regionHandle);\n\t}\n\telse\n\t{\n\t\tregion = &emptyRegion;\n\t}\n\t\n\tEventRecord nextEvent = globals->ipc().PerformAction<EventRecord>(IPCMessage::PeekNextEvent, mask, ticksTimeout, *region);\n\tglobals->ipc().PerformAction<void>(IPCMessage::DequeueNextEvent, mask);\n\t*globals->allocator.ToPointer<EventRecord>(state->r4) = nextEvent;\n\t\n\tstate->r3 = nextEvent.what != 0;\n}"
    [=[void InterfaceLib_WaitNextEvent(InterfaceLib::Globals* globals, MachineState* state)
{
	classix_service_mixed_mode_vbl(globals);
	InterfaceLib_ServiceVBLTasks(globals, state);
	globals->ipc().PerformAction<void>(IPCMessage::RefreshWindows);

	MacRegion emptyRegion;
	emptyRegion.rgnSize = 10;

	EventMask mask = static_cast<EventMask>(state->r3);
	uint32_t ticksTimeout = state->r5;
	if ((classix_mixed_mode_vbl_active(globals) ||
			InterfaceLib_HasVBLTasks(globals) ||
			classix_double_buffer_active(globals)) && ticksTimeout > 1)
		ticksTimeout = 1;
	MacRegion* region;
	if (state->r6 != 0)
	{
		Common::UInt32* regionHandle = globals->allocator.ToPointer<Common::UInt32>(state->r6);
		region = globals->allocator.ToPointer<MacRegion>(*regionHandle);
	}
	else
	{
		region = &emptyRegion;
	}

	EventRecord nextEvent = globals->ipc().PerformAction<EventRecord>(
		IPCMessage::PeekNextEvent, mask, ticksTimeout, *region);
	globals->ipc().PerformAction<void>(IPCMessage::DequeueNextEvent, mask);
	*globals->allocator.ToPointer<EventRecord>(state->r4) = nextEvent;
	state->r3 = nextEvent.what != 0;
	classix_service_mixed_mode_vbl(globals);
	InterfaceLib_ServiceVBLTasks(globals, state);
}]=]
    classix_events_text "${classix_events_text}")
  classix_replace(
    "classix_service_mixed_mode_vbl(globals);"
    "classix_service_mixed_mode_vbl(globals, state);\n\tclassix_service_double_buffer(globals, state);"
    classix_events_text "${classix_events_text}" 7)
  if(NOT classix_events_text MATCHES "classix_service_mixed_mode_vbl" OR
     NOT classix_events_text MATCHES "classix_service_mixed_mode_vbl\\(globals, state\\)" OR
     NOT classix_events_text MATCHES "ticksTimeout > 1" OR
     NOT classix_events_text MATCHES "InterfaceLib_ServiceVBLTasks" OR
     NOT classix_events_text MATCHES "InterfaceLib_HasVBLTasks")
    message(FATAL_ERROR "Could not patch Classix event-loop VBL servicing")
  endif()
  classix_replace(
    "EventRecord nextEvent = globals->ipc().PerformAction<EventRecord>(\n\t\tIPCMessage::PeekNextEvent, mask, timeout, empty);"
    [=[EventRecord nextEvent = globals->ipc().PerformAction<EventRecord>(IPCMessage::PeekNextEvent, mask, timeout, empty);
	const char* traceDrawing = std::getenv("COCAINE_CLASSIX_TRACE_DRAWING");
	if (traceDrawing != nullptr && *traceDrawing != '\0') {
		static bool tracedNullEvent = false;
		if (nextEvent.what.Get() != static_cast<uint16_t>(EventCode::nullEvent)) {
			std::fprintf(stderr,
				"GET_NEXT_EVENT what=%u message=0x%08x caller=0x%08x mask=0x%04x\n",
				static_cast<unsigned int>(nextEvent.what.Get()),
				static_cast<unsigned int>(nextEvent.message.Get()),
				static_cast<unsigned int>(state->lr),
				static_cast<unsigned int>(mask));
		} else if (!tracedNullEvent) {
			std::fprintf(stderr,
				"GET_NEXT_EVENT what=0 caller=0x%08x mask=0x%04x (first null event)\n",
				static_cast<unsigned int>(state->lr),
				static_cast<unsigned int>(mask));
			tracedNullEvent = true;
		}
	}]=]
    classix_events_text "${classix_events_text}")
  if(NOT classix_events_text MATCHES "GET_NEXT_EVENT" OR
     NOT classix_events_text MATCHES "first null event")
    message(FATAL_ERROR "Could not patch Classix GetNextEvent diagnostics")
  endif()
  if(NOT classix_events_text MATCHES "classix_get_next_event\\(")
    classix_replace(
      "#include \"kernel/classix_sound.h\""
      "#include \"kernel/classix_sound.h\"\n#include \"kernel/classix_events.h\""
      classix_events_text "${classix_events_text}")
    classix_replace(
      [=[	uint32_t timeout = 0xffffffff;
	if (classix_mixed_mode_vbl_active(globals) ||
			InterfaceLib_HasVBLTasks(globals))
		timeout = 1;

]=]
      "" classix_events_text "${classix_events_text}")
    classix_replace(
      [=[EventRecord nextEvent = globals->ipc().PerformAction<EventRecord>(IPCMessage::PeekNextEvent, mask, timeout, empty);]=]
      [=[EventRecord nextEvent = classix_get_next_event(
		[&](uint32_t timeout) {
			return globals->ipc().PerformAction<EventRecord>(
				IPCMessage::PeekNextEvent, mask, timeout, empty);
		},
		[&] { globals->ipc().PerformAction<void>(IPCMessage::DequeueNextEvent, mask); });]=]
      classix_events_text "${classix_events_text}")
    classix_replace(
      [=[EventRecord nextEvent = globals->ipc().PerformAction<EventRecord>(
		IPCMessage::PeekNextEvent, mask, ticksTimeout, *region);
	globals->ipc().PerformAction<void>(IPCMessage::DequeueNextEvent, mask);]=]
      [=[EventRecord nextEvent = classix_poll_event(
		[&](uint32_t timeout) {
			return globals->ipc().PerformAction<EventRecord>(
				IPCMessage::PeekNextEvent, mask, timeout, *region);
		},
		[&] { globals->ipc().PerformAction<void>(IPCMessage::DequeueNextEvent, mask); },
		ticksTimeout);]=]
      classix_events_text "${classix_events_text}")
    classix_replace(
      [=[	}
	globals->ipc().PerformAction<void>(IPCMessage::DequeueNextEvent, mask);
	*globals->allocator.ToPointer<EventRecord>(state->r4) = nextEvent;]=]
      [=[	}
	*globals->allocator.ToPointer<EventRecord>(state->r4) = nextEvent;]=]
      classix_events_text "${classix_events_text}")
    if(NOT classix_events_text MATCHES "classix_get_next_event\\(" OR
       NOT classix_events_text MATCHES "classix_poll_event\\(" OR
       classix_events_text MATCHES "timeout = 0xffffffff")
      message(FATAL_ERROR "Could not patch Classix event polling")
    endif()
  endif()
  if(NOT classix_events_text MATCHES "#include \"kernel/classix_screen_pixels.h\"")
    classix_replace( "#include \"InterfaceLib.h\""
      "#include \"InterfaceLib.h\"\n#include \"kernel/classix_screen_pixels.h\""
      classix_events_text "${classix_events_text}")
  endif()
  foreach(classix_pixel_event IN ITEMS Button EventAvail GetNextEvent WaitNextEvent SystemTask)
    string(FIND "${classix_events_text}"
      "void InterfaceLib_${classix_pixel_event}(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tclassix_publish_window_pixels(globals);"
      classix_pixel_event_marker)
    string(FIND "${classix_events_text}"
      "void InterfaceLib_${classix_pixel_event}(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tclassix_sync_menu_visibility(globals);\n\tclassix_publish_window_pixels(globals);"
      classix_pixel_event_with_menu_marker)
    if(classix_pixel_event_marker EQUAL -1 AND classix_pixel_event_with_menu_marker EQUAL -1)
      classix_replace(
        "void InterfaceLib_${classix_pixel_event}(InterfaceLib::Globals* globals, MachineState* state)\n{"
        "void InterfaceLib_${classix_pixel_event}(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tclassix_publish_window_pixels(globals);"
        classix_events_text "${classix_events_text}")
    endif()
  endforeach()
  if(NOT classix_events_text MATCHES "classix_publish_window_pixels\\(globals\\)")
    message(FATAL_ERROR "Could not connect Classix event-loop screen pixel publication")
  endif()
  string(REPLACE "#include \"kernel/classix_menu_visibility.h\"\n" "" classix_events_text "${classix_events_text}")
  classix_replace("#include \"InterfaceLib.h\""
    "#include \"InterfaceLib.h\"\n#include \"kernel/classix_menu_visibility.h\""
    classix_events_text "${classix_events_text}")
  foreach(classix_menu_event IN ITEMS Button EventAvail GetNextEvent WaitNextEvent SystemTask)
    if(NOT classix_events_text MATCHES "void InterfaceLib_${classix_menu_event}\\(InterfaceLib::Globals\\* globals, MachineState\\* state\\)\n\\{\n\tclassix_sync_menu_visibility")
      classix_replace(
        "void InterfaceLib_${classix_menu_event}(InterfaceLib::Globals* globals, MachineState* state)\n{"
        "void InterfaceLib_${classix_menu_event}(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tclassix_sync_menu_visibility(globals);"
        classix_events_text "${classix_events_text}")
    endif()
  endforeach()
  file(WRITE ${classix_events_cpp} "${classix_events_text}")
