//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Rtt_LinuxDialogText.h"

#include "imgui/imgui.h"
#include "imgui/imgui_internal.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <strings.h>

using namespace std;

namespace Rtt
{
	static bool StartsWith(const string& text, size_t position, const char* start)
	{
		return position < text.size() && strncasecmp(text.c_str() + position, start, strlen(start)) == 0;
	}

	/// Returns the position after "http://" or "https://", or string::npos.
	static size_t FindHost(const string& text, size_t position)
	{
		for (const char* scheme : { "https://", "http://" })
		{
			const size_t host = position + strlen(scheme);

			if (StartsWith(text, position, scheme) && host < text.size() && isalnum((unsigned char)text[host]))
			{
				return host;
			}
		}

		return string::npos;
	}

	//
	// HTML
	//

	struct Tag
	{
		string name;		// in lower case
		string attributes;
		bool isEnd;
		size_t end;		// the position after the tag
	};

	static bool ReadTag(const string& html, size_t position, Tag& tag)
	{
		static const set<string> kNames = {
			"!doctype", "a", "article", "b", "blockquote", "body", "br", "center", "code", "div", "em", "font", "footer", "h1", "h2", "h3", "h4", "h5", "h6", "head", "header",
			"hr", "html", "i", "li", "link", "main", "meta", "nav", "ol", "p", "pre", "script", "section", "small", "span", "strong", "style", "table", "tbody", "td", "th",
			"thead", "title", "tr", "u", "ul" };

		if (html[position] != '<')
		{
			return false;
		}

		tag.isEnd = StartsWith(html, position, "</");
		const size_t nameStart = position + (tag.isEnd ? 2 : 1);
		size_t nameEnd = nameStart;

		while (nameEnd < html.size() && (isalnum((unsigned char)html[nameEnd]) || html[nameEnd] == '!'))
		{
			nameEnd++;
		}

		const size_t end = html.find('>', nameEnd);

		if (end == string::npos)
		{
			return false;
		}

		tag.name = html.substr(nameStart, nameEnd - nameStart);
		transform(tag.name.begin(), tag.name.end(), tag.name.begin(), [](unsigned char character) { return (char)tolower(character); });
		tag.attributes = html.substr(nameEnd, end - nameEnd);
		tag.end = end + 1;

		const bool isNameComplete = tag.attributes.empty() || tag.attributes[0] == '/' || isspace((unsigned char)tag.attributes[0]);
		return isNameComplete && kNames.count(tag.name) > 0;
	}

	/// Messages can hold single tags without being HTML, such as "<a>" in the name of a type.
	static bool IsHtml(const string& text)
	{
		Tag tag;

		for (size_t i = text.find('<'); i != string::npos; i = text.find('<', i + 1))
		{
			if (ReadTag(text, i, tag) && (tag.isEnd || tag.name == "br" || tag.name == "html" || tag.name == "!doctype"))
			{
				return true;
			}
		}

		return false;
	}

	static void AppendUtf8(string& text, unsigned long character)
	{
		char buffer[5];
		text.append(ImTextCharToUtf8(buffer, (unsigned int)character));
	}

	/// Appends the character that an entity stands for and moves behind it.
	static bool ReadEntity(const string& html, size_t& position, string& text)
	{
		static const map<string, string> kEntities = { { "amp", "&" }, { "lt", "<" }, { "gt", ">" }, { "quot", "\"" }, { "apos", "'" }, { "nbsp", " " } };
		const size_t kMaxLength = 10;
		const size_t end = html.find(';', position);

		if (html[position] != '&' || end == string::npos || end - position > kMaxLength)
		{
			return false;
		}

		const string name = html.substr(position + 1, end - position - 1);

		if (name.size() > 1 && name[0] == '#')
		{
			const bool isHexadecimal = tolower((unsigned char)name[1]) == 'x';
			char* numberEnd = NULL;
			const unsigned long character = strtoul(name.c_str() + (isHexadecimal ? 2 : 1), &numberEnd, isHexadecimal ? 16 : 10);

			if (*numberEnd != 0 || character == 0 || character > 0x10FFFF)
			{
				return false;
			}

			AppendUtf8(text, character);
		}
		else
		{
			const auto entity = kEntities.find(name);

			if (entity == kEntities.end())
			{
				return false;
			}

			text.append(entity->second);
		}

		position = end + 1;
		return true;
	}

	static string DecodeEntities(const string& html)
	{
		string text;

		for (size_t i = 0; i < html.size();)
		{
			if (!ReadEntity(html, i, text))
			{
				text.push_back(html[i++]);
			}
		}

		return text;
	}

