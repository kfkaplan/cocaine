# ClassixInterfaceQDText patches; included in Classix execution order.
  set(classix_quickdraw_text_cpp "${classix_compat_dir}/InterfaceLib/QuickdrawText.cpp")
  file(READ ${classix_quickdraw_text_cpp} classix_quickdraw_text_functions)
  classix_replace( "#include <CoreGraphics/CoreGraphics.h>"
    "#include <CoreGraphics/CoreGraphics.h>\n#include <cmath>\n#include <cstdio>\n#include <cstdlib>\n#include <stdexcept>\n#include <string>\n#include \"kernel/classix_text_font.h\""
    classix_quickdraw_text_functions "${classix_quickdraw_text_functions}")
  classix_replace( "CGPoint point = CGContextGetPathCurrentPoint(ctx);"
    "const CGFloat height = CGBitmapContextGetHeight(ctx);\n\tCGPoint point = CGPointMake(port.color.pnLoc.h, height - port.color.pnLoc.v);"
    classix_quickdraw_text_functions "${classix_quickdraw_text_functions}")
  classix_replace( "CGPoint endPoint = CGContextGetTextPosition(ctx);"
    "CGPoint endPoint = CGContextGetTextPosition(ctx);\n\tport.color.pnLoc.h = static_cast<int16_t>(std::lround(endPoint.x));"
    classix_quickdraw_text_functions "${classix_quickdraw_text_functions}")
  classix_replace(
    "CGRect dirtyRect = CGRectMake(point.x, point.y, endPoint.x - point.x, port.color.txSize);"
    "const int16_t textSize = std::max<int16_t>(1, port.IsColor() ? port.color.txSize : port.gray.txSize);\n\tCGRect dirtyRect = CGRectMake(point.x - textSize, point.y - textSize, endPoint.x - point.x + textSize * 2, textSize * 2);"
    classix_quickdraw_text_functions "${classix_quickdraw_text_functions}")
  classix_replace(
    "CGRect dirtyRect = CGRectMake(point.x, point.y - textSize, endPoint.x - point.x, textSize * 2);"
    "CGRect dirtyRect = CGRectMake(point.x - textSize, point.y - textSize, endPoint.x - point.x + textSize * 2, textSize * 2);"
    classix_quickdraw_text_functions "${classix_quickdraw_text_functions}")
  if(NOT classix_quickdraw_text_functions MATCHES "#include <algorithm>")
    classix_replace( "#include <cmath>"
      "#include <algorithm>\n#include <cmath>"
      classix_quickdraw_text_functions "${classix_quickdraw_text_functions}")
  endif()
  classix_replace(
    "std::string text = PascalStringToCPPString(pascalText);"
    [=[std::string text = PascalStringToCPPString(pascalText);
	const char* trace = std::getenv("COCAINE_CLASSIX_TRACE_DRAWING");
	if (trace != nullptr && *trace != '\0' && *trace != '0') {
		static unsigned int drawStringTraceCount = 0;
		if (drawStringTraceCount++ < 128) {
			const CGRect clip = CGContextGetClipBoundingBox(ctx);
			std::fprintf(stderr,
				"CLASSIX_DRAWSTRING_TRACE count=%u len=%zu pen=(%d,%d) "
				"clip=(%.1f,%.1f,%.1f,%.1f) text=%.48s\n",
				drawStringTraceCount, text.size(),
				static_cast<int>(port.color.pnLoc.h),
				static_cast<int>(port.color.pnLoc.v), clip.origin.x,
				clip.origin.y, clip.size.width, clip.size.height,
				text.c_str());
		}
	}]=]
    classix_quickdraw_text_functions "${classix_quickdraw_text_functions}")
  classix_replace(
    "void InterfaceLib_DrawChar(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_DrawChar(InterfaceLib::Globals* globals, MachineState* state)
{
	auto* storage = globals->allocator.Allocate("DrawChar scratch", 2);
	auto* pascalString = reinterpret_cast<uint8_t*>(storage);
	pascalString[0] = 1;
	pascalString[1] = static_cast<uint8_t>(state->r3 & 0xff);
	struct ScratchGuard {
		InterfaceLib::Globals* globals;
		uint8_t* storage;
		~ScratchGuard() { globals->allocator.Deallocate(storage); }
	} scratchGuard{globals, storage};

	MachineState drawState = *state;
	drawState.r3 = globals->allocator.ToIntPtr(pascalString);
	InterfaceLib_DrawString(globals, &drawState);
}]=]
    classix_quickdraw_text_functions "${classix_quickdraw_text_functions}")
  classix_replace(
    "void InterfaceLib_StringWidth(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_StringWidth(InterfaceLib::Globals* globals, MachineState* state)
{
	if (state->r3 == 0)
		throw std::invalid_argument("StringWidth requires a Pascal string");
	const char* pascalText = globals->allocator.ToPointer<const char>(state->r3);
	const std::string text = PascalStringToCPPString(pascalText);
	CGContextRef context = globals->grafPorts.ContextOfGrafPort(
		globals->grafPorts.GetCurrentPort());
	const CGPoint original = CGContextGetTextPosition(context);
	CGContextSaveGState(context);
	CGContextSetAlpha(context, 0);
	CGContextSetTextPosition(context, 0, 0);
	CGContextShowText(context, text.c_str(), text.size());
	const CGFloat width = CGContextGetTextPosition(context).x;
	CGContextRestoreGState(context);
	CGContextSetTextPosition(context, original.x, original.y);
	state->r3 = static_cast<uint32_t>(
		static_cast<int32_t>(static_cast<int16_t>(std::lround(width))));
}]=]
    classix_quickdraw_text_functions "${classix_quickdraw_text_functions}")
  classix_replace(
    "void InterfaceLib_TextFont(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_TextFont(InterfaceLib::Globals* globals, MachineState* state)
{
	UGrafPort& port = globals->grafPorts.GetCurrentPort();
	if (port.IsColor())
		port.color.txFont = static_cast<int16_t>(state->r3);
	else
		port.gray.txFont = static_cast<int16_t>(state->r3);
	const char* fontName = classix_text_font_name(static_cast<int16_t>(state->r3));
	const int16_t size = port.IsColor() ? port.color.txSize : port.gray.txSize;
	CGContextSelectFont(globals->grafPorts.ContextOfGrafPort(port), fontName,
			std::max<int16_t>(1, size), kCGEncodingMacRoman);
}]=]
    classix_quickdraw_text_functions "${classix_quickdraw_text_functions}")
  classix_replace(
    "CGContextSelectFont(globals->grafPorts.ContextOfGrafPort(port), fontName,\n\t\t\tport.color.txSize, kCGEncodingMacRoman);"
    "const int16_t size = port.IsColor() ? port.color.txSize : port.gray.txSize;\n\tCGContextSelectFont(globals->grafPorts.ContextOfGrafPort(port), fontName,\n\t\t\tstd::max<int16_t>(1, size), kCGEncodingMacRoman);"
    classix_quickdraw_text_functions "${classix_quickdraw_text_functions}")
  if(NOT classix_quickdraw_text_functions MATCHES "port.gray.txSize = static_cast<int16_t>\\(state->r3\\)")
    classix_replace(
      "port.color.txSize = static_cast<int16_t>(state->r3);"
      "if (port.IsColor())\n\t\tport.color.txSize = static_cast<int16_t>(state->r3);\n\telse\n\t\tport.gray.txSize = static_cast<int16_t>(state->r3);"
      classix_quickdraw_text_functions "${classix_quickdraw_text_functions}")
  endif()
  classix_replace(
    "void InterfaceLib_TextFace(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_TextFace(InterfaceLib::Globals* globals, MachineState* state)
{
	UGrafPort& port = globals->grafPorts.GetCurrentPort();
	const InterfaceLib::Style face =
		static_cast<InterfaceLib::Style>(static_cast<uint8_t>(state->r3));
	if (port.IsColor())
		port.color.style = face;
	else
		port.gray.txFace = face;
}]=]
    classix_quickdraw_text_functions "${classix_quickdraw_text_functions}")
  file(WRITE ${classix_quickdraw_text_cpp} "${classix_quickdraw_text_functions}")
