//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#pragma once

#include "Rtt_DeviceOrientation.h"
#include "imgui/imgui.h"
#include <SDL.h>
#include <SDL_opengl.h>
#include <string>

namespace Rtt
{
	/// The picture of a simulated device around its screen
	class LinuxDeviceFrame
	{
	public:
		LinuxDeviceFrame();
		~LinuxDeviceFrame();

		LinuxDeviceFrame(const LinuxDeviceFrame&) = delete;
		LinuxDeviceFrame& operator=(const LinuxDeviceFrame&) = delete;

		/// Replaces the picture. Logs a warning and has none when the file cannot be used.
		void Load(const std::string& path);
		void Clear();

		bool IsLoaded() const { return fTexture != 0; }

		/// The size of the upright picture in its own pixels
		int GetWidth() const { return fWidth; }
		int GetHeight() const { return fHeight; }

		/// Draws the picture into an area of the window, turned with the device.
		void Draw(ImDrawList& drawList, const SDL_Rect& area, DeviceOrientation::Type orientation) const;

	private:
		GLuint fTexture;
		int fWidth;
		int fHeight;
	};

	/// Takes the place of the window for a project whose device has a frame, so that the project renders its screen and nothing else.
	class LinuxScreenBuffer
	{
	public:
		LinuxScreenBuffer();
		~LinuxScreenBuffer();

		LinuxScreenBuffer(const LinuxScreenBuffer&) = delete;
		LinuxScreenBuffer& operator=(const LinuxScreenBuffer&) = delete;

		/// Makes OpenGL render into a buffer of this size until Release() is called.
		void Create(int width, int height);

		/// Gives the buffer several samples per pixel, or one, and clears it. It has one after Create(), because more of them cost much without a graphics card.
		void SetAntialiased(bool isAntialiased);

		/// Makes OpenGL render into the window.
		void Release();

		/// Switch between the buffer and the window while the buffer exists.
		void Bind() const;
		void Unbind() const;

		/// Shows the screen at a point of the window when the list is rendered.
		void Draw(ImDrawList& drawList, int x, int y) const;

	private:
		static void Resolve(const ImDrawList* drawList, const ImDrawCmd* command);

		void CreateStorage() const;

		GLuint fFramebuffer;
		GLuint fColors;
		GLuint fDepths;

		/// Holds one sample per pixel, which is what can be drawn
		GLuint fResolvedFramebuffer;
		GLuint fTexture;

		int fWidth;
		int fHeight;
		bool fIsAntialiased;
	};
}
