//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Core/Rtt_Build.h"
#include "Core/Rtt_Math.h"
#include "Rtt_LinuxDeviceFrame.h"
#include "Rtt_LinuxBitmap.h"
#include "Rtt_LinuxScreenSurface.h"
#include <vector>

using namespace std;

namespace Rtt
{
	//
	// LinuxDeviceFrame
	//

	LinuxDeviceFrame::LinuxDeviceFrame()
		: fTexture(0)
		, fWidth(0)
		, fHeight(0)
	{
	}

	LinuxDeviceFrame::~LinuxDeviceFrame()
	{
		Clear();
	}

	void LinuxDeviceFrame::Clear()
	{
		if (fTexture != 0)
		{
			glDeleteTextures(1, &fTexture);
		}

		fTexture = 0;
		fWidth = 0;
		fHeight = 0;
	}

	// Windows shows the picture on white, and its transparent parts with it.
	static vector<U8> GetPixelsOnWhite(const LinuxFileBitmap& bitmap)
	{
		const size_t count = (size_t)bitmap.Width() * bitmap.Height();
		const bool hasAlpha = bitmap.GetFormat() == PlatformBitmap::kRGBA;
		const U8* source = (const U8*)bitmap.GetBits(NULL);
		vector<U8> pixels(count * 4, 255);

		for (size_t i = 0; i < count; i++)
		{
			const int background = hasAlpha ? 255 - source[3] : 0;

			for (int channel = 0; channel < 3; channel++)
			{
				pixels[i * 4 + channel] = (U8)(source[channel] + background);
			}

			source += hasAlpha ? 4 : 3;
		}

		return pixels;
	}

	void LinuxDeviceFrame::Load(const string& path)
	{
		Clear();

		const LinuxFileBitmap bitmap(*Rtt_AllocatorCreate(), path.c_str());

		if (!bitmap.GetBits(NULL))
		{
			Rtt_LogException("WARNING: Failed to load the picture of the device from %s\n", path.c_str());
			return;
		}

		GLint maxSize = 0;
		glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxSize);

		if ((GLint)bitmap.Width() > maxSize || (GLint)bitmap.Height() > maxSize)
		{
			Rtt_LogException("WARNING: The picture of the device is larger than the %d pixels that OpenGL supports here: %s\n", maxSize, path.c_str());
			return;
		}

		fWidth = bitmap.Width();
		fHeight = bitmap.Height();

		GLint previousTexture = 0;
		glGetIntegerv(GL_TEXTURE_BINDING_2D, &previousTexture);
		glGenTextures(1, &fTexture);
		glBindTexture(GL_TEXTURE_2D, fTexture);

		// Windows leaves out pixels and does not blend them.
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

