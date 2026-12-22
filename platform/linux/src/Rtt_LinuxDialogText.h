//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#pragma once

#include <string>
#include <vector>

namespace Rtt
{
	/// The text of a message in a dialog, in which the user can click the links
	class LinuxDialogText
	{
	public:
		LinuxDialogText() {}

		/// The web addresses in the text and its links in Markdown become links.
		LinuxDialogText(const std::string& text);

		/// A build can fail with a message in HTML, whose tags are not shown.
		static LinuxDialogText FromBuildMessage(const std::string& message);

		bool IsEmpty() const { return fText.empty(); }
		const std::string& GetText() const { return fText; }

		/// Draws the text and returns the address of the link that was pressed, or an empty string.
		std::string Draw(float wrapWidth, bool& isEnterPressed) const;

	private:
		struct Link
		{
			size_t begin;
			size_t end;
			std::string address;
		};

		bool AddMarkdownLink(const std::string& text, size_t& position);
		bool AddWebAddress(const std::string& text, size_t& position);
		void AddLink(const std::string& label, const std::string& address);

		bool DrawLink(const char* begin, const char* end) const;

		std::string fText;

		/// In the order of the text
		std::vector<Link> fLinks;
	};
}
