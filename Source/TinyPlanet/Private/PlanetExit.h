// Leaving the game for good from the 退出游戏 button.
#pragma once

namespace PlanetExit
{
	/**
	 * Phones: back to the home screen at once, then the process ends. The engine's own quit on iOS runs the whole
	 * engine shutdown first and can hang there (the app just freezes), so this skips it: everything is already saved
	 * as it changes, and the log is flushed first. Elsewhere it does nothing and returns false.
	 */
	bool LeaveNow();
}
