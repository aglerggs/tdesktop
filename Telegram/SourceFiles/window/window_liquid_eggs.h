/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

namespace Window {
class SessionController;
} // namespace Window

// aglergram: hidden easter eggs.
namespace Window::Liquid {

// The Konami code and shaking the window.
void StartEggs(not_null<SessionController*> controller);

// Hidden commands of the palette.
void DoBarrelRoll(not_null<SessionController*> controller);
void RoshanTimer(not_null<SessionController*> controller, bool reset);

// Counts clicks on the userpic in the main menu, the fifth one spins it.
void TrackUserpicClicks(not_null<QWidget*> userpic);

} // namespace Window::Liquid
