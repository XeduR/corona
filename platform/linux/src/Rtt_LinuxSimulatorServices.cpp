//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Rtt_LinuxSimulatorServices.h"
#include "Core/Rtt_Build.h"
#include "Rtt_LinuxPlatform.h"
#include "Rtt_TargetDevice.h"
#include "Rtt_SimulatorAnalytics.h"
#include "Rtt_LinuxSimulator.h"
#include "Rtt_LinuxSimulatorView.h"
#include "Rtt_LinuxUtils.h"
#include "Core/Rtt_FileSystem.h"

using namespace std;

namespace Rtt
{
	void PushEvent(int evt);

	// Opens the project at a path and then runs a command of the File menu for it.
	static bool OpenProjectAndRun(const char* path, int command)
	{
		if (Rtt_StringIsEmpty(path))
		{
			return false;
		}

		LinuxSimulatorServices().OpenProject(path);
		PushEvent(command);
		return true;
	}

	LinuxSimulatorServices::LinuxSimulatorServices()
	{
	}

	LinuxSimulatorServices::~LinuxSimulatorServices()
	{
	}

	bool LinuxSimulatorServices::NewProject() const
	{
		PushEvent(sdl::OnNewProject);
		return true;
	}

	bool LinuxSimulatorServices::OpenProject(const char* name) const
	{
		SDL_Event e = {};
		e.type = sdl::OnOpenProject;
		e.user.data1 = name ? strdup(name) : NULL;
		SDL_PushEvent(&e);
		return true;
	}

	bool LinuxSimulatorServices::BuildProject(const char* platformName) const
	{
		Rtt_TRACE_SIM(("WARNING: BuildProject not available on Linux\n"));
		return false;
	}

	void LinuxSimulatorServices::ShowSampleCode() const
	{
		PushEvent(sdl::OnOpenSampleProjects);
	}

	// stub to match Mac implementation
	void LinuxSimulatorServices::SelectOpenFilename(const char* currDirectory, const char* extn, LuaResource* resource) const
	{
		Rtt_TRACE_SIM(("WARNING: SelectOpenFilename not available on Linux\n"));
	}

	// stub to match Mac implementation
	void LinuxSimulatorServices::SelectSaveFilename(const char* newFilename, const char* currDirectory, const char* extn, LuaResource* resource) const
	{
		Rtt_TRACE_SIM(("WARNING: SelectSaveFilename not available on Linux\n"));
	}

	const char* LinuxSimulatorServices::GetCurrProjectPath() const
	{
		return app->GetAppPath().c_str();
	}

	// stub to match Mac implementation
	void LinuxSimulatorServices::RunExtension(const char* extName) const
	{
		Rtt_TRACE_SIM(("WARNING: RunExtension not available on Linux\n"));
	}

	// Set the current project resource path
	void LinuxSimulatorServices::SetProjectResourceDirectory(const char* projectResourceDirectory)
	{
		LinuxPlatform* platform = app->GetPlatform();
		platform->SetProjectResourceDirectory(projectResourceDirectory);
	}

	// stub to match Mac implementation
	void LinuxSimulatorServices::SetWindowCloseListener(LuaResource* resource) const
	{
		Rtt_TRACE_SIM(("WARNING: SetWindowCloseListener not available on Linux\n"));
	}

	// stub to match Mac implementation
	void LinuxSimulatorServices::CloseWindow() const
	{
		Rtt_TRACE_SIM(("WARNING: CloseWindow not available on Linux\n"));
	}

	const char* LinuxSimulatorServices::GetPreference(const char* prefName) const
	{
		Config& config = app->GetConfig();
		return !Rtt_StringIsEmpty(prefName) && config.HasItem(prefName) ? config[prefName].c_str() : NULL;
	}

	void LinuxSimulatorServices::SetPreference(const char* prefName, const char* prefValue) const
	{
		if (!Rtt_StringIsEmpty(prefName))
		{
			app->GetConfig()[prefName] = prefValue ? prefValue : "";
			app->GetConfig().Save();
		}
	}

	// Get the value of the document edited flag
	bool LinuxSimulatorServices::GetDocumentEdited() const
	{
		Rtt_TRACE_SIM(("WARNING: GetDocumentEdited not available on Linux\n"));
		return false;
	}

	// Set the value of the document edited flag
	void LinuxSimulatorServices::SetDocumentEdited(bool value) const
	{
		Rtt_TRACE_SIM(("WARNING: SetDocumentEdited not available on Linux\n"));
	}

	// stub to match Mac implementation
	void LinuxSimulatorServices::SetWindowResizeListener(LuaResource* resource) const
	{
		Rtt_TRACE_SIM(("WARNING: SetWindowResizeListener not available on Linux\n"));
	}

	void LinuxSimulatorServices::SetCursorRect(const char* cursorName, int x, int y, int width, int height) const
	{
		const SDL_Rect region = { x, y, Max(width, 0), Max(height, 0) };
		app->SetCursorRegion(cursorName ? cursorName : "", region);
	}

	// Gets a list of recent projects
	void LinuxSimulatorServices::GetRecentDocs(LightPtrArray<RecentProjectInfo>* list) const
	{
		LinuxSimulatorView::GetRecentDocs(list);
	}

	const char* LinuxSimulatorServices::GetSubscription(S32* expirationTimestamp) const
	{
		return NULL;
	}

	// stub to match Mac implementation
	void LinuxSimulatorServices::SetWindowTitle(const char* windowTitle) const
	{
		Rtt_TRACE_SIM(("WARNING: SetWindowTitle not available on Linux\n"));
	}

	// stub to match Mac implementation
	void LinuxSimulatorServices::OpenTextEditor(const char* filename) const
	{
		Rtt_TRACE_SIM(("WARNING: OpenTextEditor not available on Linux\n"));
	}

	// stub to match Mac implementation
	void LinuxSimulatorServices::OpenColorPanel(double r, double g, double b, double a, LuaResource* callback) const
	{
		Rtt_TRACE_SIM(("WARNING: OpenColorPanel not available on Linux\n"));
	}

	// stub to match Mac implementation
	void LinuxSimulatorServices::SetBuildMessage(const char* message) const
	{
		Rtt_TRACE_SIM(("WARNING: SetBuildMessage not available on Linux\n"));
	}

	void LinuxSimulatorServices::SendAnalytics(const char* eventName, const char* keyName, const char* value) const
	{
	}

	bool LinuxSimulatorServices::RelaunchProject() const
	{
		PushEvent(sdl::OnRelaunchLastProject);
		return true;
	}

	bool LinuxSimulatorServices::EditProject(const char* name) const
	{
		return OpenProjectAndRun(name, sdl::OnOpenInEditor);
	}

	bool LinuxSimulatorServices::ShowProjectFiles(const char* name) const
	{
		return OpenProjectAndRun(name, sdl::OnShowProjectFiles);
	}

	bool LinuxSimulatorServices::ShowProjectSandbox(const char* name) const
	{
		return OpenProjectAndRun(name, sdl::OnShowProjectSandbox);
	}
}; // namespace Rtt