	/// Returns the web address that an <a> tag leads to, or an empty string.
	static string GetAddress(const string& attributes)
	{
		size_t start = 0;

		while (start < attributes.size() && !StartsWith(attributes, start, "href="))
		{
			start++;
		}

		start += strlen("href=");

		if (start >= attributes.size())
		{
			return "";
		}

		const bool isQuoted = attributes[start] == '"' || attributes[start] == '\'';
		const size_t end = isQuoted ? attributes.find(attributes[start], start + 1) : attributes.find_first_of(" \t\r\n", start);
		start += isQuoted ? 1 : 0;

		const string address = DecodeEntities(attributes.substr(start, end == string::npos ? end : end - start));
		return FindHost(address, 0) == string::npos ? "" : address;
	}

	static void EndLine(string& text, int lineBreaks)
	{
		text.erase(text.find_last_not_of(" \t") + 1);

		while (!text.empty() && lineBreaks > 0)
		{
			const bool hasLineBreak = (int)text.size() >= lineBreaks && text.compare(text.size() - lineBreaks, lineBreaks, string(lineBreaks, '\n')) == 0;

			if (hasLineBreak)
			{
				break;
			}

			text.push_back('\n');
		}
	}

	/// Turns HTML into plain text whose links are written in Markdown.
	static string ConvertHtml(const string& html)
	{
		static const set<string> kHiddenElements = { "head", "script", "style" };
		static const set<string> kParagraphs = { "blockquote", "h1", "h2", "h3", "h4", "h5", "h6", "p", "pre", "table", "ol", "ul" };
		static const set<string> kLines = { "article", "body", "center", "div", "footer", "header", "hr", "li", "main", "nav", "section", "tr" };

		// Windows shows the line breaks of a message that only has some tags.
		Tag tag;
		size_t firstTag = html.find('<');
		const bool isPage = firstTag != string::npos && ReadTag(html, firstTag, tag) && (tag.name == "html" || tag.name == "!doctype");

		string text;
		string address;
		size_t labelStart = 0;

		for (size_t i = 0; i < html.size();)
		{
			if (StartsWith(html, i, "<!--"))
			{
				const size_t end = html.find("-->", i);
				i = end == string::npos ? html.size() : end + 3;
			}
			else if (ReadTag(html, i, tag))
			{
				i = tag.end;

				if (kHiddenElements.count(tag.name) && !tag.isEnd)
				{
					Tag endTag;

					while (i < html.size() && !(ReadTag(html, i, endTag) && endTag.isEnd && endTag.name == tag.name))
					{
						i++;
					}

					i = i < html.size() ? endTag.end : i;
				}
				else if (tag.name == "a")
				{
					if (tag.isEnd && !address.empty())
					{
						string label = text.substr(min(labelStart, text.size()));
						replace(label.begin(), label.end(), '\n', ' ');
						text.erase(min(labelStart, text.size()));
						text.append("[" + label + "](" + address + ")");
					}

					address = tag.isEnd ? "" : GetAddress(tag.attributes);
					labelStart = text.size();
				}
				else if (tag.name == "br")
				{
					text.push_back('\n');
				}
				else if (kParagraphs.count(tag.name))
				{
					EndLine(text, 2);
				}
				else if (kLines.count(tag.name))
				{
					EndLine(text, 1);
				}
				else if ((tag.name == "td" || tag.name == "th") && tag.isEnd)
				{
					text.push_back(' ');
				}
			}
			else if (isPage && isspace((unsigned char)html[i]))
			{
				if (!text.empty() && !isspace((unsigned char)text.back()))
				{
					text.push_back(' ');
				}

				i++;
			}
			else if (!ReadEntity(html, i, text))
			{
				text.push_back(html[i++]);
			}
		}

		text.erase(text.find_last_not_of(" \t\r\n") + 1);
		return text;
	}

	//
	// LinuxDialogText
	//

	LinuxDialogText::LinuxDialogText(const string& text)
	{
		for (size_t i = 0; i < text.size();)
		{
			if (!AddMarkdownLink(text, i) && !AddWebAddress(text, i))
			{
				fText.push_back(text[i++]);
			}
		}
	}

	LinuxDialogText LinuxDialogText::FromBuildMessage(const string& message)
	{
		if (IsHtml(message))
		{
			const string text = ConvertHtml(message);

			if (!text.empty())
			{
				return LinuxDialogText(text);
			}
		}

		return LinuxDialogText(message);
	}

