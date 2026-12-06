// SPDX-License-Identifier: GPL-3.0-or-later
// The GUI's virtual screen: SCREEN_HEIGHT units down, and across it as many as
// r_aspectRatio's shape gives.

#ifndef __GUI_SCREEN_H__
#define __GUI_SCREEN_H__

#include "DeviceContext.h"

// The GUI units across the whole screen: 640 at 4:3, 853 1/3 at 16:9. The game's
// fullscreen GUIs, the HUD, the console and the loading screen all lay out this
// width (#456); 640 across at every shape put a 16:9 menu's right quarter off screen.
inline float GuiScreenWidth() {
	return SCREEN_WIDTH / Max( deviceContext->GetAspectRatioCorrection(), 0.001f );
}

#endif /* !__GUI_SCREEN_H__ */
