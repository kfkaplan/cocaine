#include "kernel/classix_allocator.h"
#include "GrafPortManager.h"

#include <CoreGraphics/CoreGraphics.h>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <stdexcept>

static_assert(sizeof(InterfaceLib::GrafPort) == 108);
static_assert(offsetof(InterfaceLib::GrafPort, txMode) == 72);
static_assert(offsetof(InterfaceLib::GrafPort, txSize) == 74);
static_assert(offsetof(InterfaceLib::GrafPort, txSize) ==
	offsetof(InterfaceLib::CGrafPort, txSize));
static_assert(sizeof(InterfaceLib::PixMap) == 50);
static_assert(offsetof(InterfaceLib::PixMap, rowBytes) == 4);
static_assert(offsetof(InterfaceLib::PixMap, bounds) == 6);
static_assert(offsetof(InterfaceLib::PixMap, pmTable) == 42);

int main()
{
	GuestMemory memory;
	std::string error;
	if (!memory.init(true, error)) {
		std::fprintf(stderr, "cannot initialize guest memory: %s\n", error.c_str());
		return 1;
	}
	ClassixGuestAllocator allocator(memory);
	InterfaceLib::GrafPortManager ports(allocator);
	InterfaceLib::Rect bounds{};
	bounds.right = 8;
	bounds.bottom = 6;
	auto& screen = ports.AllocateColorGrafPort(bounds);
	const auto* pixMapHandle =
		allocator.ToPointer<Common::UInt32>(screen.color.portPixMap.Get());
	const auto* pixMap = allocator.ToPointer<InterfaceLib::PixMap>(pixMapHandle->Get());
	const auto* pixMapBytes = reinterpret_cast<const uint8_t*>(pixMap);
	if (pixMapBytes[11] != 6 || pixMapBytes[13] != 8 ||
		allocator.ToPointer<Common::UInt32>(pixMap->pmTable.Get())->Get() == 0)
		return 12;
	auto* palette = ports.PaletteOfGrafPort(screen);
	auto* table = ports.ColorTableOfGrafPort(screen);
	if (!palette || !table || table->count.Get() != palette->pmEntries.Get() - 1)
		return 10;
	auto* replacement = static_cast<Common::Allocator&>(allocator)
		.AllocateVariableSize<InterfaceLib::Palette, InterfaceLib::ColorInfo>(
			"screen test palette", 2);
	replacement->pmEntries = 2;
	replacement->pmInfo[0].ciRGB.red = 0x1234;
	replacement->pmInfo[1].ciRGB.red = 0xabcd;
	ports.SetGrafPortPalette(screen, *replacement);
	if (table->count.Get() != 1 || table->table[1].rgb.red.Get() != 0xabcd)
		return 11;
	allocator.Deallocate(replacement);
	ports.SetScreenPort(screen);
	auto* gray = static_cast<Common::Allocator&>(allocator)
		.Allocate<InterfaceLib::UGrafPort>("screen test port");
	std::memset(&gray->gray, 0, sizeof(gray->gray));
	ports.InitializeScreenGrayGrafPort(*gray);
	CGContextRef screenContext = ports.ContextOfGrafPort(screen);
	CGContextRef grayContext = ports.ContextOfGrafPort(*gray);
	if (!grayContext || grayContext == screenContext ||
		ports.SurfaceOfGrafPort(*gray) != ports.SurfaceOfGrafPort(screen) ||
		CGBitmapContextGetData(grayContext) != CGBitmapContextGetData(screenContext))
		return 2;
	CGContextClipToRect(grayContext, CGRectMake(3, 2, 1, 1));
	CGContextSetRGBFillColor(grayContext, 1, 0, 0, 1);
	CGContextFillRect(grayContext, CGRectMake(0, 0, 8, 6));
	CGContextFlush(grayContext);
	const auto* pixels = static_cast<const uint8_t*>(CGBitmapContextGetData(screenContext));
	const size_t stride = CGBitmapContextGetBytesPerRow(screenContext);
	const uint8_t* changed = pixels + (6 - 1 - 2) * stride + 3 * 4;
	const uint8_t* unchanged = pixels + (6 - 1 - 2) * stride + 2 * 4;
	if (changed[1] != 255 || changed[2] != 0 || changed[3] != 0 ||
		unchanged[1] != 255 || unchanged[2] != 255 || unchanged[3] != 255 ||
		CGContextGetClipBoundingBox(screenContext).size.width != 8)
		return 3;
	ports.SetCurrentPort(*gray);
	ports.DestroyGrafPort(*gray);
	if (&ports.GetCurrentPort() != &screen)
		return 4;
	std::memset(&gray->gray, 0, sizeof(gray->gray));
	ports.InitializeScreenGrayGrafPort(*gray);
	grayContext = ports.ContextOfGrafPort(*gray);
	if (ports.SurfaceOfGrafPort(*gray) != ports.SurfaceOfGrafPort(screen) ||
		changed[2] != 0)
		return 5;
	gray->gray.txSize = 12;
	gray->gray.txMode = 1;
	const auto* grayBytes = reinterpret_cast<const uint8_t*>(&gray->gray);
	if (grayBytes[72] != 0 || grayBytes[73] != 1 ||
		grayBytes[74] != 0 || grayBytes[75] != 12)
		return 8;
	bool rejected = false;
	try {
		ports.InitializeScreenGrayGrafPort(*gray);
	} catch (const std::invalid_argument&) {
		rejected = true;
	}
	if (!rejected || gray->gray.txSize != 12)
		return 6;
	auto* other = static_cast<Common::Allocator&>(allocator)
		.Allocate<InterfaceLib::UGrafPort>("second screen test port");
	ports.InitializeScreenGrayGrafPort(*other);
	other->gray.portBits.baseAddr = 0x1234;
	other->gray.portBits.rowBytes = 4;
	other->gray.portBits.bounds.right = 16;
	other->gray.portBits.bounds.bottom = 4;
	CGContextRef otherContext = ports.ContextOfGrafPort(*other);
	if (otherContext == grayContext ||
		ports.SurfaceOfGrafPort(*other) != ports.SurfaceOfGrafPort(screen) ||
		changed[2] != 0 || CGContextGetClipBoundingBox(otherContext).size.width != 8)
		return 7;
	auto* color = static_cast<Common::Allocator&>(allocator)
		.Allocate<InterfaceLib::UGrafPort>("color screen test port");
	ports.InitializeScreenColorGrafPort(*color, bounds);
	auto* guestMap = static_cast<Common::Allocator&>(allocator)
		.Allocate<InterfaceLib::PixMap>("guest screen port PixMap");
	auto* guestMapHandle = static_cast<Common::Allocator&>(allocator)
		.Allocate<Common::UInt32>("guest screen port PixMap handle");
	std::memset(guestMap, 0, sizeof(*guestMap));
	guestMap->bounds = bounds;
	guestMap->rowBytes = static_cast<int16_t>(0x8000 | 8 * 4);
	guestMap->pixelSize = 32;
	guestMapHandle->Set(allocator.ToIntPtr(guestMap));
	color->color.portPixMap = allocator.ToIntPtr(guestMapHandle);
	ports.SetClipRects(*gray, {CGRectMake(-100, -100, 200, 200)},
	                   {CGRectMake(0, 0, 8, 6)});
	ports.SetCurrentPort(*gray);
	const IOSurfaceID oldSurface = ports.SurfaceOfGrafPort(screen);
	InterfaceLib::Rect larger{};
	larger.right = 12;
	larger.bottom = 10;
	ports.BeginDirtyBatch(*gray);
	rejected = false;
	try {
		ports.ResizeScreenGrafPorts(larger);
	} catch (const std::logic_error&) {
		rejected = true;
	}
	ports.EndDirtyBatch(*gray);
	if (!rejected || ports.SurfaceOfGrafPort(screen) != oldSurface ||
	    ports.SurfaceOfGrafPort(*gray) != oldSurface ||
	    CGBitmapContextGetWidth(ports.ContextOfGrafPort(screen)) != 8)
		return 18;
	bool published = false;
	if (ports.ResizeScreenGrafPorts(larger, [](void* context, IOSurfaceID surface) {
			*static_cast<bool*>(context) = surface != 0;
			return false;
		}, &published) ||
	    !published || ports.SurfaceOfGrafPort(screen) != oldSurface ||
	    ports.SurfaceOfGrafPort(*other) != oldSurface ||
	    guestMap->bounds.right.Get() != 8 ||
	    static_cast<uint16_t>(guestMap->rowBytes.Get()) != (0x8000 | 8 * 4) ||
	    CGBitmapContextGetWidth(ports.ContextOfGrafPort(screen)) != 8)
		return 20;
	if (!ports.ResizeScreenGrafPorts(larger)) return 21;
	screenContext = ports.ContextOfGrafPort(screen);
	grayContext = ports.ContextOfGrafPort(*gray);
	otherContext = ports.ContextOfGrafPort(*other);
	const auto* resized = static_cast<const uint8_t*>(CGBitmapContextGetData(screenContext));
	const size_t resizedStride = CGBitmapContextGetBytesPerRow(screenContext);
	if (ports.SurfaceOfGrafPort(screen) == oldSurface ||
	    ports.SurfaceOfGrafPort(screen) != ports.SurfaceOfGrafPort(*gray) ||
	    ports.SurfaceOfGrafPort(screen) != ports.SurfaceOfGrafPort(*other) ||
	    ports.SurfaceOfGrafPort(screen) != ports.SurfaceOfGrafPort(*color) ||
	    CGBitmapContextGetWidth(screenContext) != 12 || CGBitmapContextGetHeight(grayContext) != 10 ||
	    CGContextGetClipBoundingBox(grayContext).size.width != 12 ||
	    CGContextGetClipBoundingBox(grayContext).size.height != 10 ||
	    CGBitmapContextGetData(screenContext) != CGBitmapContextGetData(otherContext) ||
	    gray->gray.portBits.bounds.right.Get() != 12 || gray->gray.portBits.bounds.bottom.Get() != 10 ||
	    other->gray.portBits.baseAddr.Get() != 0x1234 ||
	    other->gray.portBits.rowBytes.Get() != 4 ||
	    other->gray.portBits.bounds.right.Get() != 16 || other->gray.portBits.bounds.bottom.Get() != 4 ||
	    &ports.GetCurrentPort() != gray ||
	    resized[(6 - 1 - 2) * resizedStride + 3 * 4 + 2] != 0)
		return 16;
	const auto* colorMapHandle = allocator.ToPointer<Common::UInt32>(color->color.portPixMap.Get());
	const auto* colorMap = allocator.ToPointer<InterfaceLib::PixMap>(colorMapHandle->Get());
	if (colorMap->bounds.right.Get() != 12 || colorMap->bounds.bottom.Get() != 10 ||
	    static_cast<uint16_t>(colorMap->rowBytes.Get()) != (0x8000 | 12 * 4))
		return 19;
	InterfaceLib::Rect smaller{};
	smaller.right = 5;
	smaller.bottom = 4;
	ports.ResizeScreenGrafPorts(smaller);
	if (CGBitmapContextGetWidth(ports.ContextOfGrafPort(*other)) != 5 ||
	    CGBitmapContextGetHeight(ports.ContextOfGrafPort(screen)) != 4 ||
	    ports.SurfaceOfGrafPort(screen) != ports.SurfaceOfGrafPort(*gray) ||
	    &ports.GetCurrentPort() != gray)
		return 17;
	ports.DestroyGrafPort(*color);
	allocator.Deallocate(guestMapHandle);
	allocator.Deallocate(guestMap);
	allocator.Deallocate(color);
	ports.DestroyGrafPort(*other);
	allocator.Deallocate(other);
	ports.DestroyGrafPort(*gray);
	allocator.Deallocate(gray);

	auto& window = ports.AllocateColorGrafPort(bounds);
	CGContextRef context = ports.ContextOfGrafPort(window);
	ports.SetClipRect(window, CGRectMake(1, 1, 6, 4));
	const CGRect originalClip = CGContextGetClipBoundingBox(context);
	if (!ports.BeginDirtyBatch(window) || ports.BeginDirtyBatch(window) ||
			!ports.UpdateRegion(window, CGRectMake(1, 1, 2, 1)) ||
			!ports.UpdateRegion(window, CGRectMake(4, 3, 1, 2)))
		return 13;
	const CGRect dirty = ports.EndDirtyBatch(window);
	if (!CGRectEqualToRect(dirty, CGRectMake(1, 1, 4, 4)) ||
			!CGRectEqualToRect(originalClip, CGContextGetClipBoundingBox(context)) ||
			ports.UpdateRegion(window, CGRectMake(0, 0, 1, 1)))
		return 14;
	ports.BeginUpdate(window, {CGRectMake(1, 1, 3, 3), CGRectMake(3, 2, 3, 3)});
	if (ports.BeginDirtyBatch(window)) return 15;
	CGContextSetRGBFillColor(context, 1, 0, 0, 1);
	CGContextFillRect(context, CGRectMake(0, 0, 8, 6));
	ports.SetClipRect(window, CGRectMake(0, 0, 8, 6));
	CGContextSetRGBFillColor(context, 0, 1, 0, 1);
	CGContextFillRect(context, CGRectMake(0, 0, 8, 6));
	ports.UpdateRegion(window, CGRectMake(0, 0, 8, 6));
	ports.EndUpdate(window);
	CGContextSetRGBFillColor(context, 0, 0, 1, 1);
	CGContextFillRect(context, CGRectMake(0, 0, 1, 1));
	CGContextFlush(context);
	const auto* windowPixels =
		static_cast<const uint8_t*>(CGBitmapContextGetData(context));
	const size_t windowStride = CGBitmapContextGetBytesPerRow(context);
	const uint8_t* updated = windowPixels + (6 - 1 - 2) * windowStride + 3 * 4;
	const uint8_t* outside = windowPixels + (6 - 1 - 4) * windowStride + 1 * 4;
	const uint8_t* second = windowPixels + (6 - 1 - 4) * windowStride + 5 * 4;
	const uint8_t* after = windowPixels + (6 - 1) * windowStride;
	if (updated[1] != 0 || updated[2] != 255 || updated[3] != 0 ||
		outside[1] != 255 || outside[2] != 255 || outside[3] != 255 ||
		second[1] != 0 || second[2] != 255 || second[3] != 0 ||
		after[1] != 0 || after[2] != 0 || after[3] != 255)
		return 9;
	ports.DestroyGrafPort(window);
	allocator.Deallocate(&window);

	auto& clippedWindow = ports.AllocateColorGrafPort(bounds);
	CGContextRef clippedContext = ports.ContextOfGrafPort(clippedWindow);
	ports.SetClipRects(clippedWindow,
		{CGRectMake(1, 1, 3, 4), CGRectMake(5, 1, 2, 4)},
		{CGRectMake(2, 1, 1, 4), CGRectMake(5, 1, 1, 4)});
	CGContextSetRGBFillColor(clippedContext, 1, 0, 0, 1);
	CGContextFillRect(clippedContext, CGRectMake(0, 0, 8, 6));
	CGContextFlush(clippedContext);
	const auto* clippedPixels =
		static_cast<const uint8_t*>(CGBitmapContextGetData(clippedContext));
	const size_t clippedStride = CGBitmapContextGetBytesPerRow(clippedContext);
	auto pixel = [&](size_t x, size_t y) {
		return clippedPixels + (6 - 1 - y) * clippedStride + x * 4;
	};
	if (pixel(2, 2)[1] != 255 || pixel(2, 2)[2] != 0 ||
		pixel(5, 2)[1] != 255 || pixel(5, 2)[2] != 0 ||
		pixel(1, 2)[1] != 255 || pixel(1, 2)[2] != 255 ||
		pixel(4, 2)[1] != 255 || pixel(4, 2)[2] != 255 ||
		pixel(6, 2)[1] != 255 || pixel(6, 2)[2] != 255)
		return 13;
	ports.DestroyGrafPort(clippedWindow);
	allocator.Deallocate(&clippedWindow);
	return 0;
}