	/// Adds "[label](address)" and moves behind it.
	bool LinuxDialogText::AddMarkdownLink(const string& text, size_t& position)
	{
		if (text[position] != '[')
		{
			return false;
		}

		const size_t labelEnd = text.find("](", position);
		const size_t addressStart = labelEnd == string::npos ? labelEnd : labelEnd + 2;

		if (labelEnd == string::npos || FindHost(text, addressStart) == string::npos)
		{
			return false;
		}

		const string label = text.substr(position + 1, labelEnd - position - 1);
		size_t addressEnd = addressStart;
		int openBrackets = 0;

		// an address can have pairs of brackets itself
		while (addressEnd < text.size() && !isspace((unsigned char)text[addressEnd]) && (text[addressEnd] != ')' || openBrackets > 0))
		{
			openBrackets += text[addressEnd] == '(' ? 1 : text[addressEnd] == ')' ? -1 : 0;
			addressEnd++;
		}

		const bool isComplete = addressEnd < text.size() && text[addressEnd] == ')';

		if (!isComplete || label.find('\n') != string::npos || label.find('[') != string::npos)
		{
			return false;
		}

		const string address = text.substr(addressStart, addressEnd - addressStart);
		const bool isBlank = label.find_first_not_of(" \t") == string::npos;
		AddLink(isBlank ? address : label, address);
		position = addressEnd + 1;
		return true;
	}

	/// Adds the web address that starts at the position and moves behind it.
	bool LinuxDialogText::AddWebAddress(const string& text, size_t& position)
	{
		const size_t host = FindHost(text, position);

		if (host == string::npos || (position > 0 && isalnum((unsigned char)text[position - 1])))
		{
			return false;
		}

		const string address = text.substr(position, text.find_first_of(" \t\r\n<>\"'`", position) - position);
		const bool hasOpenBracket = address.find('(') != string::npos;
		const size_t end = address.find_last_not_of(hasOpenBracket ? ".,;:!?]" : ".,;:!?])") + 1;

		AddLink(address.substr(0, end), address.substr(0, end));
		position += end;
		return true;
	}

	void LinuxDialogText::AddLink(const string& label, const string& address)
	{
		const size_t begin = fText.size();
		fText.append(label);
		fLinks.push_back({ begin, fText.size(), address });
	}

	bool LinuxDialogText::DrawLink(const char* begin, const char* end) const
	{
		ImVec4 color = ImGui::GetStyleColorVec4(ImGuiCol_NavHighlight);
		color.w = 1;

		const ImVec2 position = ImGui::GetCursorScreenPos();
		const ImVec2 size = ImGui::CalcTextSize(begin, end);

		// a link that is wrapped has a part on each line
		ImGui::PushID(begin);
		const bool isPressed = ImGui::InvisibleButton("##link", size);
		ImGui::PopID();

		const ImRect bounds(position.x, position.y, position.x + size.x, position.y + size.y);
		ImDrawList* drawList = ImGui::GetWindowDrawList();
		drawList->AddText(position, ImGui::GetColorU32(color), begin, end);
		drawList->AddLine(ImVec2(bounds.Min.x, bounds.Max.y - 1), ImVec2(bounds.Max.x, bounds.Max.y - 1), ImGui::GetColorU32(color));
		ImGui::RenderNavHighlight(bounds, ImGui::GetItemID());

		if (ImGui::IsItemHovered())
		{
			ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
		}

		return isPressed;
	}

	string LinuxDialogText::Draw(float wrapWidth, bool& isEnterPressed) const
	{
		string pressedAddress;
		const char* text = fText.c_str();
		const char* textEnd = text + fText.size();
		const ImFont* font = ImGui::GetFont();
		const float scale = ImGui::GetFontSize() / font->FontSize;

		ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(ImGui::GetStyle().ItemSpacing.x, 0));

		for (const char* line = text; line < textEnd;)
		{
			const char* newline = find(line, textEnd, '\n');
			const char* lineEnd = font->CalcWordWrapPositionA(scale, line, newline, wrapWidth);

			if (lineEnd == line && line < newline)
			{
				unsigned int character;
				lineEnd = min(line + max(ImTextCharFromUtf8(&character, line, newline), 1), newline);
			}

			const char* position = line;

			for (const Link& link : fLinks)
			{
				const char* begin = max(text + link.begin, line);
				const char* end = min(text + link.end, lineEnd);

				if (begin >= end)
				{
					continue;
				}

				if (position < begin)
				{
					ImGui::TextUnformatted(position, begin);
					ImGui::SameLine(0, 0);
				}

				bool isPressed = DrawLink(begin, end);

				if (isEnterPressed && ImGui::IsItemFocused())
				{
					isEnterPressed = false;
					isPressed = true;
				}

				if (isPressed)
				{
					pressedAddress = link.address;
				}

				position = end;

				if (position < lineEnd)
				{
					ImGui::SameLine(0, 0);
				}
			}

			if (position < lineEnd || line == lineEnd)
			{
				ImGui::TextUnformatted(position, lineEnd);
			}

			line = lineEnd;

			while (line < newline && (*line == ' ' || *line == '\t'))
			{
				line++;
			}

			if (line == newline)
			{
				line++;
			}
		}

		ImGui::PopStyleVar();
		return pressedAddress;
	}
}
