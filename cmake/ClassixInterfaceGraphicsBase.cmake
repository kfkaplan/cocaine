# ClassixInterfaceGraphicsBase patches; included in Classix execution order.
  set(classix_graf_port_header "${classix_compat_dir}/InterfaceLib/GrafPortManager.h")
  file(READ "${classix_graf_port_header}" classix_graf_port_header_text)
  classix_replace(
    "\t\tvoid InitializeColorGrafPort(InterfaceLib::UGrafPort& port, const InterfaceLib::Rect& bounds, const InterfaceLib::Palette* palette = nullptr);"
    "\t\tvoid InitializeColorGrafPort(InterfaceLib::UGrafPort& port, const InterfaceLib::Rect& bounds, const InterfaceLib::Palette* palette = nullptr);\n\t\tvoid SetScreenPort(InterfaceLib::UGrafPort& port);\n\t\tInterfaceLib::UGrafPort& GetScreenPort();\n\t\tvoid InitializeScreenGrayGrafPort(InterfaceLib::UGrafPort& port);\n\t\tbool IsScreenGrayGrafPort(InterfaceLib::UGrafPort& port);\n\t\tvoid ResizeColorGrafPort(InterfaceLib::UGrafPort& port, const InterfaceLib::Rect& bounds);\n\t\tvoid SetGrafPortPalette(InterfaceLib::UGrafPort& port, const InterfaceLib::Palette& palette);"
    classix_graf_port_header_text "${classix_graf_port_header_text}")
  classix_replace(
    "\t\tGrafPortData* currentPort;"
    "\t\tGrafPortData* currentPort = nullptr;\n\t\tuint32_t screenPortAddress = 0;"
    classix_graf_port_header_text "${classix_graf_port_header_text}")
  classix_replace(
    "\t\tvoid ResizeColorGrafPort(InterfaceLib::UGrafPort& port, const InterfaceLib::Rect& bounds);"
    "\t\tvoid ResizeColorGrafPort(InterfaceLib::UGrafPort& port, const InterfaceLib::Rect& bounds);\n\t\tbool ResizeScreenGrafPorts(const InterfaceLib::Rect& bounds, bool (*publish)(void*, IOSurfaceID) = nullptr, void* context = nullptr);"
    classix_graf_port_header_text "${classix_graf_port_header_text}")
  classix_replace(
    "void BeginUpdate(InterfaceLib::UGrafPort& port);"
    "void BeginUpdate(InterfaceLib::UGrafPort& port, const std::vector<CGRect>& visible);\n\t\tvoid SetClipRect(InterfaceLib::UGrafPort& port, CGRect clip);"
    classix_graf_port_header_text "${classix_graf_port_header_text}")
  classix_replace(
    "void BeginUpdate(InterfaceLib::UGrafPort& port, CGRect visible);"
    "void BeginUpdate(InterfaceLib::UGrafPort& port, const std::vector<CGRect>& visible);"
    classix_graf_port_header_text "${classix_graf_port_header_text}")
  if(NOT classix_graf_port_header_text MATCHES "#include <vector>")
    classix_replace( "#include <unordered_map>"
      "#include <unordered_map>\n#include <vector>"
      classix_graf_port_header_text "${classix_graf_port_header_text}")
  endif()
  classix_replace(
    "\t\tCGContextRef ContextOfGrafPort(InterfaceLib::UGrafPort& port);"
    "\t\tstd::vector<CGRect> CopyBitsClipRects(InterfaceLib::UGrafPort& port, bool includeSurfaceClip = true);\n\t\tCGContextRef ContextOfGrafPort(InterfaceLib::UGrafPort& port);"
    classix_graf_port_header_text "${classix_graf_port_header_text}")
  if(NOT classix_graf_port_header_text MATCHES "PortForBits")
    classix_replace(
      "\t\tCGContextRef ContextOfGrafPort(InterfaceLib::UGrafPort& port);"
      "\t\tInterfaceLib::UGrafPort* PortForBits(uint32_t address);\n\t\tCGContextRef ContextOfGrafPort(InterfaceLib::UGrafPort& port);"
      classix_graf_port_header_text "${classix_graf_port_header_text}")
    if(NOT classix_graf_port_header_text MATCHES "PortForBits")
      message(FATAL_ERROR "Could not add Classix bitmap port lookup")
    endif()
  endif()
  file(WRITE "${classix_graf_port_header}" "${classix_graf_port_header_text}")
  set(classix_graf_port_cpp "${classix_compat_dir}/InterfaceLib/GrafPortManager.cpp")
  file(READ "${classix_graf_port_cpp}" classix_graf_port_text)
  classix_replace(
    "#include <iostream>"
    "#include <iostream>\n#include <stdexcept>\n#include \"kernel/classix_pict.h\""
    classix_graf_port_text "${classix_graf_port_text}")
  if(NOT classix_graf_port_text MATCHES "#include \"kernel/classix_text_font.h\"")
    classix_replace( "#include \"kernel/classix_pict.h\""
      "#include \"kernel/classix_pict.h\"\n#include \"kernel/classix_text_font.h\""
      classix_graf_port_text "${classix_graf_port_text}")
  endif()
  classix_replace(
    "CGContextSelectFont(drawingContext, \"Geneva\", 12, kCGEncodingMacRoman);"
    [=[const int16_t font = support ? port->color.txFont.Get() : port->gray.txFont.Get();
			const int16_t size = support ? port->color.txSize.Get() : port->gray.txSize.Get();
			CGContextSelectFont(drawingContext, classix_text_font_name(font),
				size > 0 ? size : 12, kCGEncodingMacRoman);]=]
    classix_graf_port_text "${classix_graf_port_text}")
  classix_replace(
    "\t\tuint32_t dirtyChangeNumber = 0;"
    "\t\tbool sharedScreenSurface = false;\n\t\tuint32_t dirtyChangeNumber = 0;"
    classix_graf_port_text "${classix_graf_port_text}")
  if(NOT classix_graf_port_text MATCHES "bool updateClipActive")
    classix_replace(
      "\t\tuint32_t dirtyChangeNumber = 0;"
      "\t\tbool updateClipActive = false;\n\t\tstd::vector<CGRect> updateVisible;\n\t\tCGRect guestClip = CGRectNull;\n\t\tuint32_t dirtyChangeNumber = 0;"
      classix_graf_port_text "${classix_graf_port_text}")
  endif()
  classix_replace( "CGRect updateVisible = CGRectNull;"
    "std::vector<CGRect> updateVisible;"
    classix_graf_port_text "${classix_graf_port_text}")
  classix_replace(
    "GrafPortData(InterfaceLib::UGrafPort* port, ColorGrafPortEverythingElse* support)"
    "GrafPortData(InterfaceLib::UGrafPort* port, ColorGrafPortEverythingElse* support, IOSurfaceRef screenSurface = nullptr)"
    classix_graf_port_text "${classix_graf_port_text}")
  classix_replace(
    "\t\t\tsurface = IOSurfaceCreate(ioSurfaceProperties);"
    "\t\t\tsharedScreenSurface = screenSurface != nullptr;\n\t\t\tif (screenSurface) {\n\t\t\t\tsurface = screenSurface;\n\t\t\t\tCFRetain(surface);\n\t\t\t} else {\n\t\t\t\tsurface = IOSurfaceCreate(ioSurfaceProperties);\n\t\t\t}"
    classix_graf_port_text "${classix_graf_port_text}")
  classix_replace(
    "\t\t\tsupport = that.support;"
    "\t\t\tsupport = that.support;\n\t\t\tsharedScreenSurface = that.sharedScreenSurface;"
    classix_graf_port_text "${classix_graf_port_text}")
  classix_replace(
    "\t\t~GrafPortData()\n\t\t{\n\t\t\tIOSurfaceDecrementUseCount(surface);\n\t\t\tCGContextRelease(drawingContext);\n\t\t}"
    "\t\t~GrafPortData()\n\t\t{\n\t\t\tClassixForgetPictPalettePixels(drawingContext);\n\t\t\tif (surface) {\n\t\t\t\tif (sharedScreenSurface) CFRelease(surface);\n\t\t\t\telse IOSurfaceDecrementUseCount(surface);\n\t\t\t}\n\t\t\tCGContextRelease(drawingContext);\n\t\t}"
    classix_graf_port_text "${classix_graf_port_text}")
  classix_replace(
    "\t\t\tCGContextFillRect(drawingContext, CGRectMake(0, 0, width, height));"
    "\t\t\tif (!sharedScreenSurface)\n\t\t\t\tCGContextFillRect(drawingContext, CGRectMake(0, 0, width, height));"
    classix_graf_port_text "${classix_graf_port_text}")
  classix_replace(
    "\t\tCGrafPort& port = uPort.color;\n\t\tport.portRect = bounds;"
    "\t\tCGrafPort& port = uPort.color;\n\t\tport.portVersion = static_cast<int16_t>(0xc000);\n\t\tport.portRect = bounds;\n\t\tport.rgbFgColor = ColorFromHex(0x000000);\n\t\tport.rgbBgColor = {\n\t\t\t.red = Common::UInt16(0xffff),\n\t\t\t.green = Common::UInt16(0xffff),\n\t\t\t.blue = Common::UInt16(0xffff)\n\t\t};"
    classix_graf_port_text "${classix_graf_port_text}")
  classix_replace(
    "\t\tport.portBits.bounds = bounds;\n\t\tport.portRect = bounds;\n\t\tport.procs = 0;"
    "\t\tport.portBits.bounds = bounds;\n\t\tport.portRect = bounds;\n\t\tport.polySave = 0;\n\t\tport.procs = 0;"
    classix_graf_port_text "${classix_graf_port_text}")
  classix_replace(
    "\t\tGrafPort& port = uPort.gray;\n\t\tport.portBits.bounds = bounds;"
    "\t\tGrafPort& port = uPort.gray;\n\t\tport.txFont = 0;\n\t\tport.txSize = 12;\n\t\tport.portBits.bounds = bounds;"
    classix_graf_port_text "${classix_graf_port_text}")
  classix_replace(
    "\t\tCGrafPort& port = uPort.color;\n\t\tport.portVersion"
    "\t\tCGrafPort& port = uPort.color;\n\t\tport.txFont = 0;\n\t\tport.txSize = 12;\n\t\tport.portVersion"
    classix_graf_port_text "${classix_graf_port_text}")
  classix_replace(
    "\t\t\t.blue = Common::UInt16(0xffff)\n\t\t};"
    "\t\t\t.blue = Common::UInt16(0xffff)\n\t\t};\n\t\tport.polySave = 0;"
    classix_graf_port_text "${classix_graf_port_text}")
  classix_replace(
    "palettePointer = allocator.ToIntPtr(palette);"
    "palettePointer = allocator.ToIntPtr(this->palette);"
    classix_graf_port_text "${classix_graf_port_text}")
  classix_replace(
    "\tvoid GrafPortManager::SetCurrentPort(UGrafPort &port)"
    [=[	void GrafPortManager::SetScreenPort(UGrafPort& port)
	{
		screenPortAddress = allocator.ToIntPtr(&port);
	}

	UGrafPort& GrafPortManager::GetScreenPort()
	{
		auto iter = ports.find(screenPortAddress);
		if (!screenPortAddress || iter == ports.end())
			throw std::runtime_error("QuickDraw screen port is not initialized");
		return *iter->second.port;
	}

	void GrafPortManager::InitializeScreenGrayGrafPort(UGrafPort& port)
	{
		UGrafPort& screenPort = GetScreenPort();
		const uint32_t address = allocator.ToIntPtr(&port);
		if (ports.find(address) != ports.end())
			throw std::invalid_argument("OpenPort received an already open port");
		std::memset(&port.gray, 0, sizeof(port.gray));
		port.gray.portRect = screenPort.color.portRect;
		port.gray.portBits.bounds = screenPort.color.portRect;
		port.gray.polySave = 0;
		port.gray.procs = 0;
		IOSurfaceRef surface = ports.at(screenPortAddress).surface;
		ports.emplace(std::make_pair(address, GrafPortData(&port, nullptr, surface)));
	}

	bool GrafPortManager::IsScreenGrayGrafPort(UGrafPort& port)
	{
		auto iter = ports.find(allocator.ToIntPtr(&port));
		return iter != ports.end() && iter->second.sharedScreenSurface;
	}

	void GrafPortManager::SetCurrentPort(UGrafPort &port)]=]
    classix_graf_port_text "${classix_graf_port_text}")
  classix_replace(
    "throw std::invalid_argument(\"OpenPort received an already open port\");\n\t\tport.gray.portRect"
    "throw std::invalid_argument(\"OpenPort received an already open port\");\n\t\tstd::memset(&port.gray, 0, sizeof(port.gray));\n\t\tport.gray.portRect"
    classix_graf_port_text "${classix_graf_port_text}")
  classix_replace(
    "\tvoid GrafPortManager::SetCurrentPort(UGrafPort &port)"
    [=[	void GrafPortManager::ResizeColorGrafPort(UGrafPort& port, const Rect& bounds)
	{
		const uint32_t address = allocator.ToIntPtr(&port.color);
		auto existing = ports.find(address);
		if (existing == ports.end() || existing->second.support == nullptr)
			throw std::invalid_argument("SizeWindow requires a registered color graf port");

		const bool wasCurrentPort = currentPort == &existing->second;
		ColorGrafPortEverythingElse* support = existing->second.support;
		ports.erase(existing);

		port.color.portRect = bounds;
		support->pixMap.bounds = bounds;
		auto resized = ports.emplace(address, GrafPortData(&port, support)).first;
		if (wasCurrentPort)
			currentPort = &resized->second;
	}

	void GrafPortManager::SetCurrentPort(UGrafPort &port)]=]
    classix_graf_port_text "${classix_graf_port_text}")
  classix_replace(
    "\tvoid GrafPortManager::SetCurrentPort(UGrafPort &port)"
    [=[	void GrafPortManager::SetGrafPortPalette(UGrafPort& port, const Palette& palette)
	{
		const int16_t entries = palette.pmEntries;
		if (entries < 0)
			throw std::invalid_argument("SetPalette received a negative entry count");

		const uint32_t address = allocator.ToIntPtr(&port.color);
		auto iter = ports.find(address);
		if (iter == ports.end() || iter->second.support == nullptr)
			throw std::invalid_argument("SetPalette requires a registered color graf port");

		ColorGrafPortEverythingElse& support = *iter->second.support;
		const auto paletteDetails = allocator.GetDetails(support.palette);
		const auto colorTableDetails = allocator.GetDetails(support.colorTable);
		const size_t paletteCapacity =
			(paletteDetails->Size() - sizeof(Palette)) / sizeof(ColorInfo);
		const size_t colorTableCapacity =
			(colorTableDetails->Size() - sizeof(ColorTable)) / sizeof(ColorSpec);
		if (static_cast<size_t>(entries) > paletteCapacity ||
				static_cast<size_t>(entries) > colorTableCapacity)
			throw std::length_error("SetPalette exceeds the graf port palette capacity");

		support.palette->pmEntries = entries;
		std::memcpy(support.palette->pmDataFields, palette.pmDataFields,
				sizeof(palette.pmDataFields));
		support.colorTable->seed = palette.pmDataFields[0];
		support.colorTable->flags = 0;
		support.colorTable->count = entries;
		for (int16_t i = 0; i < entries; ++i) {
			support.palette->pmInfo[i] = palette.pmInfo[i];
			support.colorTable->table[i].value = i;
			support.colorTable->table[i].rgb = palette.pmInfo[i].ciRGB;
		}
	}

	void GrafPortManager::SetCurrentPort(UGrafPort &port)]=]
    classix_graf_port_text "${classix_graf_port_text}")
  if(NOT classix_graf_port_text MATCHES "Classix preserve guest bitmap on screen resize")
  classix_replace(
    "\tvoid GrafPortManager::SetGrafPortPalette(UGrafPort& port, const Palette& palette)"
    [=[	bool GrafPortManager::ResizeScreenGrafPorts(const Rect& bounds, bool (*publish)(void*, IOSurfaceID), void* context)
	{
		const int width = bounds.right.Get() - bounds.left.Get();
		const int height = bounds.bottom.Get() - bounds.top.Get();
		if (width <= 0 || width > 0x3fff / 4 || height <= 0)
			throw std::invalid_argument("Invalid QuickDraw screen dimensions");
		auto screen = ports.find(screenPortAddress);
		if (screen == ports.end() || !screen->second.support)
			throw std::runtime_error("QuickDraw screen port is not initialized");
		const uint32_t currentAddress = currentPort ? allocator.ToIntPtr(currentPort->port) : 0;
		std::vector<uint32_t> addresses{screenPortAddress};
		for (const auto& entry : ports)
			if (entry.first != screenPortAddress && entry.second.sharedScreenSurface)
				addresses.push_back(entry.first);

		std::vector<std::pair<uint32_t, GrafPortData>> replacement;
		replacement.reserve(addresses.size());
		std::vector<PixMap*> screenPixMaps;
		screenPixMaps.reserve(addresses.size());
		for (uint32_t address : addresses) {
			GrafPortData& old = ports.at(address);
			if (old.guestBitmapDrawing || old.updateClipActive || updatedRegions.count(address))
				throw std::logic_error("Cannot resize an active QuickDraw screen drawing operation");
			CGContextFlush(old.drawingContext);
			PixMap* screenPixMap = nullptr;
			if (old.support) {
				const uint32_t handle = old.port->color.portPixMap.Get();
				if (!handle || !allocator.IsGuestMemoryAccessible(handle, sizeof(Common::UInt32)))
					throw std::invalid_argument("Invalid screen port PixMap handle");
				const uint32_t mapAddress = allocator.ToPointer<Common::UInt32>(handle)->Get();
				if (!mapAddress || !allocator.IsGuestMemoryAccessible(mapAddress, sizeof(PixMap)))
					throw std::invalid_argument("Invalid screen port PixMap");
				PixMap* map = allocator.ToPointer<PixMap>(mapAddress);
				if (map != &old.support->pixMap && map->baseAddr.Get() == 0 &&
						map->pixelSize.Get() == 32)
					screenPixMap = map;
			}
			screenPixMaps.push_back(screenPixMap);
			UGrafPort copy;
			std::memcpy(&copy, old.port, old.support ? sizeof(CGrafPort) : sizeof(GrafPort));
			Rect& rect = old.support ? copy.color.portRect : copy.gray.portRect;
			const int oldWidth = static_cast<int>(CGBitmapContextGetWidth(old.drawingContext));
			const int oldHeight = static_cast<int>(CGBitmapContextGetHeight(old.drawingContext));
			const CGRect oldVisible = CGRectMake(rect.left.Get(), oldHeight - rect.bottom.Get(),
				oldWidth, oldHeight);
			const bool fullVisible = old.hasVisibleClip && old.visibleClipRects.size() == 1 &&
				CGRectEqualToRect(old.visibleClipRects.front(), oldVisible);
			const int right = rect.left.Get() + width, bottom = rect.top.Get() + height;
			if (right > INT16_MAX || bottom > INT16_MAX)
				throw std::invalid_argument("QuickDraw screen port bounds overflow");
			rect.right = static_cast<int16_t>(right);
			rect.bottom = static_cast<int16_t>(bottom);
			IOSurfaceRef shared = address == screenPortAddress ? nullptr : replacement.front().second.surface;
			replacement.emplace_back(address, GrafPortData(&copy, old.support, shared));
			GrafPortData& next = replacement.back().second;
			next.port = old.port;
			const int heightDelta = height - static_cast<int>(CGBitmapContextGetHeight(old.drawingContext));
			next.baseH = old.baseH;
			next.baseV = old.baseV;
			next.originH = old.originH;
			next.originV = old.originV;
			CGContextTranslateCTM(next.drawingContext,
				rect.left.Get() - old.baseH - old.originH,
				old.baseV + old.originV - rect.top.Get());
			next.hasGuestClip = old.hasGuestClip;
			next.hasVisibleClip = old.hasVisibleClip;
			next.guestClip = CGRectIsNull(old.guestClip) ? CGRectNull
				: CGRectOffset(old.guestClip, 0, heightDelta);
			next.guestClipRects = old.guestClipRects;
			next.visibleClipRects = old.visibleClipRects;
			for (CGRect& clip : next.guestClipRects) clip = CGRectOffset(clip, 0, heightDelta);
			for (CGRect& clip : next.visibleClipRects) clip = CGRectOffset(clip, 0, heightDelta);
			if (fullVisible)
				next.visibleClipRects.front() = CGRectMake(
					rect.left.Get(), height - rect.bottom.Get(), width, height);
			next.ApplyClip();
		}

		IOSurfaceRef oldSurface = screen->second.surface;
		IOSurfaceRef newSurface = replacement.front().second.surface;
		IOReturn result = IOSurfaceLock(oldSurface, kIOSurfaceLockReadOnly, nullptr);
		if (result != kIOReturnSuccess)
			throw std::runtime_error("Cannot lock old QuickDraw screen surface");
		result = IOSurfaceLock(newSurface, 0, nullptr);
		if (result != kIOReturnSuccess) {
			IOSurfaceUnlock(oldSurface, kIOSurfaceLockReadOnly, nullptr);
			throw std::runtime_error("Cannot lock new QuickDraw screen surface");
		}
		const size_t rows = std::min(IOSurfaceGetHeight(oldSurface), IOSurfaceGetHeight(newSurface));
		const size_t bytes = std::min(IOSurfaceGetWidth(oldSurface), IOSurfaceGetWidth(newSurface)) * 4;
		auto* source = static_cast<const uint8_t*>(IOSurfaceGetBaseAddress(oldSurface));
		auto* destination = static_cast<uint8_t*>(IOSurfaceGetBaseAddress(newSurface));
		for (size_t y = 0; y < rows; ++y)
			std::memcpy(destination + y * IOSurfaceGetBytesPerRow(newSurface),
				source + y * IOSurfaceGetBytesPerRow(oldSurface), bytes);
		IOSurfaceUnlock(newSurface, 0, nullptr);
		IOSurfaceUnlock(oldSurface, kIOSurfaceLockReadOnly, nullptr);

		if (publish && !publish(context, IOSurfaceGetID(newSurface)))
			return false;
		for (size_t i = 0; i < replacement.size(); ++i) {
			auto& entry = replacement[i];
			auto node = ports.extract(entry.first);
			GrafPortData& data = node.mapped();
			UGrafPort* port = data.port;
			const bool color = data.support != nullptr;
			Rect& rect = color ? port->color.portRect : port->gray.portRect;
			rect.right = static_cast<int16_t>(rect.left.Get() + width);
			rect.bottom = static_cast<int16_t>(rect.top.Get() + height);
			if (color) {
				data.support->pixMap.bounds = rect;
				if (screenPixMaps[i]) {
					screenPixMaps[i]->bounds = rect;
					screenPixMaps[i]->rowBytes = static_cast<int16_t>(0x8000 | width * 4);
				}
			} else {
				port->gray.portBits.bounds = rect;
				port->gray.portBits.rowBytes = static_cast<int16_t>((width + 7) / 8);
			}
			data.~GrafPortData();
			new (&data) GrafPortData(std::move(entry.second));
			ports.insert(std::move(node));
		}
		currentPort = currentAddress ? &ports.at(currentAddress) : nullptr;
		return true;
	}

	void GrafPortManager::SetGrafPortPalette(UGrafPort& port, const Palette& palette)]=]
    classix_graf_port_text "${classix_graf_port_text}")
  classix_replace(
    [=[			} else {
				port->gray.portBits.bounds = rect;
				port->gray.portBits.rowBytes = static_cast<int16_t>((width + 7) / 8);
			}]=]
    [=[			} else if (!port->gray.portBits.baseAddr.Get()) {
				// Classix preserve guest bitmap on screen resize
				port->gray.portBits.bounds = rect;
				port->gray.portBits.rowBytes = static_cast<int16_t>((width + 7) / 8);
			}]=]
    classix_graf_port_text "${classix_graf_port_text}")
  endif()
  classix_replace(
    "\t\t\t// white background\n\t\t\tCGContextSetRGBFillColor(drawingContext, 1, 1, 1, 1);\n\t\t\tCGContextSetRGBStrokeColor(drawingContext, 1, 1, 1, 1);\n\t\t\tif (!sharedScreenSurface)\n\t\t\t\tCGContextFillRect(drawingContext, CGRectMake(0, 0, width, height));"
    [=[			// white background
			CGContextSetRGBFillColor(drawingContext, 1, 1, 1, 1);
			CGContextSetRGBStrokeColor(drawingContext, 1, 1, 1, 1);
			if (!sharedScreenSurface)
				CGContextFillRect(drawingContext, CGRectMake(0, 0, width, height));

			if (support) {
				const RGBColor& foreground = port->color.rgbFgColor;
				CGContextSetRGBFillColor(drawingContext, foreground.red / 65535.0,
					foreground.green / 65535.0, foreground.blue / 65535.0, 1);
				CGContextSetRGBStrokeColor(drawingContext, foreground.red / 65535.0,
					foreground.green / 65535.0, foreground.blue / 65535.0, 1);
			} else {
				CGContextSetRGBFillColor(drawingContext, 0, 0, 0, 1);
				CGContextSetRGBStrokeColor(drawingContext, 0, 0, 0, 1);
			}]=]
    classix_graf_port_text "${classix_graf_port_text}")
  classix_replace(
    "\tbool GrafPortManager::UpdateRegion(InterfaceLib::UGrafPort &port, CGRect region)\n\t{"
    "\tbool GrafPortManager::UpdateRegion(InterfaceLib::UGrafPort &port, CGRect region)\n\t{\n\t\tCGContextFlush(ContextOfGrafPort(port));"
    classix_graf_port_text "${classix_graf_port_text}")
  classix_replace(
    [=[	void GrafPortManager::BeginUpdate(InterfaceLib::UGrafPort &port)
	{
		uint32_t key = allocator.ToIntPtr(&port);
		updatedRegions[key] = CGRectNull;
	}]=]
    [=[	void GrafPortManager::BeginUpdate(InterfaceLib::UGrafPort &port, const std::vector<CGRect>& visible)
	{
		const uint32_t key = allocator.ToIntPtr(&port);
		auto iter = ports.find(key);
		if (iter == ports.end())
			throw std::invalid_argument("BeginUpdate requires a registered port");
		GrafPortData& data = iter->second;
		if (data.updateClipActive)
			throw std::logic_error("BeginUpdate cannot be nested");
		data.updateVisible = visible;
		data.updateClipActive = true;
		data.ApplyClip();
		updatedRegions[key] = CGRectNull;
	}

	void GrafPortManager::SetClipRect(InterfaceLib::UGrafPort &port, CGRect clip)
	{
		auto iter = ports.find(allocator.ToIntPtr(&port));
		if (iter == ports.end())
			throw std::invalid_argument("ClipRect requires a registered port");
		GrafPortData& data = iter->second;
		data.guestClipRects.clear();
		if (!CGRectIsNull(clip) && !CGRectIsEmpty(clip))
			data.guestClipRects.push_back(clip);
		data.guestClip = clip;
		data.hasGuestClip = true;
		data.hasVisibleClip = false;
		data.visibleClipRects.clear();
		data.ApplyClip();
	}

	void GrafPortManager::SetClipRects(InterfaceLib::UGrafPort &port,
		const std::vector<CGRect>& clip, const std::vector<CGRect>& visible,
		bool constrain_visible)
	{
		auto iter = ports.find(allocator.ToIntPtr(&port));
		if (iter == ports.end())
			throw std::invalid_argument("SetClipRects requires a registered port");
		GrafPortData& data = iter->second;
		data.guestClipRects = clip;
		data.visibleClipRects = visible;
		data.hasGuestClip = true;
		data.hasVisibleClip = constrain_visible;
		data.guestClip = CGRectNull;
		for (CGRect rect : clip)
			if (!CGRectIsNull(rect) && !CGRectIsEmpty(rect))
				data.guestClip = CGRectIsNull(data.guestClip)
					? rect : CGRectUnion(data.guestClip, rect);
		data.ApplyClip();
	}]=]
    classix_graf_port_text "${classix_graf_port_text}")
  classix_replace(
    "\t\t\tif (port.IsColor())\n\t\t\t\tallocator.Deallocate(iter->second.support);"
    "\t\t\tif (currentPort == &iter->second)\n\t\t\t\tcurrentPort = screenPortAddress != address ? &ports.at(screenPortAddress) : nullptr;\n\t\t\tif (port.IsColor())\n\t\t\t\tallocator.Deallocate(iter->second.support);"
    classix_graf_port_text "${classix_graf_port_text}")
  classix_replace(
    "\t\treturn iter->second;\n\t}\n\t\n\tvoid GrafPortManager::DestroyGrafPort"
    "\t\tconst CGRect dirtyRect = iter->second;\n\t\tupdatedRegions.erase(iter);\n\t\treturn dirtyRect;\n\t}\n\t\n\tvoid GrafPortManager::DestroyGrafPort"
    classix_graf_port_text "${classix_graf_port_text}")
  if(NOT classix_graf_port_text MATCHES "EndUpdate lost its graphics context")
    classix_replace(
      "\t\tconst CGRect dirtyRect = iter->second;\n\t\tupdatedRegions.erase(iter);"
      [=[		auto portIter = ports.find(key);
		if (portIter == ports.end() || !portIter->second.updateClipActive)
			throw std::logic_error("EndUpdate lost its graphics context");
		GrafPortData& data = portIter->second;
		data.updateClipActive = false;
		data.updateVisible.clear();
		data.ApplyClip();
		const CGRect dirtyRect = iter->second;
		updatedRegions.erase(iter);]=]
      classix_graf_port_text "${classix_graf_port_text}")
    if(NOT classix_graf_port_text MATCHES "EndUpdate lost its graphics context")
      message(FATAL_ERROR "Could not restore Classix update clipping")
    endif()
  endif()
  if(NOT classix_graf_port_text MATCHES "updatedRegions\\.erase\\(iter\\)")
    message(FATAL_ERROR "Could not patch Classix EndUpdate region cleanup")
  endif()
  # QuickDraw ColorTable::ctSize is the last index, not the entry count.
  classix_replace( "colorTable->count = palette->pmEntries;"
    "colorTable->count = static_cast<int16_t>(palette->pmEntries - 1);"
    classix_graf_port_text "${classix_graf_port_text}" 2)
  classix_replace( "support.colorTable->count = entries;"
    "support.colorTable->count = static_cast<int16_t>(entries - 1);"
    classix_graf_port_text "${classix_graf_port_text}")
  if(NOT classix_graf_port_text MATCHES "GrafPortManager::PortForBits")
    classix_replace(
      "\tCGContextRef GrafPortManager::ContextOfGrafPort(InterfaceLib::UGrafPort &port)"
      [=[	UGrafPort* GrafPortManager::PortForBits(uint32_t address)
	{
		constexpr uint32_t offset = offsetof(GrafPort, portBits);
		if (address < offset) return nullptr;
		auto iter = ports.find(address - offset);
		if (iter != ports.end()) return iter->second.port;
		for (auto& entry : ports) {
			UGrafPort* port = entry.second.port;
			Common::UInt32 target{};
			if (port->IsColor() &&
					allocator.ReadGuestMemory(port->color.portPixMap.Get(), &target, sizeof(target)) &&
					target.Get() == address)
				return port;
		}
		return nullptr;
	}

	CGContextRef GrafPortManager::ContextOfGrafPort(InterfaceLib::UGrafPort &port)]=]
      classix_graf_port_text "${classix_graf_port_text}")
    if(NOT classix_graf_port_text MATCHES "GrafPortManager::PortForBits")
      message(FATAL_ERROR "Could not implement Classix bitmap port lookup")
    endif()
  endif()
  classix_replace(
    "\t\tport.portBits.bounds = bounds;"
    "\t\tport.portBits.baseAddr = 0;\n\t\tport.portBits.rowBytes = static_cast<int16_t>(((bounds.right.Get() - bounds.left.Get() + 15) / 16) * 2);\n\t\tport.portBits.bounds = bounds;"
    classix_graf_port_text "${classix_graf_port_text}")
  if(NOT classix_graf_port_text MATCHES "port.portBits.baseAddr = 0")
    message(FATAL_ERROR "Could not initialize Classix host-backed gray bitmap storage")
  endif()
  classix_replace(
    "\tCGContextRef GrafPortManager::ContextOfGrafPort("
    [=[	std::vector<CGRect> GrafPortManager::CopyBitsClipRects(UGrafPort& port, bool includeSurfaceClip)
	{
		const auto iter = ports.find(allocator.ToIntPtr(&port));
		if (iter == ports.end())
			throw std::invalid_argument("CopyBits requires a registered port");
		const GrafPortData& data = iter->second;
		const CGRect clip = includeSurfaceClip ? CGRectIntersection(data.guestClip,
			CGContextGetClipBoundingBox(data.drawingContext)) : data.guestClip;
		if (!data.updateClipActive) return {clip};
		std::vector<CGRect> result;
		for (CGRect visible : data.updateVisible) {
			const CGRect rect = CGRectIntersection(clip, visible);
			if (!CGRectIsEmpty(rect) && !CGRectIsNull(rect)) result.push_back(rect);
		}
		return result;
	}

	CGContextRef GrafPortManager::ContextOfGrafPort(]=]
    classix_graf_port_text "${classix_graf_port_text}")
  if(NOT classix_graf_port_text MATCHES "GrafPortManager::CopyBitsClipRects")
    message(FATAL_ERROR "Could not patch Classix CopyBits clipping")
  endif()
  file(WRITE "${classix_graf_port_cpp}" "${classix_graf_port_text}")
  set(classix_patches_cpp "${classix_compat_dir}/InterfaceLib/Patches.cpp")
  file(READ "${classix_patches_cpp}" classix_patches_text)
  classix_replace(
    "void InterfaceLib_GetToolboxTrapAddress(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[namespace {
struct ClassixToolboxTrapThunk {
	PPCVM::Execution::NativeCall call;
	PEF::TransitionVector vector;
	explicit ClassixToolboxTrapThunk(PPCVM::Execution::NativeCallback& callback)
		: call(callback) {}
};

void ClassixUnimplementedToolboxTrap(void*, MachineState*)
{
	throw PPCVM::NotImplementedException("unimplemented toolbox trap");
}

uint32_t ClassixGetToolboxTrapAddress(InterfaceLib::Globals* globals, uint32_t number)
{
	const uint32_t index = number & 0x03ff;
	const auto patched = globals->toolTrapAddresses.find(index);
	if (patched != globals->toolTrapAddresses.end())
		return patched->second;

	void (*callback)(InterfaceLib::Globals*, MachineState*) = nullptr;
	switch (index) {
	case 0x0a7: callback = InterfaceLib_SetRect; break;
	case 0x0a8: callback = InterfaceLib_OffsetRect; break;
	}
	const uint32_t key = callback ? index : 0x400;
	const auto existing = globals->defaultToolTraps.find(key);
	if (existing != globals->defaultToolTraps.end()) {
		auto* thunk = globals->allocator.ToPointer<ClassixToolboxTrapThunk>(existing->second);
		return globals->allocator.ToIntPtr(&thunk->vector);
	}
	if (!callback)
		std::fprintf(stderr, "cocaine: Classix toolbox trap lookup only supports SetRect and OffsetRect; other unpatched traps are unimplemented\n");
	auto& nativeCallback = callback
		? *reinterpret_cast<PPCVM::Execution::NativeCallback*>(callback)
		: ClassixUnimplementedToolboxTrap;
	auto* thunk = globals->allocator.Allocate<ClassixToolboxTrapThunk>(
		"Transition Vector [Classix Toolbox Trap]", nativeCallback);
	struct Guard {
		Common::Allocator& allocator;
		ClassixToolboxTrapThunk* thunk;
		~Guard() { if (thunk) allocator.Deallocate(thunk); }
	} guard{globals->allocator, thunk};
	const uint32_t address = globals->allocator.ToIntPtr(thunk);
	thunk->vector.EntryPoint = globals->allocator.ToIntPtr(&thunk->call);
	thunk->vector.TableOfContents = globals->allocator.ToIntPtr(globals);
	globals->defaultToolTraps.emplace(key, address);
	guard.thunk = nullptr;
	return globals->allocator.ToIntPtr(&thunk->vector);
}
}

void InterfaceLib_GetToolboxTrapAddress(InterfaceLib::Globals* globals, MachineState* state)
{
	state->r3 = ClassixGetToolboxTrapAddress(globals, state->r3);
}]=]
    classix_patches_text "${classix_patches_text}")
  classix_replace(
    "void InterfaceLib_GetToolTrapAddress(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_GetToolTrapAddress(InterfaceLib::Globals* globals, MachineState* state)
{
	state->r3 = ClassixGetToolboxTrapAddress(globals, state->r3);
}]=]
    classix_patches_text "${classix_patches_text}")
  classix_replace(
    "void InterfaceLib_SetToolTrapAddress(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_SetToolTrapAddress(InterfaceLib::Globals* globals, MachineState* state)
{
	globals->toolTrapAddresses[state->r4 & 0x03ff] = state->r3;
}]=]
    classix_patches_text "${classix_patches_text}")
  classix_replace(
    "void InterfaceLib_SetToolboxTrapAddress(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_SetToolboxTrapAddress(InterfaceLib::Globals* globals, MachineState* state)
{
	InterfaceLib_SetToolTrapAddress(globals, state);
}]=]
    classix_patches_text "${classix_patches_text}")
  classix_replace(
    "void InterfaceLib_NGetTrapAddress(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_NGetTrapAddress(InterfaceLib::Globals* globals, MachineState* state)
{
	switch (state->r4 & 0xffff) {
	case 0: InterfaceLib_GetOSTrapAddress(globals, state); return;
	case 1: InterfaceLib_GetToolboxTrapAddress(globals, state); return;
	default: throw std::invalid_argument("NGetTrapAddress received an invalid trap type");
	}
}]=]
    classix_patches_text "${classix_patches_text}")
  classix_replace(
    "void InterfaceLib_NSetTrapAddress(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_NSetTrapAddress(InterfaceLib::Globals* globals, MachineState* state)
{
	switch (state->r5 & 0xffff) {
	case 0: InterfaceLib_SetOSTrapAddress(globals, state); return;
	case 1: InterfaceLib_SetToolboxTrapAddress(globals, state); return;
	default: throw std::invalid_argument("NSetTrapAddress received an invalid trap type");
	}
}]=]
    classix_patches_text "${classix_patches_text}")
  if(NOT classix_patches_text MATCHES "#include \"InterfaceLib.h\"")
    classix_replace( "#include \"Prototypes.h\""
      "#include \"Prototypes.h\"\n#include \"InterfaceLib.h\""
      classix_patches_text "${classix_patches_text}")
  endif()
  if(NOT classix_patches_text MATCHES "#include \"NativeCall.h\"")
    classix_replace( "#include \"InterfaceLib.h\""
      "#include \"InterfaceLib.h\"\n#include \"NativeCall.h\"\n#include \"PEF/Structures.h\"\n#include <cstdio>\n#include <stdexcept>"
      classix_patches_text "${classix_patches_text}")
  endif()
  if(NOT classix_patches_text MATCHES "#include <stdexcept>")
    classix_replace( "#include <cstdio>" "#include <cstdio>\n#include <stdexcept>"
      classix_patches_text "${classix_patches_text}")
  endif()
  if(NOT classix_patches_text MATCHES "ClassixGetToolboxTrapAddress" OR
     NOT classix_patches_text MATCHES "InterfaceLib_SetToolTrapAddress\\(globals, state\\)" OR
     NOT classix_patches_text MATCHES "NGetTrapAddress received an invalid trap type")
    message(FATAL_ERROR "Could not patch Classix toolbox trap lookup")
  endif()
  file(WRITE "${classix_patches_cpp}" "${classix_patches_text}")
  set(classix_toolutils_cpp "${classix_compat_dir}/InterfaceLib/ToolUtils.cpp")
  file(READ "${classix_toolutils_cpp}" classix_toolutils_text)
  classix_replace(
    "void InterfaceLib_BitAnd(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_BitAnd(InterfaceLib::Globals* globals, MachineState* state)
{
	state->r3 &= state->r4;
}]=]
    classix_toolutils_text "${classix_toolutils_text}")
  if(NOT classix_toolutils_text MATCHES "state->r3 &= state->r4;")
    message(FATAL_ERROR "Could not patch Classix BitAnd")
  endif()
  foreach(classix_bitwise IN ITEMS BitOr BitXor BitNot BitShift)
    if(classix_bitwise STREQUAL "BitOr")
      set(classix_bitwise_body "state->r3 |= state->r4;")
    elseif(classix_bitwise STREQUAL "BitXor")
      set(classix_bitwise_body "state->r3 ^= state->r4;")
    elseif(classix_bitwise STREQUAL "BitNot")
      set(classix_bitwise_body "state->r3 = ~state->r3;")
    else()
      set(classix_bitwise_body [=[int count = state->r4 & 0xffff;
	if (count & 0x8000) count -= 0x10000;
	count %= 32;
	state->r3 = count < 0 ? uint32_t(state->r3) >> -count
	                       : uint32_t(state->r3) << count;]=])
    endif()
    classix_replace(
      "void InterfaceLib_${classix_bitwise}(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
      "void InterfaceLib_${classix_bitwise}(InterfaceLib::Globals* globals, MachineState* state)\n{\n\t${classix_bitwise_body}\n}"
      classix_toolutils_text "${classix_toolutils_text}")
    string(FIND "${classix_toolutils_text}" "${classix_bitwise_body}" classix_bitwise_position)
    if(classix_bitwise_position EQUAL -1)
      message(FATAL_ERROR "Could not patch Classix ${classix_bitwise}")
    endif()
  endforeach()
  file(WRITE "${classix_toolutils_cpp}" "${classix_toolutils_text}")
  set(classix_ui_channel "${classix_compat_dir}/InterfaceLib/UIChannel.h")
  file(READ ${classix_ui_channel} classix_ui_channel_text)
  classix_replace(
    "\t\ttemplate<typename T>\n\t\tsize_t WriteToPipe(const T& argument)\n\t\t{\n\t\t\tstatic_assert(!std::is_pointer<T>::value, \"Using WriteToPipe with a pointer type\");\n\t\t\treturn ::write(write.write, &argument, sizeof argument);\n\t\t}"
    "\t\ttemplate<typename T>\n\t\tsize_t WriteToPipe(const T& argument)\n\t\t{\n\t\t\tstatic_assert(!std::is_pointer<T>::value, \"Using WriteToPipe with a pointer type\");\n\t\t\tif constexpr (requires { argument.origin.x; argument.origin.y; argument.size.width; argument.size.height; }) {\n\t\t\t\tstruct WireRect { float x, y, width, height; };\n\t\t\t\tstatic_assert(sizeof(WireRect) == 16);\n\t\t\t\tconst WireRect rect{\n\t\t\t\t\tstatic_cast<float>(argument.origin.x), static_cast<float>(argument.origin.y),\n\t\t\t\t\tstatic_cast<float>(argument.size.width), static_cast<float>(argument.size.height)};\n\t\t\t\treturn ::write(write.write, &rect, sizeof rect);\n\t\t\t}\n\t\t\treturn ::write(write.write, &argument, sizeof argument);\n\t\t}"
    classix_ui_channel_text "${classix_ui_channel_text}")
  classix_replace( "#include <tuple>"
    "#include <tuple>\n#include <string>\n#include <sys/wait.h>\n#include \"kernel/classix_ipc_io.h\""
    classix_ui_channel_text "${classix_ui_channel_text}")
  classix_replace(
    "\t\t\t\tPACK_EXPAND(ReadOne(Ns, std::get<Ns>(storage)));"
    "\t\t\t\tclassix_read_ipc_tuple(fd, storage, std::index_sequence<Ns...>{});"
    classix_ui_channel_text "${classix_ui_channel_text}")
  classix_replace(
    "\t\t\ttemplate<typename TElement>\n\t\t\tinline size_t ReadOne(size_t index, TElement& into)\n\t\t\t{\n\t\t\t\treturn ::read(fd, &into, sizeof into);\n\t\t\t}\n\t\t\t\n"
    ""
    classix_ui_channel_text "${classix_ui_channel_text}")
  classix_replace(
    "\t\t\tPACK_EXPAND(WriteToPipe(argument));"
    "\t\t\t(WriteToPipe(argument), ...);"
    classix_ui_channel_text "${classix_ui_channel_text}" 2)
  classix_replace( "uint8_t response[sizeof(TReturnType)];"
    "using ResponseType = typename std::conditional<std::is_void<TReturnType>::value, uint8_t, TReturnType>::type;\n\t\t\tResponseType response{};"
    classix_ui_channel_text "${classix_ui_channel_text}")
  classix_replace( "::read(read.read, response, sizeof response);"
    "::read(read.read, &response, sizeof response);"
    classix_ui_channel_text "${classix_ui_channel_text}")
  classix_replace( "::read(read.read, &response, sizeof response);"
    "classix_read_ipc_exact(read.read, &response, sizeof response);"
    classix_ui_channel_text "${classix_ui_channel_text}")
  classix_replace( "ReturnNonVoid<TReturnType>(response)"
    "ReturnNonVoid<TReturnType>(reinterpret_cast<const uint8_t*>(&response))"
    classix_ui_channel_text "${classix_ui_channel_text}")
  classix_replace( "return ReturnNonVoid<TReturnType>(reinterpret_cast<const uint8_t*>(&response));"
    "if constexpr (std::is_void<TReturnType>::value)\n\t\t\t\treturn;\n\t\t\telse\n\t\t\t\treturn ReturnNonVoid<TReturnType>(reinterpret_cast<const uint8_t*>(&response));"
    classix_ui_channel_text "${classix_ui_channel_text}")
  classix_replace( "::read(read.read, done, sizeof done);"
    [=[size_t doneBytes = 0;
			while (doneBytes < sizeof done)
			{
				ssize_t count = ::read(read.read, done + doneBytes, sizeof done - doneBytes);
				if (count < 1)
				{
					std::string error = "IPC response closed before DONE for action "
						+ std::to_string(static_cast<unsigned>(message));
					int status = 0;
					pid_t exited = ::waitpid(head, &status, WNOHANG);
					if (exited == head)
					{
						if (WIFEXITED(status))
							error += " (InterfaceLibHead exited "
								+ std::to_string(WEXITSTATUS(status)) + ")";
						else if (WIFSIGNALED(status))
							error += " (InterfaceLibHead signal "
								+ std::to_string(WTERMSIG(status)) + ")";
					}
					throw std::logic_error(error);
				}
				doneBytes += static_cast<size_t>(count);
			}
			]=]
    classix_ui_channel_text "${classix_ui_channel_text}" 2)
  classix_replace(
    "if (memcmp(done, doneReference, sizeof doneReference) != 0)"
    "if (memcmp(done, doneReference, sizeof doneReference) != 0)\n\t\t\t{"
    classix_ui_channel_text "${classix_ui_channel_text}" 2)
  classix_replace( "throw std::logic_error(\"Wrong return type for action\");"
    [=[static constexpr char hex[] = "0123456789abcdef";
				std::string error = "Wrong return type for action "
					+ std::to_string(static_cast<unsigned>(message)) + " (reply ";
				for (unsigned char byte : done)
				{
					error += hex[byte >> 4];
					error += hex[byte & 0x0f];
				}
				error += ")";
				throw std::logic_error(error);
			}]=]
    classix_ui_channel_text "${classix_ui_channel_text}" 2)
  # Tells cocaine the moment QuickDraw has drawn into a window, so the indexed
  # screen mirror can take that drawing before the guest writes screen memory.
  if(NOT classix_ui_channel_text MATCHES "dirtyObserver")
    classix_replace( "\tpublic:\n\t\tUIChannel(const std::string& dockName);\n"
      [=[	public:
		UIChannel(const std::string& dockName);
		
		using DirtyObserver = void (*)(void* context, uint32_t key, const double* rect);
		DirtyObserver dirtyObserver = nullptr;
		void* dirtyContext = nullptr;
		
		template<typename TKey, typename... TRest>
		void NotifyDirty(const TKey& key, const TRest&... rest)
		{
			if constexpr (std::is_convertible<const TKey&, uint32_t>::value)
			{
				double bounds[4];
				const double* rect = nullptr;
				if constexpr (sizeof...(TRest) == 1)
				{
					const auto& value = std::get<0>(std::tie(rest...));
					if constexpr (requires { value.origin.x; value.origin.y; value.size.width; value.size.height; })
					{
						bounds[0] = value.origin.x;
						bounds[1] = value.origin.y;
						bounds[2] = value.size.width;
						bounds[3] = value.size.height;
						rect = bounds;
					}
				}
				dirtyObserver(dirtyContext, static_cast<uint32_t>(key), rect);
			}
		}
		void NotifyDirty() {}
]=]
      classix_ui_channel_text "${classix_ui_channel_text}")
    classix_replace(
      "static_assert(!std::is_pointer<TReturnType>::value, \"Using DoMessage with a pointer type\");\n"
      "static_assert(!std::is_pointer<TReturnType>::value, \"Using DoMessage with a pointer type\");\n\t\t\tif (message == IPCMessage::SetDirtyRect && dirtyObserver)\n\t\t\t\tNotifyDirty(argument...);\n"
      classix_ui_channel_text "${classix_ui_channel_text}")
    if(NOT classix_ui_channel_text MATCHES "NotifyDirty\\(argument")
      message(FATAL_ERROR "Could not patch Classix UIChannel dirty observer")
    endif()
  endif()
  file(WRITE ${classix_ui_channel} "${classix_ui_channel_text}")
  set(classix_interface_header "${classix_compat_dir}/InterfaceLib/InterfaceLib.h")
  file(READ ${classix_interface_header} classix_interface_header_text)
  classix_replace( "UIChannel* uiChannel;"
    "UIChannel* uiChannel = nullptr;\n\t\tuint32_t mainDeviceHandle = 0;\n\t\tuint32_t menuBarHandle = 0;\n\t\tstd::unordered_map<uint32_t, uint32_t> windowRefCons;\n\t\tstd::unordered_map<uint32_t, std::vector<uint32_t>> windowRegionAllocations;\n\t\tstd::unordered_map<uint32_t, uint32_t> toolTrapAddresses;"
    classix_interface_header_text "${classix_interface_header_text}")
  if(NOT classix_interface_header_text MATCHES "windowRegionAllocations")
    classix_replace(
      "std::unordered_map<uint32_t, uint32_t> windowRefCons;"
      "std::unordered_map<uint32_t, uint32_t> windowRefCons;\n\t\tstd::unordered_map<uint32_t, std::vector<uint32_t>> windowRegionAllocations;"
      classix_interface_header_text "${classix_interface_header_text}")
  endif()
  if(NOT classix_interface_header_text MATCHES "windowInvalidations")
    classix_replace(
      "std::unordered_map<uint32_t, std::vector<uint32_t>> windowRegionAllocations;"
      "std::unordered_map<uint32_t, std::vector<uint32_t>> windowRegionAllocations;\n\t\tstd::unordered_map<uint32_t, ClassixInvalidRegion> windowInvalidations;"
      classix_interface_header_text "${classix_interface_header_text}")
  endif()
  if(NOT classix_interface_header_text MATCHES "dialogDefaultItems")
    classix_replace(
      "std::unordered_map<uint32_t, uint32_t> windowRefCons;"
      "std::unordered_map<uint32_t, uint32_t> windowRefCons;\n\t\tstd::unordered_map<uint32_t, int16_t> dialogDefaultItems;"
      classix_interface_header_text "${classix_interface_header_text}")
  endif()
  if(NOT classix_interface_header_text MATCHES "alertStage")
    classix_replace(
      "std::array<std::string, 4> dialogParams;"
      "int32_t alertNumber = -1;\n\t\tint16_t alertStage = 0;\n\t\tstd::array<std::string, 4> dialogParams;"
      classix_interface_header_text "${classix_interface_header_text}")
  endif()
  if(NOT classix_interface_header_text MATCHES "dialogTextItems")
    classix_replace(
      "std::unordered_map<uint32_t, int16_t> dialogDefaultItems;"
      "std::unordered_map<uint32_t, int16_t> dialogDefaultItems;\n\t\tstruct DialogTextItem { uint32_t dialog; uint32_t replacementData; };\n\t\tstd::unordered_map<uint32_t, DialogTextItem> dialogTextItems;"
      classix_interface_header_text "${classix_interface_header_text}")
  endif()
  if(NOT classix_interface_header_text MATCHES "dialogCancelItems")
    classix_replace(
      "std::unordered_map<uint32_t, int16_t> dialogDefaultItems;"
      "std::unordered_map<uint32_t, int16_t> dialogDefaultItems;\n\t\tstd::unordered_map<uint32_t, int16_t> dialogCancelItems;"
      classix_interface_header_text "${classix_interface_header_text}")
  endif()
  if(NOT classix_interface_header_text MATCHES "classixDirectories")
    classix_replace(
      "std::unordered_map<uint32_t, uint32_t> windowRefCons;"
      "std::unordered_map<uint32_t, uint32_t> windowRefCons;\n\t\tstd::string classixApplicationDirectory;\n\t\tuint32_t classixDefaultDirectory = 2;\n\t\tuint32_t classixNextDirectoryID = 4;\n\t\tstd::unordered_map<uint32_t, std::pair<uint32_t, std::string>> classixDirectories;"
      classix_interface_header_text "${classix_interface_header_text}")
  endif()
  if(NOT classix_interface_header_text MATCHES "classixOpenFiles")
    classix_replace( "#include <array>"
      "#include \"kernel/classix_file_manager.h\"\n#include <vector>\n#include <array>"
      classix_interface_header_text "${classix_interface_header_text}")
    classix_replace(
      "std::unordered_map<uint32_t, std::pair<uint32_t, std::string>> classixDirectories;"
      "std::unordered_map<uint32_t, std::pair<uint32_t, std::string>> classixDirectories;\n\t\tstd::vector<ClassixOpenFile> classixOpenFiles;"
      classix_interface_header_text "${classix_interface_header_text}")
  endif()
  classix_replace( "std::unordered_map<uint32_t, CGRect> windowInvalidations;"
    "std::unordered_map<uint32_t, ClassixInvalidRegion> windowInvalidations;"
    classix_interface_header_text "${classix_interface_header_text}")
  classix_replace( "std::unordered_map<uint32_t, ClassixInvalidRect> windowInvalidations;"
    "std::unordered_map<uint32_t, ClassixInvalidRegion> windowInvalidations;"
    classix_interface_header_text "${classix_interface_header_text}")
  classix_replace( "#include <CoreGraphics/CGGeometry.h>\n" ""
    classix_interface_header_text "${classix_interface_header_text}")
  if(NOT classix_interface_header_text MATCHES "classix_window_invalidation.h")
    classix_replace( "#include <array>"
      "#include \"kernel/classix_window_invalidation.h\"\n#include <array>"
      classix_interface_header_text "${classix_interface_header_text}")
  endif()
  if(NOT classix_interface_header_text MATCHES "menuBarHandle")
    classix_replace( "uint32_t mainDeviceHandle = 0;"
      "uint32_t mainDeviceHandle = 0;\n\t\tuint32_t menuBarHandle = 0;"
      classix_interface_header_text "${classix_interface_header_text}")
  endif()
  if(NOT classix_interface_header_text MATCHES "publishedMenuHidden")
    classix_replace("uint32_t menuBarHandle = 0;"
      "uint32_t menuBarHandle = 0;\n\t\tbool publishedMenuHidden = false;"
      classix_interface_header_text "${classix_interface_header_text}")
  endif()
  if(NOT classix_interface_header_text MATCHES "menuBarInitialized")
    classix_replace("bool publishedMenuHidden = false;"
      "bool publishedMenuHidden = false;\n\t\tbool menuBarInitialized = false;"
      classix_interface_header_text "${classix_interface_header_text}")
  endif()
  if(NOT classix_interface_header_text MATCHES "currentDeviceHandle")
    classix_replace( "uint32_t mainDeviceHandle = 0;"
      "uint32_t mainDeviceHandle = 0;\n\t\tuint32_t currentDeviceHandle = 0;"
      classix_interface_header_text "${classix_interface_header_text}")
  endif()
  if(NOT classix_interface_header_text MATCHES "quickdrawError")
    classix_replace( "uint32_t currentDeviceHandle = 0;"
      "uint32_t currentDeviceHandle = 0;\n\t\tint16_t quickdrawError = 0;\n\t\tuint32_t colorTableSeed = 0;"
      classix_interface_header_text "${classix_interface_header_text}")
  endif()
  if(NOT classix_interface_header_text MATCHES "colorTableSeed")
    classix_replace( "int16_t quickdrawError = 0;"
      "int16_t quickdrawError = 0;\n\t\tuint32_t colorTableSeed = 0;"
      classix_interface_header_text "${classix_interface_header_text}")
  endif()
  if(NOT classix_interface_header_text MATCHES "inverseTableData")
    classix_replace( "uint32_t colorTableSeed = 0;"
      "uint32_t colorTableSeed = 0;\n\t\tstd::unordered_map<uint32_t, uint32_t> inverseTableData;"
      classix_interface_header_text "${classix_interface_header_text}")
  endif()
  if(NOT classix_interface_header_text MATCHES "portInverseTables")
    classix_replace( "std::unordered_map<uint32_t, uint32_t> inverseTableData;"
      "std::unordered_map<uint32_t, uint32_t> inverseTableData;\n\t\tstd::unordered_map<uint32_t, uint32_t> portInverseTables;"
      classix_interface_header_text "${classix_interface_header_text}")
  endif()
  if(NOT classix_interface_header_text MATCHES "penPatterns")
    classix_replace(
      "std::unordered_map<uint32_t, uint32_t> toolTrapAddresses;"
      "std::unordered_map<uint32_t, uint32_t> toolTrapAddresses;\n\t\tstd::unordered_map<uint32_t, Pattern> penPatterns;"
      classix_interface_header_text "${classix_interface_header_text}")
  endif()
  if(NOT classix_interface_header_text MATCHES "gworldPixMapPorts")
    classix_replace(
      "std::unordered_map<uint32_t, Pattern> penPatterns;"
      "std::unordered_map<uint32_t, Pattern> penPatterns;\n\t\tstd::unordered_map<uint32_t, uint32_t> gworldPixMapPorts;"
      classix_interface_header_text "${classix_interface_header_text}")
  endif()
  if(NOT classix_interface_header_text MATCHES "classixTimeOffset")
    classix_replace( "namespace InterfaceLib"
      "#include <atomic>\nnamespace InterfaceLib"
      classix_interface_header_text "${classix_interface_header_text}")
    classix_replace( "UIChannel* uiChannel = nullptr;"
      "UIChannel* uiChannel = nullptr;\n\t\tstd::atomic<int64_t> classixTimeOffset{0};"
      classix_interface_header_text "${classix_interface_header_text}")
  endif()
  if(NOT classix_interface_header_text MATCHES "classixTimeOffset")
    message(FATAL_ERROR "Could not add the Classix clock offset")
  endif()
  if(NOT classix_interface_header_text MATCHES "quickdrawGlobalsAddress")
    classix_replace( "UIChannel* uiChannel = nullptr;"
      "UIChannel* uiChannel = nullptr;\n\t\tuint32_t quickdrawGlobalsAddress = 0;"
      classix_interface_header_text "${classix_interface_header_text}")
    if(NOT classix_interface_header_text MATCHES "quickdrawGlobalsAddress")
      message(FATAL_ERROR "Could not add QuickDraw globals address")
    endif()
  endif()
  if(NOT classix_interface_header_text MATCHES "appleEventHandlers")
    classix_replace( "std::unordered_map<uint32_t, uint32_t> toolTrapAddresses;"
      "std::unordered_map<uint32_t, uint32_t> toolTrapAddresses;\n\t\tstruct AppleEventHandler { uint32_t handler; uint32_t refcon; };\n\t\tstd::unordered_map<uint64_t, AppleEventHandler> appleEventHandlers[2];\n\t\tbool appleEventsWarning = false;"
      classix_interface_header_text "${classix_interface_header_text}")
  endif()
  if(NOT classix_interface_header_text MATCHES "defaultToolTraps")
    classix_replace( "std::unordered_map<uint32_t, uint32_t> toolTrapAddresses;"
      "std::unordered_map<uint32_t, uint32_t> toolTrapAddresses;\n\t\tstd::unordered_map<uint32_t, uint32_t> defaultToolTraps;"
      classix_interface_header_text "${classix_interface_header_text}")
  endif()
  if(NOT classix_interface_header_text MATCHES "appleEventHandlers")
    message(FATAL_ERROR "Could not add Classix Apple Event handler tables")
  endif()
  if(NOT classix_interface_header_text MATCHES "windowManagerPortAddress")
    classix_replace( "uint32_t quickdrawGlobalsAddress = 0;"
      "uint32_t quickdrawGlobalsAddress = 0;\n\t\tuint32_t windowManagerPortAddress = 0;"
      classix_interface_header_text "${classix_interface_header_text}")
    if(NOT classix_interface_header_text MATCHES "windowManagerPortAddress")
      message(FATAL_ERROR "Could not add the Classix window manager port")
    endif()
    if(NOT classix_interface_header_text MATCHES "colorWindowManagerPortAddress")
      classix_replace( "uint32_t windowManagerPortAddress = 0;"
        "uint32_t windowManagerPortAddress = 0;\n\t\tuint32_t colorWindowManagerPortAddress = 0;"
        classix_interface_header_text "${classix_interface_header_text}")
    endif()
    if(NOT classix_interface_header_text MATCHES "resourceFileWritable")
      classix_replace( "std::array<std::string, 4> dialogParams;"
        "std::unordered_map<int16_t, bool> resourceFileWritable;\n\t\tstd::array<std::string, 4> dialogParams;"
        classix_interface_header_text "${classix_interface_header_text}")
    endif()
  endif()
  if(NOT classix_interface_header_text MATCHES "displayOriginalMode")
    classix_replace( "uint32_t mainDeviceHandle = 0;"
      "uint32_t mainDeviceHandle = 0;\n\t\tuint32_t displayOriginalMode = 0;\n\t\tstd::unordered_map<uint32_t, bool> displayModeLists;"
      classix_interface_header_text "${classix_interface_header_text}")
    if(NOT classix_interface_header_text MATCHES "displayOriginalMode")
      message(FATAL_ERROR "Could not add the original Classix display mode")
    endif()
    if(NOT classix_interface_header_text MATCHES "displayModeLists")
      classix_replace( "uint32_t displayOriginalMode = 0;"
        "uint32_t displayOriginalMode = 0;\n\t\tstd::unordered_map<uint32_t, bool> displayModeLists;"
        classix_interface_header_text "${classix_interface_header_text}")
    endif()
  endif()
  classix_replace( "uint32_t mainDeviceHandle = 0;"
    "BitMap screenBits{};\n\t\tuint32_t mainDeviceHandle = 0;"
    classix_interface_header_text "${classix_interface_header_text}")
  file(WRITE ${classix_interface_header} "${classix_interface_header_text}")
  set(classix_apple_events_cpp "${classix_compat_dir}/InterfaceLib/AppleEvents.cpp")
  file(READ "${classix_apple_events_cpp}" classix_apple_events_text)
  if(NOT classix_apple_events_text MATCHES "classix_apple_events.h")
    classix_replace( "#include \"Prototypes.h\""
      "#include \"Prototypes.h\"\n#include \"kernel/classix_apple_events.h\""
      classix_apple_events_text "${classix_apple_events_text}")
  endif()
  foreach(classix_ae_op IN ITEMS "Install;install" "Get;get" "Remove;remove")
    list(GET classix_ae_op 0 classix_ae_name)
    list(GET classix_ae_op 1 classix_ae_function)
    classix_replace(
      "void InterfaceLib_AE${classix_ae_name}EventHandler(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
      "void InterfaceLib_AE${classix_ae_name}EventHandler(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tclassix_ae_${classix_ae_function}_handler(globals, state);\n}"
      classix_apple_events_text "${classix_apple_events_text}")
    if(NOT classix_apple_events_text MATCHES "classix_ae_${classix_ae_function}_handler\\(globals, state\\)")
      message(FATAL_ERROR "Could not patch Classix AE${classix_ae_name}EventHandler")
    endif()
  endforeach()
  file(WRITE "${classix_apple_events_cpp}" "${classix_apple_events_text}")
  set(classix_lowmem_cpp "${classix_compat_dir}/InterfaceLib/LowMem.cpp")
  file(READ ${classix_lowmem_cpp} classix_lowmem_text)
  if(NOT classix_lowmem_text MATCHES "#include \"InterfaceLib.h\"")
    classix_replace(
      "#include \"Prototypes.h\""
      "#include \"Prototypes.h\"\n#include \"InterfaceLib.h\""
      classix_lowmem_text "${classix_lowmem_text}")
  endif()
  if(NOT classix_lowmem_text MATCHES "kCurActivateLowMemoryAddress")
    classix_replace(
      "#include \"NotImplementedException.h\""
      "#include \"NotImplementedException.h\"\n\nnamespace {\n\tconstexpr uint32_t kCurActivateLowMemoryAddress = 0x0a64;\n}"
      classix_lowmem_text "${classix_lowmem_text}")
  endif()
  if(NOT classix_lowmem_text MATCHES "kCurDeactiveLowMemoryAddress")
    classix_replace(
      "constexpr uint32_t kCurActivateLowMemoryAddress = 0x0a64;"
      "constexpr uint32_t kCurActivateLowMemoryAddress = 0x0a64;\n\tconstexpr uint32_t kCurDeactiveLowMemoryAddress = 0x0a68;"
      classix_lowmem_text "${classix_lowmem_text}")
  endif()
  if(NOT classix_lowmem_text MATCHES "kMBarHeightLowMemoryAddress")
    classix_replace(
      "constexpr uint32_t kCurActivateLowMemoryAddress = 0x0a64;"
      "constexpr uint32_t kCurActivateLowMemoryAddress = 0x0a64;\n\tconstexpr uint32_t kMBarHeightLowMemoryAddress = 0x0baa;"
      classix_lowmem_text "${classix_lowmem_text}")
  endif()
  string(REPLACE "#include \"kernel/classix_menu_visibility.h\"\n" "" classix_lowmem_text "${classix_lowmem_text}")
  classix_replace("#include \"InterfaceLib.h\""
    "#include \"InterfaceLib.h\"\n#include \"kernel/classix_menu_visibility.h\""
    classix_lowmem_text "${classix_lowmem_text}")
  if(NOT classix_lowmem_text MATCHES "kernel/classix_region.h")
    classix_prepend_once(classix_lowmem_text "${classix_lowmem_text}" "#include \"kernel/classix_region.h\"\n")
  endif()
  classix_replace(
    "void InterfaceLib_LMGetGrayRgn(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    "void InterfaceLib_LMGetGrayRgn(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tclassix_get_gray_region(globals, state);\n}"
    classix_lowmem_text "${classix_lowmem_text}")
  classix_replace(
    "void InterfaceLib_LMGetMBarHeight(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_LMGetMBarHeight(InterfaceLib::Globals* globals, MachineState* state)
{
	state->r3 = static_cast<uint32_t>(static_cast<int32_t>(
		globals->allocator.ToPointer<Common::SInt16>(kMBarHeightLowMemoryAddress)->Get()));
}]=]
    classix_lowmem_text "${classix_lowmem_text}")
  classix_replace(
    "void InterfaceLib_LMSetMBarHeight(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_LMSetMBarHeight(InterfaceLib::Globals* globals, MachineState* state)
{
	globals->allocator.ToPointer<Common::SInt16>(kMBarHeightLowMemoryAddress)->Set(
		static_cast<int16_t>(state->r3));
}]=]
    classix_lowmem_text "${classix_lowmem_text}")
  classix_replace(
    [=[	globals->allocator.ToPointer<Common::SInt16>(kMBarHeightLowMemoryAddress)->Set(
		static_cast<int16_t>(state->r3));]=]
    [=[	auto* height = globals->allocator.ToPointer<Common::SInt16>(kMBarHeightLowMemoryAddress);
	const int16_t newHeight = static_cast<int16_t>(state->r3);
	height->Set(newHeight);
	globals->menuBarInitialized = true;
	classix_sync_menu_visibility(globals);]=]
    classix_lowmem_text "${classix_lowmem_text}")
  string(REPLACE
    [=[	const int16_t oldHeight = height->Get();
	const int16_t newHeight = static_cast<int16_t>(state->r3);
	height->Set(newHeight);
	if (globals->uiChannel && (oldHeight == 0) != (newHeight == 0))
		globals->ipc().PerformAction<void>(InterfaceLib::IPCMessage::SetMenuBarHidden, newHeight == 0);]=]
    [=[	const int16_t newHeight = static_cast<int16_t>(state->r3);
	height->Set(newHeight);
	classix_sync_menu_visibility(globals);]=]
    classix_lowmem_text "${classix_lowmem_text}")
  string(REPLACE
    "\theight->Set(newHeight);\n\tclassix_sync_menu_visibility(globals);"
    "\theight->Set(newHeight);\n\tglobals->menuBarInitialized = true;\n\tclassix_sync_menu_visibility(globals);"
    classix_lowmem_text "${classix_lowmem_text}")
  if(NOT classix_lowmem_text MATCHES "SInt16>\\(kMBarHeightLowMemoryAddress\\)->Get\\(\\)" OR
     NOT classix_lowmem_text MATCHES "classix_sync_menu_visibility")
    message(FATAL_ERROR "Could not patch Classix menu bar height low-memory accessors")
  endif()
  classix_replace(
    "void InterfaceLib_LMGetCurActivate(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_LMGetCurActivate(InterfaceLib::Globals* globals, MachineState* state)
{
	state->r3 = globals->allocator.ToPointer<Common::UInt32>(
		kCurActivateLowMemoryAddress)->Get();
}]=]
    classix_lowmem_text "${classix_lowmem_text}")
  classix_replace(
    "void InterfaceLib_LMSetCurActivate(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_LMSetCurActivate(InterfaceLib::Globals* globals, MachineState* state)
{
	globals->allocator.ToPointer<Common::UInt32>(
		kCurActivateLowMemoryAddress)->Set(state->r3);
}]=]
    classix_lowmem_text "${classix_lowmem_text}")
  classix_replace(
    "void InterfaceLib_LMGetCurDeactive(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_LMGetCurDeactive(InterfaceLib::Globals* globals, MachineState* state)
{
	state->r3 = globals->allocator.ToPointer<Common::UInt32>(
		kCurDeactiveLowMemoryAddress)->Get();
}]=]
    classix_lowmem_text "${classix_lowmem_text}")
  classix_replace(
    "void InterfaceLib_LMSetCurDeactive(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_LMSetCurDeactive(InterfaceLib::Globals* globals, MachineState* state)
{
	globals->allocator.ToPointer<Common::UInt32>(
		kCurDeactiveLowMemoryAddress)->Set(state->r3);
}]=]
    classix_lowmem_text "${classix_lowmem_text}")
  if(NOT classix_lowmem_text MATCHES "kernel/classix_datetime.h")
    classix_replace(
      "#include \"NotImplementedException.h\""
      "#include \"NotImplementedException.h\"\n#include \"kernel/classix_datetime.h\""
      classix_lowmem_text "${classix_lowmem_text}")
  endif()
  classix_replace(
    "void InterfaceLib_LMGetTime(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_LMGetTime(InterfaceLib::Globals* globals, MachineState* state)
{
	state->r3 = classix_datetime_current(globals);
}]=]
    classix_lowmem_text "${classix_lowmem_text}")
  classix_replace(
    "state->r3 = static_cast<uint32_t>(std::time(nullptr)) + 2082844800u;"
    "state->r3 = classix_datetime_current(globals);"
    classix_lowmem_text "${classix_lowmem_text}")
  classix_replace(
    "void InterfaceLib_LMGetTicks(InterfaceLib::Globals* globals, MachineState* state)\n{\n\tthrow PPCVM::NotImplementedException(__func__);\n}"
    [=[void InterfaceLib_LMGetTicks(InterfaceLib::Globals* globals, MachineState* state)
{
	// The Ticks low-memory global is the same counter TickCount returns.
	InterfaceLib_TickCount(globals, state);
}]=]
    classix_lowmem_text "${classix_lowmem_text}")
  if(NOT classix_lowmem_text MATCHES "classix_datetime_current\\(globals\\)" OR
     NOT classix_lowmem_text MATCHES "InterfaceLib_TickCount\\(globals, state\\)")
    message(FATAL_ERROR "Could not patch Classix Time and Ticks low-memory accessors")
  endif()
  file(WRITE ${classix_lowmem_cpp} "${classix_lowmem_text}")
  set(classix_interface_cpp "${classix_compat_dir}/InterfaceLib/InterfaceLib.cpp")
  file(READ ${classix_interface_cpp} classix_interface_cpp_text)
  if(NOT classix_interface_cpp_text MATCHES "classix_release_aux_windows\\(this\\)")
    classix_prepend_once(classix_interface_cpp_text "${classix_interface_cpp_text}" "#include \"kernel/classix_window_def.h\"\n")
    classix_replace(
      "\t\tdelete uiChannel;"
      "\t\tclassix_release_aux_windows(this);\n\t\tdelete uiChannel;"
      classix_interface_cpp_text "${classix_interface_cpp_text}")
  endif()
  if(NOT classix_interface_cpp_text MATCHES "defaultToolTraps")
    classix_replace(
      "\t\tdelete uiChannel;"
      "\t\tfor (const auto& entry : defaultToolTraps)\n\t\t\tallocator.Deallocate(allocator.ToPointer<void>(entry.second));\n\t\tdelete uiChannel;"
      classix_interface_cpp_text "${classix_interface_cpp_text}")
  endif()
  if(NOT classix_interface_cpp_text MATCHES "if \\(menuBarHandle\\)")
    classix_replace( "\t\tdelete uiChannel;"
      "\t\tif (menuBarHandle)\n\t\t\tallocator.Deallocate(allocator.ToPointer<void>(menuBarHandle));\n\t\tdelete uiChannel;"
      classix_interface_cpp_text "${classix_interface_cpp_text}")
  endif()
  if(NOT classix_interface_header_text MATCHES "defaultToolTraps" OR
     NOT classix_interface_cpp_text MATCHES "defaultToolTraps")
    message(FATAL_ERROR "Could not add Classix toolbox trap storage")
  endif()
  classix_replace( "\t\tIPC_NAME(CheckItem),"
    "\t\tIPC_NAME(CheckItem),\n\t\tIPC_NAME(MoveWindow),"
    classix_interface_cpp_text "${classix_interface_cpp_text}")
  classix_replace( "\t\tIPC_NAME(MoveWindow),"
    "\t\tIPC_NAME(MoveWindow),\n\t\tIPC_NAME(SetWindowVisibility),"
    classix_interface_cpp_text "${classix_interface_cpp_text}")
  classix_replace( "\t\tIPC_NAME(SetWindowVisibility),"
    "\t\tIPC_NAME(SetWindowVisibility),\n\t\tIPC_NAME(GetWindowOrigin),"
    classix_interface_cpp_text "${classix_interface_cpp_text}")
  classix_replace( "\t\tIPC_NAME(GetWindowOrigin),"
    "\t\tIPC_NAME(GetWindowOrigin),\n\t\tIPC_NAME(SendBehind),"
    classix_interface_cpp_text "${classix_interface_cpp_text}")
  file(WRITE ${classix_interface_cpp} "${classix_interface_cpp_text}")
