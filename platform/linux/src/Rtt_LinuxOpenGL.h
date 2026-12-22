//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#pragma once

#include <SDL.h>
#include <string>

namespace Rtt
{
	/// Creates the OpenGL context of a window and tells the user when the driver has less than the engine needs
	class LinuxOpenGL
	{
	public:
		/// Creates a context of OpenGL 3.0, or of 2.1 when the driver has no 3.0, and makes it the current one.
		/// Returns NULL, with the reason in SDL_GetError(), when the driver has less than that.
		SDL_GLContext CreateContext(SDL_Window* window);

		/// Prints that the window cannot be opened, and shows it in a dialog too when isDialogWanted is true.
		void ReportError(bool isSimulator, bool isDialogWanted) const;

	private:
		bool IsDriverSufficient();

		std::string fVersion;
		std::string fMissingExtensions;
	};
}
