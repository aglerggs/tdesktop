/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

namespace Ui {
class RpWidget;
} // namespace Ui

namespace Window {
class SessionController;
} // namespace Window

// aglergram: fun things — drawing over the window like in osu!,
// Manta Style illusions of the window and the morning weather.
namespace Window::Liquid {

// Shortcuts (Ctrl+Shift+D to draw) and the weather greeting at start.
void StartFun(not_null<SessionController*> controller);

// Drawing: the strokes stay over the window until they are erased.
void ToggleDrawing(not_null<SessionController*> controller);
void ClearDrawing(not_null<SessionController*> controller);

// Two illusions of the window for 15 seconds, then only the original.
void CastManta(not_null<SessionController*> controller);
[[nodiscard]] not_null<Ui::RpWidget*> CreateMantaButton(
	not_null<Ui::RpWidget*> parent,
	Fn<void()> clicked);

// The city for the weather greeting.
void ShowWeatherBox(not_null<SessionController*> controller);

} // namespace Window::Liquid
