#include "ClassixDesktop.h"

#include <algorithm>

CGRect classix_desktop_bounds()
{
	@autoreleasepool {
		return NSRectToCGRect(ClassixDesktopBounds());
	}
}

double classix_desktop_menu_height()
{
	@autoreleasepool {
		const double hostHeight = ClassixHostMenuHeight();
		return hostHeight - std::max(0.0, std::ceil(hostHeight - 20.0));
	}
}

void classix_desktop_set_size(int width, int height)
{
	@autoreleasepool {
		ClassixSetDesktopSize(width, height);
	}
}
