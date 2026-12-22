//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#pragma once

#include "Core/Rtt_Types.h"
#include "imgui/imgui.h"

#include <map>
#include <set>
#include <string>
#include <vector>

namespace Rtt
{
	/// The font of one ImGui context. It starts with Latin-1 and loads other letters when a text needs them,
	/// from the engine's font or from the fonts installed in the system.
	class LinuxDialogFont
	{
	public:
		LinuxDialogFont() : fAtlas(NULL), fOutlineTop(0) {}

		/// Creates the font of the current ImGui context.
		void Init();

		/// Loads the letters of a text ahead of the first frame, so that its size can be measured.
		void AddText(const std::string& text);

		/// Loads the letters that the last frame could not draw. The current ImGui context has to be the font's.
		/// Returns true when there were any, which makes the draw data of that frame invalid.
		bool AddMissingLetters();

		/// Measures a text, wrapped at the given width unless that is zero.
		ImVec2 GetTextSize(const std::string& text, float wrapWidth) const;

	private:
		struct Letter
		{
			int width;
			int height;
			ImVec2 offset;
			float advance;
			std::vector<U8> pixels;
		};

		bool Load(const std::set<ImWchar>& letters);
		void LoadFromSystem(std::set<ImWchar>& letters);
		void Build();

		ImFontAtlas* fAtlas;
		float fOutlineTop;
		ImVector<ImWchar> fMissingLetters;
		std::map<ImWchar, Letter> fLetters;
		std::set<ImWchar> fUnavailableLetters;
	};
}; // namespace Rtt
