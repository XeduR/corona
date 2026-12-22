//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#pragma once

#include "shared/Rtt_ProjectSettings.h"

namespace Rtt
{
	/// Adds the settings of the "linux" table in build.settings
	class LinuxProjectSettings : public ProjectSettings
	{
	public:
		LinuxProjectSettings();

		virtual void ResetBuildSettings() override;

		/// Whether a second launch of a built app hands its arguments to the running one
		bool IsSingleInstanceEnabled() const { return fIsSingleInstanceEnabled; }

	protected:
		virtual void OnLoadedFrom(lua_State* L) override;

	private:
		bool fIsSingleInstanceEnabled;
	};
}; // namespace Rtt