		// The engine leaves the alignment of its last upload.
		glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, fWidth, fHeight, 0, GL_RGBA, GL_UNSIGNED_BYTE, GetPixelsOnWhite(bitmap).data());
		glBindTexture(GL_TEXTURE_2D, previousTexture);
	}

	void LinuxDeviceFrame::Draw(ImDrawList& drawList, const SDL_Rect& area, DeviceOrientation::Type orientation) const
	{
		// Clockwise from the top left
		static const ImVec2 kCorners[] = { ImVec2(0, 0), ImVec2(1, 0), ImVec2(1, 1), ImVec2(0, 1) };

		const int turn = orientation == DeviceOrientation::kSidewaysLeft ? 3
			: orientation == DeviceOrientation::kUpsideDown ? 2
			: orientation == DeviceOrientation::kSidewaysRight ? 1
			: 0;

		const float left = (float)area.x;
		const float top = (float)area.y;
		const float right = (float)(area.x + area.w);
		const float bottom = (float)(area.y + area.h);

		drawList.AddImageQuad((ImTextureID)(intptr_t)fTexture, ImVec2(left, top), ImVec2(right, top), ImVec2(right, bottom), ImVec2(left, bottom),
			kCorners[turn], kCorners[(turn + 1) % 4], kCorners[(turn + 2) % 4], kCorners[(turn + 3) % 4]);
	}

	//
	// LinuxScreenBuffer
	//

	LinuxScreenBuffer::LinuxScreenBuffer()
		: fFramebuffer(0)
		, fColors(0)
		, fDepths(0)
		, fResolvedFramebuffer(0)
		, fTexture(0)
		, fWidth(0)
		, fHeight(0)
		, fIsAntialiased(false)
	{
	}

	LinuxScreenBuffer::~LinuxScreenBuffer()
	{
		Release();
	}

	void LinuxScreenBuffer::Create(int width, int height)
	{
		if (fFramebuffer != 0 && width == fWidth && height == fHeight)
		{
			return;
		}

		if (fFramebuffer == 0)
		{
			glGenFramebuffers(1, &fFramebuffer);
			glGenRenderbuffers(1, &fColors);
			glGenRenderbuffers(1, &fDepths);
			glGenFramebuffers(1, &fResolvedFramebuffer);
			glGenTextures(1, &fTexture);
		}

		fWidth = width;
		fHeight = height;

		GLint previousTexture = 0;
		glGetIntegerv(GL_TEXTURE_BINDING_2D, &previousTexture);
		glBindTexture(GL_TEXTURE_2D, fTexture);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
		glBindTexture(GL_TEXTURE_2D, previousTexture);

		glBindFramebuffer(GL_FRAMEBUFFER, fResolvedFramebuffer);
		glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, fTexture, 0);
		const GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);

		if (status != GL_FRAMEBUFFER_COMPLETE)
		{
			Rtt_LogException("ERROR: Failed to make a picture of %d x %d pixels for the device (0x%x)\n", width, height, status);
		}

		CreateStorage();
	}

	void LinuxScreenBuffer::SetAntialiased(bool isAntialiased)
	{
		if (fFramebuffer != 0 && isAntialiased != fIsAntialiased)
		{
			fIsAntialiased = isAntialiased;
			CreateStorage();
		}
	}

	void LinuxScreenBuffer::CreateStorage() const
	{
		Bind();

		GLint maxSamples = 0;
		glGetIntegerv(GL_MAX_SAMPLES, &maxSamples);
		GLenum status = GL_FRAMEBUFFER_UNSUPPORTED;

		// The samples and the formats of the window
		for (GLint samples = fIsAntialiased ? Min<GLint>(LinuxScreenSurface::kMaxSamples, maxSamples) : 0; samples >= 0 && status != GL_FRAMEBUFFER_COMPLETE; samples--)
		{
			glBindRenderbuffer(GL_RENDERBUFFER, fColors);
			glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_RGBA8, fWidth, fHeight);
			glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, fColors);

			glBindRenderbuffer(GL_RENDERBUFFER, fDepths);
			glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_DEPTH24_STENCIL8, fWidth, fHeight);
			glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, fDepths);

			status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
		}

		glBindRenderbuffer(GL_RENDERBUFFER, 0);

		if (status != GL_FRAMEBUFFER_COMPLETE)
		{
			Rtt_LogException("ERROR: Failed to make a screen of %d x %d pixels for the device (0x%x)\n", fWidth, fHeight, status);
			return;
		}

		glClearColor(0, 0, 0, 1);
		glClear(GL_COLOR_BUFFER_BIT);
	}

	void LinuxScreenBuffer::Release()
	{
		if (fFramebuffer == 0)
		{
			return;
		}

		Unbind();
		glDeleteFramebuffers(1, &fFramebuffer);
		glDeleteRenderbuffers(1, &fColors);
		glDeleteRenderbuffers(1, &fDepths);
		glDeleteFramebuffers(1, &fResolvedFramebuffer);
		glDeleteTextures(1, &fTexture);
		fFramebuffer = 0;
		fIsAntialiased = false;
	}

	void LinuxScreenBuffer::Bind() const
	{
		if (fFramebuffer != 0)
		{
			glBindFramebuffer(GL_FRAMEBUFFER, fFramebuffer);
		}
	}

	void LinuxScreenBuffer::Unbind() const
	{
		if (fFramebuffer != 0)
		{
			glBindFramebuffer(GL_FRAMEBUFFER, 0);
		}
	}

	void LinuxScreenBuffer::Draw(ImDrawList& drawList, int x, int y) const
	{
		drawList.AddCallback(Resolve, const_cast<LinuxScreenBuffer*>(this));

		// The rows of an OpenGL picture start at the bottom.
		drawList.AddImage((ImTextureID)(intptr_t)fTexture, ImVec2((float)x, (float)y), ImVec2((float)(x + fWidth), (float)(y + fHeight)), ImVec2(0, 1), ImVec2(1, 0));
		drawList.AddCallback(ImDrawCallback_ResetRenderState, NULL);
	}

	void LinuxScreenBuffer::Resolve(const ImDrawList* drawList, const ImDrawCmd* command)
	{
		const LinuxScreenBuffer& buffer = *(const LinuxScreenBuffer*)command->UserCallbackData;

		glDisable(GL_SCISSOR_TEST);
		glBindFramebuffer(GL_READ_FRAMEBUFFER, buffer.fFramebuffer);
		glBindFramebuffer(GL_DRAW_FRAMEBUFFER, buffer.fResolvedFramebuffer);
		glBlitFramebuffer(0, 0, buffer.fWidth, buffer.fHeight, 0, 0, buffer.fWidth, buffer.fHeight, GL_COLOR_BUFFER_BIT, GL_NEAREST);
		glBindFramebuffer(GL_FRAMEBUFFER, 0);

		// The frame does not show through transparent parts of the screen.
		glDisable(GL_BLEND);
	}
}
