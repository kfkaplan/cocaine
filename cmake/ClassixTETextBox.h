#include "kernel/classix_copybits.h"

#include <set>
#include <tuple>

void InterfaceLib_TETextBox(InterfaceLib::Globals* globals, MachineState* state)
{
	const int32_t length = static_cast<int32_t>(state->r4);
	if (length < 0 || length > 32767)
		throw std::invalid_argument("TETextBox received an unsupported length");
	InterfaceLib::Rect box{};
	if (!globals->allocator.ReadGuestMemory(state->r5, &box, sizeof(box)))
		throw std::invalid_argument("TETextBox received an invalid rectangle");
	std::vector<uint8_t> text(static_cast<size_t>(length));
	if (length != 0 && !globals->allocator.ReadGuestMemory(state->r3, text.data(), text.size()))
		throw std::invalid_argument("TETextBox received invalid text");
	const int32_t left = box.left.Get(), top = box.top.Get();
	const int32_t right = box.right.Get(), bottom = box.bottom.Get();
	if (right <= left || bottom <= top)
		return;

	if (const char* trace = std::getenv("COCAINE_CLASSIX_TRACE_DRAWING");
			trace && *trace && *trace != '0') {
		auto& port = globals->grafPorts.GetCurrentPort();
		const uint16_t red = port.IsColor() ? port.color.rgbBgColor.red.Get() : 0;
		const uint16_t green = port.IsColor() ? port.color.rgbBgColor.green.Get() : 0;
		const uint16_t blue = port.IsColor() ? port.color.rgbBgColor.blue.Get() : 0;
		const uint32_t gray = port.IsColor() ? 0u : static_cast<uint32_t>(port.gray.bkColor.Get());
		static std::set<std::tuple<uint32_t, int32_t, int32_t, int32_t, int32_t,
		                           bool, uint16_t, uint16_t, uint16_t, uint32_t>> seen;
		if (seen.size() < 512 &&
				seen.emplace(state->lr, left, top, right, bottom, port.IsColor(),
				             red, green, blue, gray).second) {
			std::fprintf(stderr,
				"CLASSIX_TEXTBOX_TRACE port=0x%08x rect=(%d,%d,%d,%d) color=%d bg=%04x,%04x,%04x graybg=%08x fg=%04x,%04x,%04x pixpat=0x%08x caller=0x%08x\n",
				globals->allocator.ToIntPtr(&port), left, top, right, bottom,
				port.IsColor(), red, green, blue, gray,
				port.IsColor() ? port.color.rgbFgColor.red.Get() : 0,
				port.IsColor() ? port.color.rgbFgColor.green.Get() : 0,
				port.IsColor() ? port.color.rgbFgColor.blue.Get() : 0,
				port.IsColor() ? port.color.bkPixPat.Get() : 0, state->lr);
		}
	}

	// TETextBox erases the box to the background first. Both steps go through
	// the port drawing bridge so offscreen GWorlds get the pixels too.
	MachineState rectState = *state;
	rectState.r3 = state->r5;
	InterfaceLib_EraseRect(globals, &rectState);
	if (length == 0)
		return;
	ClassixPortDrawing bitmapDrawing(globals, &rectState, ClassixDrawingArea::RectInR3);
	auto& port = globals->grafPorts.GetCurrentPort();
	CGContextRef context = globals->grafPorts.ContextOfGrafPort(port);
	if (!context)
		throw std::runtime_error("TETextBox requires a graphics context");
	ClassixTERecord record{};
	record.destRect = box;
	record.txFont.Set(port.IsColor() ? port.color.txFont.Get() : port.gray.txFont.Get());
	record.txSize.Set(port.IsColor() ? port.color.txSize.Get() : port.gray.txSize.Get());
	const auto lines = ClassixLayoutTEText(globals, &record, text.data(), text.size());

	CFStringRef fontName = CFStringCreateWithCString(kCFAllocatorDefault,
		classix_text_font_name(record.txFont.Get()), kCFStringEncodingUTF8);
	if (!fontName)
		throw std::runtime_error("TETextBox could not create font name");
	CTFontRef font = CTFontCreateWithName(fontName,
		std::max<int16_t>(1, record.txSize.Get()), nullptr);
	CFRelease(fontName);
	if (!font)
		throw std::runtime_error("TETextBox could not create font");
	const int ascent = static_cast<int>(std::ceil(CTFontGetAscent(font)));
	const int lineHeight = std::max(1, ascent +
		static_cast<int>(std::ceil(CTFontGetDescent(font))) +
		static_cast<int>(std::ceil(CTFontGetLeading(font))));
	CFRelease(font);

	const CGFloat height = CGBitmapContextGetHeight(context);
	const CGRect bounds = CGRectMake(left, height - bottom, right - left, bottom - top);
	const CGRect dirty = CGRectIntersection(bounds, CGContextGetClipBoundingBox(context));
	if (CGRectIsNull(dirty) || CGRectIsEmpty(dirty))
		return;
	const CGPoint previousPosition = CGContextGetTextPosition(context);
	CGContextSaveGState(context);
	CGContextClipToRect(context, bounds);
	CGContextSelectFont(context, classix_text_font_name(record.txFont.Get()),
		std::max<int16_t>(1, record.txSize.Get()), kCGEncodingMacRoman);
	CGContextSetTextDrawingMode(context, kCGTextFill);
	if (port.IsColor()) {
		const auto& color = port.color.rgbFgColor;
		CGContextSetRGBFillColor(context, color.red / 65535.0,
			color.green / 65535.0, color.blue / 65535.0, 1);
	} else {
		const uint32_t color = static_cast<uint32_t>(port.gray.fgColor);
		CGContextSetRGBFillColor(context, ((color >> 16) & 255) / 255.0,
			((color >> 8) & 255) / 255.0, (color & 255) / 255.0, 1);
	}
	const int16_t alignment = static_cast<int16_t>(state->r6);
	for (size_t line = 0; line < lines.size(); ++line) {
		const size_t start = lines[line];
		const size_t next = line + 1 < lines.size() ? lines[line + 1] : text.size();
		const size_t end = next > start && text[next - 1] == '\r' ? next - 1 : next;
		const CGFloat baseline = height - (top + ascent + 1 + line * lineHeight);
		ClassixDrawTELine(context, text.data() + start, end - start,
			left, right, baseline, alignment);
	}
	CGContextRestoreGState(context);
	CGContextSetTextPosition(context, previousPosition.x, previousPosition.y);
	CGContextFlush(context);
	if (!globals->grafPorts.UpdateRegion(port, dirty))
		globals->ipc().PerformAction<void>(InterfaceLib::IPCMessage::SetDirtyRect,
			globals->allocator.ToIntPtr(&port), dirty);
}
