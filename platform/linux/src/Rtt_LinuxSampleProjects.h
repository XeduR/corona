//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////


#pragma once

#include "Rtt_LinuxDialog.h"
#include <map>
#include <string>
#include <vector>

namespace Rtt
{
	/// Lets the user open one of the sample projects, which are in folders by category
	struct DlgSampleProjects : public Window
	{
		DlgSampleProjects(const std::string& samplesFolder);

		void Draw() override;

		/// Whether the folder has at least one sample project
		static bool HasProjects(const std::string& samplesFolder);

	private:

		struct Project
		{
			std::string name;
			std::string folder;
			GLuint icon;
		};

		typedef std::map<std::string, std::vector<Project>> Categories;

		static Categories FindProjects(const std::string& samplesFolder);
		void LoadIcons();

		/// Draws a project as an icon with its name. Returns true when the user chooses it.
		bool DrawProject(const Project& project, float width) const;
		void OpenSelectedProject();

		Categories fCategories;

		/// Empty for all categories
		std::string fCategory;
		std::string fSelectedFolder;
	};
}
