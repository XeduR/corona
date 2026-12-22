//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Rtt_LinuxOpenGL.h"
#include <SDL_opengl.h>
#include <stdio.h>

namespace Rtt
{
	static const int kMinMajorVersion = 2;
	static const int kMinMinorVersion = 1;
	static const std::string kMinVersion = std::to_string(kMinMajorVersion) + "." + std::to_string(kMinMinorVersion);

	SDL_GLContext LinuxOpenGL::CreateContext(SDL_Window* window)
	{
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE | SDL_GL_CONTEXT_PROFILE_COMPATIBILITY);
		SDL_GLContext context = SDL_GL_CreateContext(window);

		if (!context)
		{
			// Without a profile, SDL asks for whatever the driver has, so an older version can be named in the message.
			SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, kMinMajorVersion);
			SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, kMinMinorVersion);
			SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, 0);
			context = SDL_GL_CreateContext(window);
		}

		if (context && !IsDriverSufficient())
		{
			SDL_GL_DeleteContext(context);
			context = NULL;
		}

		return context;
	}

	bool LinuxOpenGL::IsDriverSufficient()
	{
		const char* version = (const char*)glGetString(GL_VERSION);
		fVersion = version ? version : "";

		int major = 0;
		int minor = 0;
		sscanf(fVersion.c_str(), "%d.%d", &major, &minor);

		if (major < kMinMajorVersion || (major == kMinMajorVersion && minor < kMinMinorVersion))
		{
			SDL_SetError("The driver has OpenGL %s", fVersion.c_str());
			return false;
		}

		fMissingExtensions.clear();

		// The renderer uses both, and they are part of OpenGL since 3.0.
		for (const char* extension : { "GL_ARB_framebuffer_object", "GL_ARB_vertex_array_object" })
		{
			if (major < 3 && !SDL_GL_ExtensionSupported(extension))
			{
				fMissingExtensions.append(fMissingExtensions.empty() ? "" : ", ").append(extension);
			}
		}

		if (!fMissingExtensions.empty())
		{
			SDL_SetError("The driver has OpenGL %s without %s", fVersion.c_str(), fMissingExtensions.c_str());
			return false;
		}

		return true;
	}

	void LinuxOpenGL::ReportError(bool isSimulator, bool isDialogWanted) const
	{
		const std::string reason = SDL_GetError();
		std::string message;

		if (isSimulator)
		{
			const std::string requirement = fMissingExtensions.empty() ? "Minimum OpenGL version required:  " + kMinVersion : "Missing OpenGL extensions:  " + fMissingExtensions;
			message = "This machine does not meet the Solar2D Simulator's minimum video hardware requirements.\n\n" + requirement
				+ "\nYour machine's OpenGL version:  " + (fVersion.empty() ? "Unknown" : fVersion);
		}
		else
		{
			const std::string requirement = fMissingExtensions.empty() ? "OpenGL " + kMinVersion + " or higher" : fMissingExtensions + ", part of OpenGL since 3.0,";
			message = "Your video hardware or driver does not meet this application's minimum requirements.\nA video driver supporting " + requirement
				+ " is required.\n\nPlease upgrade your video driver and try again.";
		}

		fprintf(stderr, "ERROR: %s\n\n%s\n", message.c_str(), reason.c_str());

		if (isDialogWanted && SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_WARNING, isSimulator ? "Warning" : "Error", message.c_str(), NULL) != 0)
		{
			fprintf(stderr, "WARNING: The message cannot be shown in a dialog. %s\n", SDL_GetError());
		}
	}
}
