//////////////////////////////////////////////////////////////////////////////
//
// This file is part of the Corona game engine.
// For overview and more information on licensing please refer to README.md
// Home page: https://github.com/coronalabs/corona
// Contact: support@coronalabs.com
//
//////////////////////////////////////////////////////////////////////////////

#include "Rtt_LinuxDialogBuild.h"
#include "Rtt_LinuxUtils.h"
#include "Rtt_LinuxApp.h"
#include "Rtt_Version.h"
#include "Rtt_FileSystem.h"
#include "Rtt_LuaContext.h"
#include "Rtt_LinuxConsolePlatform.h"
#include "Rtt_LinuxSimulator.h"
#include "Rtt_LinuxSimulatorView.h"
#include "Rtt_LinuxAndroidDevice.h"
#include "Rtt_LinuxAppPackager.h"
#include "Rtt_AndroidAppPackager.h"
#include "Rtt_AndroidSupportTools.h"
#include "Rtt_WebAppPackager.h"
#include "Rtt_TargetAndroidAppStore.h"
#include "Rtt_JavaHost.h"
#include "ListKeyStore.h"
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#if defined(Rtt_SIMULATOR)
#include "Rtt_Win32AppPackager.h"
#include "Rtt_Win32AppPackagerParams.h"
#endif

using namespace std;

namespace Rtt
{

	static const float kLeftPadding = 20;
	static const float kInputWidth = 400;

	// the values that a new project starts with
	static const char kLastBuildFolder[] = "lastBuildFolder";
	static const char kLastCompanyName[] = "lastCompanyName";

	// a successful build can leave a warning
	static string GetResultMessage(int errorCode, AppPackagerParams& params, const char* defaultError)
	{
		const char* message = params.GetBuildMessage();

		if (Rtt_StringIsEmpty(message))
		{
			return errorCode == PlatformAppPackager::kNoError ? "" : defaultError;
		}

		return message;
	}

	// the config file has one "name=value" per line
	static string EscapeConfigName(const string& name)
	{
		string result;
		for (char character : name)
		{
			switch (character)
			{
			case '%':
				result.append("%25");
				break;
			case '=':
				result.append("%3D");
				break;
			case '\n':
				result.append("%0A");
				break;
			default:
				result.push_back(character);
				break;
			}
		}
		return result;
	}

	// up to four numbers with a period between them
	static bool IsValidVersion(const string& version)
	{
		if (version.find_first_not_of("0123456789.") != string::npos || version.find("..") != string::npos)
		{
			return false;
		}
		return version.front() != '.' && version.back() != '.' && count(version.begin(), version.end(), '.') <= 3;
	}

	// for popups, whose own size follows the text
	static void TextWrappedToWindow(const LinuxDialogText& text, bool& isEnterPressed)
	{
		const ImVec2& viewport_size = ImGui::GetMainViewport()->Size;
		const float wrap_width = viewport_size.x * 0.9f;
		const float max_height = viewport_size.y * 0.5f;
		const ImVec2 text_size = ImGui::CalcTextSize(text.GetText().c_str(), NULL, false, wrap_width);

		// a long text scrolls, so that the buttons below it stay in the window
		const bool is_scrolling = text_size.y > max_height;
		if (is_scrolling)
		{
			ImGui::BeginChild("##text", ImVec2(text_size.x + ImGui::GetStyle().ScrollbarSize, max_height));
		}

		const string address = text.Draw(wrap_width, isEnterPressed);

		if (is_scrolling)
		{
			ImGui::EndChild();
		}

		if (!address.empty())
		{
			solarSimulator->OpenOnDesktop(address);
		}
	}

	// ImGui presses a focused button only with the space bar.
	static bool DrawButton(const char* label, float width, bool& isEnterPressed)
	{
		bool isPressed = ImGui::Button(label, ImVec2(width, 0));
		if (isEnterPressed && ImGui::IsItemFocused())
		{
			isEnterPressed = false;
			isPressed = true;
		}
		return isPressed;
	}

	static bool IsEnterPressed()
	{
		return ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false);
	}

	static void MoveToCenterOfLine(float width)
	{
		ImGui::SetCursorPosX((ImGui::GetWindowSize().x - width) * 0.5f);
	}

	static float GetButtonsWidth(int count, float width)
	{
		return width * count + ImGui::GetStyle().ItemSpacing.x * (count - 1);
	}

	// Tells whether a folder is still the one that was there before, and not a new one with the same name.
	class FolderIdentity
	{
	public:
		FolderIdentity(const string& path)
			: fPath(path)
			, fDescriptor(open(path.c_str(), O_PATH | O_CLOEXEC))
		{
			// the open descriptor keeps the number of a deleted folder from being used again
			fExists = fDescriptor >= 0 && fstat(fDescriptor, &fStatus) == 0;
		}

		~FolderIdentity()
		{
			if (fDescriptor >= 0)
			{
				close(fDescriptor);
			}
		}

		FolderIdentity(const FolderIdentity&) = delete;
		FolderIdentity& operator=(const FolderIdentity&) = delete;

		bool IsUnchanged() const
		{
			struct stat status;
			const bool exists = stat(fPath.c_str(), &status) == 0;
			return exists == fExists && (!exists || (status.st_dev == fStatus.st_dev && status.st_ino == fStatus.st_ino));
		}

	private:
		string fPath;
		int fDescriptor;
		bool fExists;
		struct stat fStatus;
	};

	static void DeleteFolder(const string& path)
	{
		error_code errorCode;
		filesystem::remove_all(path, errorCode);
		if (errorCode)
		{
			Rtt_LogException("WARNING: Failed to delete '%s': %s\n", path.c_str(), errorCode.message().c_str());
		}
	}

	//
	// DlgBuild
	//

	DlgBuild::DlgBuild(const std::string& title, int w, int h, const char* outputExtension)
		: Window(title, w, h)
		, fFields{
			{ "Application Name:", "applicationName", 128, 0 },
			{ "EXE File Name:", "exeFileName", 32, 0 },
			{ "Version:", "version", 16, 0 },
			{ "Version Code:", "versionCode", 9, ImGuiInputTextFlags_CharsDecimal },
			{ "Version Name:", "versionName", 16, 0 },
			{ "Package:", "package", 128, 0 },
			{ "Copyright:", "copyright", 128, 0 },
			{ "Company Name:", "companyName", 128, 0 },
			{ "Description:", "description", 128, 0 },
			{ "Project Path:", NULL, 0, ImGuiInputTextFlags_ReadOnly },
			{ "Keystore:", "keystore", 1024, 0 },
			{ "Save to Folder:", "saveToFolder", 1024, 0 } }
		, fAsksToReplace(false)
		, fHelpAddress(NULL)
		, fOutputExtension(outputExtension)
		, fHasSuspendedApp(solarSimulator->PauseForBuild())
		, fFolderBrowser(ImGuiFileBrowserFlags_SelectDirectory | ImGuiFileBrowserFlags_CreateNewDir | ImGuiFileBrowserFlags_CloseOnEsc)
		, fFieldToFocus(kNoField)
		, fEditedField(kNoField)
		, fIsBuilding(false)
		, fIsStopping(false)
		, fIsResultShown(false)
		, fProgressText("")
		, fResult{}
	{
		fFolderBrowser.SetTitle("Browse For Folder");
		fFolderBrowser.SetWindowSize(w, h);
	}

	DlgBuild::~DlgBuild()
	{
		if (fHasSuspendedApp)
		{
			solarSimulator->ResumeAfterBuild();
		}
	}

	string DlgBuild::GetConfigKey(const char* configName) const
	{
		return "build:" + EscapeConfigName(GetText(kProjectPath)) + ":" + configName;
	}

	void DlgBuild::LoadSettings()
	{
		fFields[kProjectPath].text = app->GetAppPath();

		Config& cfg = app->GetConfig();
		for (FieldId id : fShownFields)
		{
			TextField& field = fFields[id];
			if (field.configName && cfg.HasItem(GetConfigKey(field.configName)))
			{
				field.text = cfg[GetConfigKey(field.configName)].to_string();
			}
		}

		for (CheckBox& checkBox : fCheckBoxes)
		{
			if (cfg.HasItem(GetConfigKey(checkBox.configName)))
			{
				checkBox.isChecked = cfg[GetConfigKey(checkBox.configName)].to_string() == "1";
			}
		}

		// defaults
		if (GetText(kApplicationName).empty())
		{
			fFields[kApplicationName].text = app->GetAppName();
		}

		if (GetText(kVersion).empty())
		{
			fFields[kVersion].text = "1.0.0";
		}

		if (GetText(kSaveToFolder).empty())
		{
			fFields[kSaveToFolder].text = cfg.HasItem(kLastBuildFolder) ? cfg[kLastBuildFolder].to_string() : app->GetSaveFolder();
		}
	}

	void DlgBuild::SaveSettings()
	{
		Config& cfg = app->GetConfig();
		for (FieldId id : fShownFields)
		{
			const TextField& field = fFields[id];
			if (field.configName)
			{
				cfg[GetConfigKey(field.configName)] = field.text;
			}

			if (id == kCompanyName)
			{
				cfg[kLastCompanyName] = field.text;
			}
		}

		for (const CheckBox& checkBox : fCheckBoxes)
		{
			cfg[GetConfigKey(checkBox.configName)] = checkBox.isChecked ? "1" : "0";
		}

		cfg[kLastBuildFolder] = GetText(kSaveToFolder);
		cfg.Save();
	}

	int DlgBuild::OnFieldEdited(ImGuiInputTextCallbackData* data)
	{
		TextField* field = (TextField*)data->UserData;
		if (data->EventFlag == ImGuiInputTextFlags_CallbackResize)
		{
			field->text.resize(data->BufTextLen);
			data->Buf = &field->text[0];
		}
		else if (data->EventFlag == ImGuiInputTextFlags_CallbackEdit)
		{
			int length = 0;
			for (int i = 0; i < data->BufTextLen; i++)
			{
				const bool isStartOfCharacter = (data->Buf[i] & 0xC0) != 0x80;
				if (isStartOfCharacter && ++length > field->maxLength)
				{
					data->DeleteChars(i, data->BufTextLen - i);
					break;
				}
			}
		}
		return 0;
	}

	void DlgBuild::DrawField(FieldId id, float labelWidth, bool& isEnterPressed)
	{
		TextField& field = fFields[id];
		const float inputX = kLeftPadding + labelWidth + 10;

		ImGui::SetCursorPosX(kLeftPadding);
		ImGui::AlignTextToFramePadding();
		ImGui::TextUnformatted(field.label);
		ImGui::SameLine(inputX);

		const char* browse = "Browse...";
		const bool hasBrowseButton = id == kSaveToFolder || id == kKeystore;
		const ImGuiStyle& style = ImGui::GetStyle();
		const float browseWidth = ImGui::CalcTextSize(browse).x + style.FramePadding.x * 2;
		ImGui::SetNextItemWidth(hasBrowseButton ? kInputWidth - browseWidth - style.ItemSpacing.x : kInputWidth);

		if (fFieldToFocus == id && !HasMessage())
		{
			ImGui::SetKeyboardFocusHere();
			fFieldToFocus = kNoField;
		}

		ImGui::PushID(id);
		const int flags = field.flags | ImGuiInputTextFlags_CallbackResize | ImGuiInputTextFlags_CallbackEdit;
		ImGui::InputText("##input", &field.text[0], field.text.capacity() + 1, flags, OnFieldEdited, &field);

		if (ImGui::IsItemActive())
		{
			fEditedField = id;
		}

		if (hasBrowseButton)
		{
			ImGui::SameLine();
			if (DrawButton(browse, 0, isEnterPressed))
			{
				Browse(id);
			}
		}
		ImGui::PopID();

		DrawControlsBelow(id, inputX, kInputWidth);
	}

	void DlgBuild::Browse(FieldId id)
	{
		fFolderBrowser.SetPwd(GetText(id));
		fFolderBrowser.Open();
	}

	void DlgBuild::ShowMessage(const Message& message, FieldId fieldToFocus)
	{
		fMessage = message;
		fFieldToFocus = fieldToFocus;
	}

	void DlgBuild::ShowWarning(const string& message, FieldId fieldToFocus)
	{
		Message warning;
		warning.text = message;
		ShowMessage(warning, fieldToFocus);
	}

	void DlgBuild::DrawMessage()
	{
		const char* title = fMessage.title.c_str();
		ImGui::OpenPopup(title);
		MoveToCenter();
		if (ImGui::BeginPopupModal(title, NULL, ImGuiWindowFlags_AlwaysAutoResize))
		{
			// the key press that opened the popup must not close it
			const bool canUseKeys = ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows) && !ImGui::IsWindowAppearing();
			bool isEnterPressed = canUseKeys && IsEnterPressed();
			bool isCancelled = canUseKeys && ImGui::IsKeyPressed(ImGuiKey_Escape, false);

			ImGui::Dummy(ImVec2(100, 10));
			TextWrappedToWindow(fMessage.text, isEnterPressed);
			ImGui::Dummy(ImVec2(100, 30));

			const bool isQuestion = !fMessage.refuseLabel.empty();
			MoveToCenterOfLine(GetButtonsWidth(1 + isQuestion + (fMessage.helpAddress != NULL), BUTTON_WIDTH));
			bool isAccepted = DrawButton(fMessage.acceptLabel.c_str(), BUTTON_WIDTH, isEnterPressed);
			ImGui::SetItemDefaultFocus();

			if (isQuestion)
			{
				ImGui::SameLine();
				isCancelled |= DrawButton(fMessage.refuseLabel.c_str(), BUTTON_WIDTH, isEnterPressed);
			}

			if (fMessage.helpAddress != NULL)
			{
				ImGui::SameLine();
				if (DrawButton("Help", BUTTON_WIDTH, isEnterPressed))
				{
					solarSimulator->OpenOnDesktop(fMessage.helpAddress);
				}
			}
			isAccepted |= isEnterPressed;

			function<void()> reaction;
			if (isAccepted || isCancelled)
			{
				reaction = isCancelled ? fMessage.onRefused : fMessage.onAccepted;
				fMessage = Message();
				ImGui::CloseCurrentPopup();
			}
			ImGui::EndPopup();

			// it can show the next message
			if (reaction)
			{
				reaction();
			}
		}
	}

	void DlgBuild::DrawProgress()
	{
		const char* title = "Build Progress";
		ImGui::OpenPopup(title);
		MoveToCenter();
		if (ImGui::BeginPopupModal(title, NULL, ImGuiWindowFlags_AlwaysAutoResize))
		{
			ImGui::Dummy(ImVec2(100, 5));
			ImGui::AlignTextToFramePadding();
			ImGui::TextUnformatted(fProgressText);
			ImGui::SameLine(150);

			// no packager tells how far it is
			const ImVec2 size(200, ImGui::GetFrameHeight());
			const ImVec2 position = ImGui::GetCursorScreenPos();
			const float blockWidth = size.x * 0.25f;
			const float blockX = fmodf((float)ImGui::GetTime() * 120, size.x + blockWidth) - blockWidth;
			ImDrawList* drawList = ImGui::GetWindowDrawList();
			const ImVec2 end(position.x + size.x, position.y + size.y);
			drawList->AddRectFilled(position, end, ImGui::GetColorU32(ImGuiCol_FrameBg));
			drawList->PushClipRect(position, end, true);
			drawList->AddRectFilled(ImVec2(position.x + blockX, position.y), ImVec2(position.x + blockX + blockWidth, end.y), ImGui::GetColorU32(ImGuiCol_PlotHistogram));
			drawList->PopClipRect();
			ImGui::Dummy(size);

			ImGui::SameLine();
			ImGui::BeginDisabled(fIsStopping);
			if (ImGui::Button("Stop", ImVec2(BUTTON_WIDTH, 0)))
			{
				fIsStopping = true;
				fProgressText = fIsResultShown ? "Stopping..." : "Stopping build...";
				fBuildThread.RequestStop();
			}
			ImGui::EndDisabled();
			ImGui::Dummy(ImVec2(100, 5));

			if (!fIsBuilding)
			{
				ImGui::CloseCurrentPopup();
			}
			ImGui::EndPopup();
		}
	}

	vector<DlgBuild::ResultAction> DlgBuild::GetResultActions()
	{
		const string folder = GetText(kSaveToFolder);
		return { { "View in File Manager", [folder]() { solarSimulator->OpenOnDesktop(folder); } } };
	}

	void DlgBuild::DrawResult()
	{
		// a popup with another text is a new one to ImGui, so its keyboard focus starts at the default button again
		const string title = "Solar2D Simulator##" + fResultText.GetText();
		ImGui::OpenPopup(title.c_str());
		MoveToCenter();
		if (ImGui::BeginPopupModal(title.c_str(), NULL, ImGuiWindowFlags_AlwaysAutoResize))
		{
			const bool canUseKeys = ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows) && !ImGui::IsWindowAppearing();
			bool isEnterPressed = canUseKeys && IsEnterPressed();
			bool isDone = canUseKeys && ImGui::IsKeyPressed(ImGuiKey_Escape, false);

			ImGui::Dummy(ImVec2(100, 10));
			TextWrappedToWindow(fResultText, isEnterPressed);
			ImGui::Dummy(ImVec2(100, 30));

			const vector<ResultAction> actions = GetResultActions();
			const float buttonWidth = 160;
			MoveToCenterOfLine(GetButtonsWidth((int)actions.size() + 1, buttonWidth));
			for (const ResultAction& action : actions)
			{
				if (DrawButton(action.label, buttonWidth, isEnterPressed))
				{
					action.run();
					isDone |= !action.keepsDialogOpen;
				}
				ImGui::SameLine();
			}

			isDone |= DrawButton("Done", buttonWidth, isEnterPressed);
			ImGui::SetItemDefaultFocus();
			ImGui::EndPopup();

			// a click can have started a copy
			if ((isDone || isEnterPressed) && !fIsBuilding)
			{
				PushEvent(sdl::onCloseDialog);
			}
		}
	}

	void DlgBuild::Draw()
	{
		if (fIsBuilding && !fBuildThread.IsRunning())
		{
			fIsResultShown ? OnCopyEnded() : OnBuildEnded();
		}

		begin();

		if (ImGui::Begin("##DlgBuild", NULL, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize))
		{
			// the key press that closes a file browser must not reach the dialog
			bool canUseKeys = !fFolderBrowser.IsOpened() && ImGui::IsWindowFocused();
			fFolderBrowser.Display();
			if (fFolderBrowser.HasSelected())
			{
				fFields[kSaveToFolder].text = fFolderBrowser.GetSelected().string();
				fFolderBrowser.ClearSelected();
			}

			const bool hasPopup = DrawPopup();
			canUseKeys = canUseKeys && !hasPopup;
			bool isEnterPressed = canUseKeys && IsEnterPressed();

			ImGui::Dummy(ImVec2(10, 10));
			float labelWidth = 0;
			for (const TextField& field : fFields)
			{
				labelWidth = max(labelWidth, ImGui::CalcTextSize(field.label).x);
			}

			fEditedField = kNoField;
			for (FieldId id : fShownFields)
			{
				DrawField(id, labelWidth, isEnterPressed);
			}

			for (CheckBox& checkBox : fCheckBoxes)
			{
				ImGui::SetCursorPosX(kLeftPadding + labelWidth + 10);
				if (ImGui::Checkbox(checkBox.label, &checkBox.isChecked))
				{
					OnCheckBoxClicked(checkBox);
				}
			}

			// ok + cancel
			ImGui::Dummy(ImVec2(100, 10));
			MoveToCenterOfLine(GetButtonsWidth(2, BUTTON_WIDTH));
			bool isBuildPressed = DrawButton("Build", BUTTON_WIDTH, isEnterPressed);
			ImGui::SetItemDefaultFocus();

			ImGui::SameLine();
			if (DrawButton("Cancel", BUTTON_WIDTH, isEnterPressed) || (canUseKeys && ImGui::IsKeyPressed(ImGuiKey_Escape, false)))
			{
				PushEvent(sdl::onCloseDialog);
			}
			else if (isBuildPressed || isEnterPressed)
			{
				StartBuild(false);
			}
			else if (!hasPopup && !fFolderBrowser.IsOpened() && !HasMessage() && !fIsBuilding && !fIsResultShown)
			{
				// a click that leaves a field may be on its way to a button
				if (!ImGui::IsMouseDown(ImGuiMouseButton_Left) && !ImGui::IsMouseReleased(ImGuiMouseButton_Left))
				{
					OnIdle();
				}
			}

			bool isHelpPressed = canUseKeys && ImGui::IsKeyPressed(ImGuiKey_F1, false);
			if (fHelpAddress != NULL)
			{
				ImGui::SameLine(ImGui::GetWindowSize().x - kLeftPadding - BUTTON_WIDTH);
				isHelpPressed |= ImGui::Button("Help", ImVec2(BUTTON_WIDTH, 0));
			}

			if (isHelpPressed && fHelpAddress != NULL)
			{
				solarSimulator->OpenOnDesktop(fHelpAddress);
			}
			else if (isHelpPressed)
			{
				PushEvent(sdl::OnOpenDocumentation);
			}
			ImGui::Dummy(ImVec2(100, 5));

			if (HasMessage())
			{
				DrawMessage();
			}
			else if (fIsBuilding)
			{
				DrawProgress();
			}
			else if (fIsResultShown)
			{
				DrawResult();
			}
		}
		ImGui::End();

		end();
	}

	bool DlgBuild::Validate()
	{
		for (TextField& field : fFields)
		{
			if (field.configName)
			{
				trim(field.text);
			}
		}

		if (GetText(kApplicationName).empty())
		{
			ShowWarning("You must provide an application name.", kApplicationName);
			return false;
		}

		string& saveToFolder = fFields[kSaveToFolder].text;
		if (saveToFolder.empty())
		{
			ShowWarning("You must provide a destination path to where the built application will be saved to.", kSaveToFolder);
			return false;
		}

		error_code errorCode;
		const filesystem::path absolutePath = filesystem::absolute(saveToFolder, errorCode);
		if (!errorCode)
		{
			saveToFolder = absolutePath.lexically_normal().string();
		}

		if (saveToFolder.size() > 1)
		{
			rtrim(saveToFolder, "/");
		}

		const string& projectPath = GetText(kProjectPath);
		if (saveToFolder == projectPath || filesystem::equivalent(saveToFolder, projectPath, errorCode))
		{
			ShowWarning("You must provide a destination path which is different from the project path.", kSaveToFolder);
			return false;
		}

		const string outputError = GetOutputError();
		if (!outputError.empty())
		{
			ShowWarning(outputError, kSaveToFolder);
			return false;
		}

		filesystem::create_directories(saveToFolder, errorCode);
		if (!filesystem::is_directory(saveToFolder, errorCode))
		{
			ShowWarning("The \"Save to Folder\" directory could not be created. This can happen for the following reasons:\n"
				"1) The provided path contains invalid characters.\n"
				"2) You do not have permission to create a folder at that location.\n\n" + saveToFolder, kSaveToFolder);
			return false;
		}

		LinuxPlatformServices services(app->GetPlatform());
		LinuxAppPackager packager(services);
		if (!packager.ReadBuildSettings(projectPath.c_str()))
		{
			ShowWarning("There is an error in your \"build.settings\" file. Please see the console output for more details.", kNoField);
			return false;
		}

		return true;
	}

	void DlgBuild::LoadVersionCode()
	{
		string& text = fFields[kVersionCode].text;

		if (!text.empty())
		{
			return;
		}

		int versionCode = 1;
		lua_State* L = Lua::New(true);
		const string buildSettingsPath = GetText(kProjectPath) + "/build.settings";

		if (0 == luaL_loadfile(L, buildSettingsPath.c_str()) && 0 == lua_pcall(L, 0, 0, 0))
		{
			lua_getglobal(L, "settings");
			if (lua_istable(L, -1))
			{
				lua_getfield(L, -1, "android");
				if (lua_istable(L, -1))
				{
					lua_getfield(L, -1, "versionCode");
					if (lua_isstring(L, -1))
					{
						versionCode = atoi(lua_tostring(L, -1));
					}
				}
			}
		}

		Lua::Delete(L);
		text = to_string(max(versionCode, 1));
	}

	bool DlgBuild::ValidateVersionCode(const char* invalidCodeWarning)
	{
		const string& versionCode = GetText(kVersionCode);

		if (versionCode.empty())
		{
			ShowWarning("You must provide a version code for your application.", kVersionCode);
			return false;
		}

		if (versionCode.find_first_not_of("0123456789") != string::npos || atoi(versionCode.c_str()) < 1)
		{
			ShowWarning(invalidCodeWarning, kVersionCode);
			return false;
		}

		return true;
	}

	string DlgBuild::GetAppFileName() const
	{
		String fileName;
		PlatformAppPackager::EscapeFileName(GetText(kApplicationName).c_str(), fileName);
		return fileName.GetString();
	}

	string DlgBuild::GetDestinationPath() const
	{
		return GetText(kSaveToFolder) + "/" + GetAppFileName() + fOutputExtension;
	}

	void DlgBuild::StartBuild(bool replacesOldBuild)
	{
		if (!Validate())
		{
			return;
		}

		const string destinationPath = GetDestinationPath();
		error_code errorCode;
		if (fAsksToReplace && !replacesOldBuild && filesystem::exists(destinationPath, errorCode))
		{
			Message question;
			question.text = "This folder already exists:\n   " + destinationPath + "\n\nThe build deletes it with everything in it. Do you want to replace it?";
			question.acceptLabel = "Replace";
			question.refuseLabel = "Cancel";
			question.onAccepted = [this]() { StartBuild(true); };
			ShowMessage(question);
			return;
		}

		SaveSettings();

		fIsBuilding = true;
		fIsStopping = false;
		fIsResultShown = false;
		fProgressText = "Packaging app...";
		fResult = BuildResult();

		const BuildFunction build = GetBuildFunction();
		const string installPath = GetStartupPath(NULL);
		fBuildThread.Start([this, build, installPath, destinationPath]() { RunBuild(build, installPath, destinationPath, fResult); });
	}

	void DlgBuild::RunBuild(const BuildFunction& build, const string& installPath, const string& destinationPath, BuildResult& result)
	{
		const time_t startTime = time(NULL);

		// the same platform as in Solar2DBuilder, because the project's own one belongs to the main loop
		const string resourcePath = installPath + "/Resources";
		LinuxConsolePlatform platform(resourcePath.c_str(), "/Documents", "/tmp", "/CachedFiles", "/.system", "", installPath.c_str());
		LinuxPlatformServices services(&platform);

		char temporaryFolder[] = "/tmp/Solar2D-XXXXXX";
		if (!mkdtemp(temporaryFolder))
		{
			result.errorCode = PlatformAppPackager::kLocalPackagingError;
			result.message = string("Failed to create a temporary directory. ") + strerror(errno);
			return;
		}

		const FolderIdentity oldOutput(destinationPath);
		{
			LinuxConsole::ChildOutput childOutput;
			result.errorCode = build(services, temporaryFolder, result.message);
		}

		// The Android packager leaves its files there when it is told to.
		String keepsFiles;
		services.GetPreference("retainBuildTmpDir", &keepsFiles);
		error_code errorCode;
		if (Rtt_StringCompare(keepsFiles.GetString(), "1") == 0 && !LinuxBuildThread::IsStopRequested() && !filesystem::is_empty(temporaryFolder, errorCode))
		{
			Rtt_Log("Build files are kept in %s\n", temporaryFolder);
		}
		else
		{
			DeleteFolder(temporaryFolder);
		}

		if (LinuxBuildThread::IsStopRequested())
		{
			result.isStopped = true;
			if (!oldOutput.IsUnchanged())
			{
				DeleteFolder(destinationPath);
			}
			Rtt_Log("Build stopped at user's request\n");
		}
		else if (result.errorCode == 0)
		{
			const long elapsedTime = (long)(time(NULL) - startTime);
			Rtt_Log("Build succeeded in %ld second%s\n", elapsedTime, elapsedTime == 1 ? "" : "s");
		}
		else
		{
			Rtt_LogException("Build failed: %s\n", result.message.c_str());
		}
	}

	void DlgBuild::OnBuildEnded()
	{
		fIsBuilding = false;

		if (fResult.isStopped)
		{
			ShowWarning("Build stopped at user's request", kNoField);
		}
		else if (fResult.errorCode != 0)
		{
			Message warning;
			warning.text = LinuxDialogText::FromBuildMessage("[Build Error #" + to_string(fResult.errorCode) + "]\n" + fResult.message
				+ "\n\nMore information may be available in the Simulator console");
			ShowMessage(warning);
		}
		else
		{
			fIsResultShown = true;
			string text = "Your application was built successfully.";

			if (!fResult.message.empty())
			{
				text.append("\n\n").append(fResult.message);
			}
			fResultText = text;

			OnBuildSucceeded();
		}
	}

	void DlgBuild::StartCopy(const char* progressText, const function<bool(string& message)>& copy)
	{
		fIsBuilding = true;
		fIsStopping = false;
		fProgressText = progressText;
		fResult = BuildResult();

		fBuildThread.Start([this, copy]()
		{
			fResult.errorCode = copy(fResult.message) ? 0 : PlatformAppPackager::kLocalPackagingError;
			fResult.isStopped = LinuxBuildThread::IsStopRequested();
		});
	}

	void DlgBuild::OnCopyEnded()
	{
		fIsBuilding = false;

		if (fResult.isStopped)
		{
			return;
		}

		if (fResult.errorCode != 0)
		{
			Rtt_LogException("ERROR: %s\n", fResult.message.c_str());
			ShowWarning(fResult.message, kNoField);
			return;
		}

		Rtt_Log("%s\n", fResult.message.c_str());
		fResultText = fResult.message;
	}

	//
	// DlgAndroidBuild
	//

	static string GetDebugKeystorePath()
	{
		return string(GetStartupPath(NULL)) + "/Resources/debug.keystore";
	}

	// The debug keystore of a Simulator that was moved or updated since
	static bool IsLostDebugKeystore(const string& keystore)
	{
		error_code errorCode;
		return filesystem::path(keystore).filename() == "debug.keystore" && !filesystem::exists(keystore, errorCode);
	}

	static const char kChooseAlias[] = "(Choose from the following)";
	static const char kKeystoreNotFound[] = "The keystore file was not found. Please verify that the path and file name are correct.\n\n";
	static const char kLastKeystore[] = "keystore";
	static const char kLastAppStore[] = "targetAppStore";
	static const char kAcceptedSdkLicense[] = "acceptedAndroidSdkLicense";

	DlgAndroidBuild::DlgAndroidBuild(const std::string& title, int w, int h)
		: DlgBuild(title, w, h, ".Android")
		, fKeystoreBrowser(ImGuiFileBrowserFlags_CloseOnEsc)
		, fIsKeystoreBrowserShown(false)
		, fKeyAliasIndex(-1)
		, fAppStoreIndex(0)
		, fIsAliasPasswordValid(false)
		, fAskedPassword(kNoPassword)
		, fPasswordInput{}
		, fSavesPassword(false)
		, fFocusesPassword(false)
		, fHasBuiltApp(false)
		, fHasLiveBuild(false)
	{
		fShownFields = { kApplicationName, kVersionCode, kVersionName, kPackage, kProjectPath, kKeystore, kSaveToFolder };
		fCheckBoxes = { { "Create Live Build", "createLiveBuild", false } };
		fHelpAddress = "https://docs.coronalabs.com/daily/guide/distribution/androidBuild";
		LoadSettings();

		if (!GetLiveServerProblem().empty())
		{
			fCheckBoxes[0].isChecked = false;
		}

		// defaults
		LoadVersionCode();

		if (GetText(kVersionName).empty())
		{
			fFields[kVersionName].text = "1.0.0";
		}

		if (GetText(kPackage).empty())
		{
			string package("com.solar2d.app.");
			package.append(app->GetAppName());
			for (char& character : package)
			{
				if (!isascii(character) || (!isalnum(character) && character != '.'))
				{
					character = '_';
				}
			}
			fFields[kPackage].text = trim(package, "._");
		}

		Config& cfg = app->GetConfig();
		if (GetText(kKeystore).empty() && cfg.HasItem(kLastKeystore))
		{
			fFields[kKeystore].text = cfg[kLastKeystore].to_string();
		}

		if (GetText(kKeystore).empty() || IsLostDebugKeystore(GetText(kKeystore)))
		{
			fFields[kKeystore].text = GetDebugKeystorePath();
		}

		const string lastAppStore = cfg.HasItem(kLastAppStore) ? cfg[kLastAppStore].to_string() : TargetAndroidAppStore::kGoogle.GetStringId();
		for (int i = 0; i < TargetAndroidAppStore::GetCount(); i++)
		{
			if (lastAppStore == TargetAndroidAppStore::GetByIndex(i)->GetStringId())
			{
				fAppStoreIndex = i;
			}
		}

		fKeystoreBrowser.SetTitle("Select Keystore");
		fKeystoreBrowser.SetWindowSize(w, h);
		fKeystoreBrowser.SetTypeFilters({ ".keystore", ".jks", ".*" });

		OpenKeystore();
	}

	DlgAndroidBuild::~DlgAndroidBuild()
	{
		if (!fHasBuiltApp)
		{
			solarSimulator->GetBuildPasswords().clear();
		}

		// the window of the server would cover the result of the build
		if (fHasLiveBuild)
		{
			SDL_Event event = {};
			event.type = sdl::OnOpenLiveServer;
			event.user.data1 = strdup(GetText(kProjectPath).c_str());
			SDL_PushEvent(&event);
		}
	}

	static bool IsJdkMissing()
	{
		return Rtt_StringIsEmpty(JavaHost::GetJdkPath());
	}

	void DlgAndroidBuild::OpenKeystore()
	{
		string& keystore = trim(fFields[kKeystore].text);
		error_code errorCode;
		if (!keystore.empty())
		{
			// Gradle has another working directory
			const filesystem::path absolutePath = filesystem::absolute(keystore, errorCode);
			if (!errorCode)
			{
				keystore = absolutePath.string();
			}
		}
		fOpenedKeystore = keystore;
		fKeyAliases.clear();
		fKeyAliasIndex = -1;
		fKeystorePasswordText.clear();

		if (keystore.empty())
		{
			return;
		}

		if (!filesystem::is_regular_file(keystore, errorCode))
		{
			ShowWarning(kKeystoreNotFound + keystore, kNoField);
			return;
		}

		// only Java can read a keystore
		if (IsJdkMissing())
		{
			ShowMissingJdk();
			return;
		}

		fKeystorePasswordText = keystore == GetDebugKeystorePath() ? "android" : FindPassword(keystore);

		if (fKeystorePasswordText.empty() || !ReadKeystore())
		{
			AskPassword(kKeystorePassword);
		}
	}

	bool DlgAndroidBuild::ReadKeystore()
	{
		ListKeyStore listKeyStore;		// uses Java to read keystore
		if (!listKeyStore.GetAliasList(GetText(kKeystore).c_str(), fKeystorePasswordText.c_str()))
		{
			Rtt_LogException("The selected keystore is either invalid or an incorrect password was entered\n");
			return false;
		}

		fKeyAliases.clear();
		for (int i = 0; i < listKeyStore.GetSize(); i++)
		{
			fKeyAliases.push_back(listKeyStore.GetAlias(i));
		}

		if (fKeyAliases.empty())
		{
			Rtt_LogException("The selected keystore doesn't have any aliases.\n");
			return false;
		}

		fKeyAliasIndex = fKeyAliases.size() == 1 ? 0 : -1;

		// the alias that the last build of the project used from this keystore
		Config& cfg = app->GetConfig();
		const string keystoreKey = GetConfigKey(fFields[kKeystore].configName);
		const string aliasKey = GetConfigKey("keyAlias");
		if (cfg.HasItem(keystoreKey) && cfg.HasItem(aliasKey) && cfg[keystoreKey].to_string() == fOpenedKeystore)
		{
			const auto it = find(fKeyAliases.begin(), fKeyAliases.end(), cfg[aliasKey].to_string());
			if (it != fKeyAliases.end())
			{
				fKeyAliasIndex = (int)(it - fKeyAliases.begin());
			}
		}
		return true;
	}

	string DlgAndroidBuild::GetAliasPasswordKey() const
	{
		return GetText(kKeystore) + "-" + fKeyAliases[fKeyAliasIndex];
	}

	bool DlgAndroidBuild::ValidateAliasPassword()
	{
		ListKeyStore listKeyStore;
		const string resourcesDir = string(GetStartupPath(NULL)) + "/Resources";
		return listKeyStore.AreKeyStoreAndAliasPasswordsValid(GetText(kKeystore).c_str(), fKeystorePasswordText.c_str(),
			fKeyAliases[fKeyAliasIndex].c_str(), fAliasPasswordText.c_str(), resourcesDir.c_str());
	}

	string DlgAndroidBuild::FindPassword(const string& key)
	{
		const map<string, string>& enteredPasswords = solarSimulator->GetBuildPasswords();
		const auto it = enteredPasswords.find(key);
		if (it != enteredPasswords.end())
		{
			return it->second;
		}

		Config& savedPasswords = app->GetPwdStore();
		const string escapedKey = EscapeConfigName(key);
		if (savedPasswords.HasItem(escapedKey))
		{
			return savedPasswords[escapedKey].to_string();
		}

		// older versions saved the name as it is
		return savedPasswords.HasItem(key) ? savedPasswords[key].to_string() : "";
	}

	void DlgAndroidBuild::AskPassword(PasswordKind kind)
	{
		fAskedPassword = kind;
		fPasswordInput[0] = 0;
		fPasswordError.clear();
		fSavesPassword = false;
		fFocusesPassword = true;
	}

	void DlgAndroidBuild::OnPasswordEntered()
	{
		const PasswordKind kind = fAskedPassword;
		string& password = kind == kKeystorePassword ? fKeystorePasswordText : fAliasPasswordText;
		password = fPasswordInput;

		if (IsJdkMissing())
		{
			fAskedPassword = kNoPassword;
			ShowMissingJdk();
			return;
		}

		if (!(kind == kKeystorePassword ? ReadKeystore() : ValidateAliasPassword()))
		{
			fPasswordError = kind == kKeystorePassword ? "The password for the Key Store located at " + GetText(kKeystore) + " was not valid, or the Key Store was not valid."
				: "The password for the alias was not valid, or the Java JDK was not found.";
			fPasswordInput[0] = 0;
			return;
		}

		const string key = kind == kKeystorePassword ? GetText(kKeystore) : GetAliasPasswordKey();
		solarSimulator->GetBuildPasswords()[key] = password;

		if (fSavesPassword)
		{
			Config& passwords = app->GetPwdStore();
			passwords[EscapeConfigName(key)] = password;
			passwords.Save();
		}

		fAskedPassword = kNoPassword;
		if (kind == kAliasPassword)
		{
			fIsAliasPasswordValid = true;
			StartBuild(false);
		}
	}

	void DlgAndroidBuild::OnCheckBoxClicked(const CheckBox& checkBox)
	{
		const string problem = GetLiveServerProblem();

		if (checkBox.isChecked && !problem.empty())
		{
			fCheckBoxes[0].isChecked = false;
			ShowWarning(problem, kNoField);
			return;
		}

		if (checkBox.isChecked && GetText(kKeystore) != GetDebugKeystorePath())
		{
			AskForDebugKeystore();
		}
	}

	void DlgAndroidBuild::OnBuildSucceeded()
	{
		fHasBuiltApp = true;
		fHasLiveBuild = IsLiveBuild();
	}

	void DlgAndroidBuild::AskForDebugKeystore()
	{
		Message question;
		question.title = "Create Live Build";
		question.text = string("You must have the Debug keystore selected to create a Live Build.\n\nDo you want to select it now?");
		question.acceptLabel = "Yes";
		question.refuseLabel = "No";
		question.helpAddress = "https://docs.coronalabs.com/guide/distribution/liveBuild/";
		question.onRefused = [this]() { fCheckBoxes[0].isChecked = false; };

		question.onAccepted = [this]()
		{
			fFields[kKeystore].text = GetDebugKeystorePath();
			OpenKeystore();
		};

		ShowMessage(question);
	}

	void DlgAndroidBuild::AskForSdkLicense()
	{
		Message question;
		question.title = "Building Android App";
		question.text = string("You are about to build an Android app for the first time with this build system.\n"
			"It uses the Android SDK and you must read and accept its license agreement in order to proceed.\n"
			"Note, the first time it will download about 650Mb which can take several minutes.\n"
			"Press 'Yes' to accept, 'No' to decline or 'Help' to read the license agreement.");
		question.acceptLabel = "Yes";
		question.refuseLabel = "No";
		question.helpAddress = "https://developer.android.com/studio/terms";

		question.onAccepted = [this]()
		{
			Config& cfg = app->GetConfig();
			cfg[kAcceptedSdkLicense] = "1";
			cfg.Save();
			StartBuild(false);
		};

		ShowMessage(question);
	}

	void DlgAndroidBuild::ShowMissingJdk()
	{
		Message question;
		question.text = string(JavaHost::GetMissingJdkMessage()) + "\n\nWould you like to download it now?";
		question.acceptLabel = "Yes";
		question.refuseLabel = "No";
		question.onAccepted = []() { solarSimulator->OpenOnDesktop("https://adoptium.net/temurin/releases/?version=17"); };
		ShowMessage(question);
	}

	bool DlgAndroidBuild::DrawPopup()
	{
		if (fIsKeystoreBrowserShown)
		{
			fKeystoreBrowser.Display();
			fIsKeystoreBrowserShown = fKeystoreBrowser.IsOpened() && !fKeystoreBrowser.HasSelected();
			if (fKeystoreBrowser.HasSelected())
			{
				fFields[kKeystore].text = fKeystoreBrowser.GetSelected().string();
				fKeystoreBrowser.ClearSelected();
				OpenKeystore();
			}
			return true;
		}

		if (fAskedPassword == kNoPassword)
		{
			return false;
		}

		const char* title = "Enter Password";
		ImGui::OpenPopup(title);
		MoveToCenter();
		if (ImGui::BeginPopupModal(title, NULL, ImGuiWindowFlags_AlwaysAutoResize))
		{
			const bool canUseKeys = ImGui::IsWindowFocused() && !ImGui::IsWindowAppearing();
			bool isEnterPressed = canUseKeys && IsEnterPressed();
			bool isCancelled = canUseKeys && ImGui::IsKeyPressed(ImGuiKey_Escape, false);
			bool isAccepted = false;

			if (fPasswordError.empty())
			{
				const string key = fAskedPassword == kKeystorePassword ? "Keystore: " + GetText(kKeystore) : "Key alias: " + fKeyAliases[fKeyAliasIndex];
				ImGui::Dummy(ImVec2(300, 10));
				ImGui::TextUnformatted("Please enter the password for");
				TextWrappedToWindow(key, isEnterPressed);
				ImGui::Dummy(ImVec2(0, 10));

				if (fFocusesPassword)
				{
					ImGui::SetKeyboardFocusHere();
					fFocusesPassword = false;
				}
				ImGui::InputText("##password", fPasswordInput, sizeof(fPasswordInput), ImGuiInputTextFlags_Password);
				ImGui::Checkbox("Save Password", &fSavesPassword);
				ImGui::Dummy(ImVec2(0, 20));

				MoveToCenterOfLine(GetButtonsWidth(2, BUTTON_WIDTH));
				isAccepted = DrawButton("OK", BUTTON_WIDTH, isEnterPressed);
				ImGui::SameLine();
				isCancelled |= DrawButton("Cancel", BUTTON_WIDTH, isEnterPressed);
				isAccepted |= isEnterPressed;
			}
			else
			{
				ImGui::Dummy(ImVec2(100, 10));
				TextWrappedToWindow(fPasswordError, isEnterPressed);
				ImGui::Dummy(ImVec2(100, 30));

				MoveToCenterOfLine(BUTTON_WIDTH);
				if (DrawButton("OK", BUTTON_WIDTH, isEnterPressed) || isEnterPressed || isCancelled)
				{
					fPasswordError.clear();
					fFocusesPassword = true;
					isCancelled = false;
				}
			}

			if (isCancelled)
			{
				fAskedPassword = kNoPassword;
			}
			else if (isAccepted)
			{
				OnPasswordEntered();
			}

			if (fAskedPassword == kNoPassword)
			{
				ImGui::CloseCurrentPopup();
			}
			ImGui::EndPopup();
		}
		return true;
	}

	void DlgAndroidBuild::Browse(FieldId id)
	{
		if (id == kKeystore)
		{
			fKeystoreBrowser.SetPwd(filesystem::path(GetText(kKeystore)).parent_path());
			fKeystoreBrowser.Open();
			fIsKeystoreBrowserShown = true;
		}
		else
		{
			DlgBuild::Browse(id);
		}
	}

	void DlgAndroidBuild::OnIdle()
	{
		if (GetText(kKeystore) != fOpenedKeystore && GetEditedField() != kKeystore)
		{
			OpenKeystore();
		}
	}

	void DlgAndroidBuild::DrawControlsBelow(FieldId id, float inputX, float inputWidth)
	{
		if (id == kPackage)
		{
			ImGui::SetCursorPosX(inputX);
			ImGui::TextUnformatted("A unique Java-style package identifier for your app\n(e.g. com.acme.games.myfarmgame)");
		}
		else if (id == kProjectPath)
		{
			ImGui::SetCursorPosX(kLeftPadding);
			ImGui::AlignTextToFramePadding();
			ImGui::TextUnformatted("Target App Store:");
			ImGui::SameLine(inputX);
			ImGui::SetNextItemWidth(inputWidth);
			const auto getName = [](void*, int index, const char** name)
			{
				*name = TargetAndroidAppStore::GetByIndex(index)->GetName();
				return true;
			};
			ImGui::Combo("##appStore", &fAppStoreIndex, getName, NULL, TargetAndroidAppStore::GetCount());
		}
		else if (id == kKeystore)
		{
			ImGui::SetCursorPosX(kLeftPadding);
			ImGui::AlignTextToFramePadding();
			ImGui::TextUnformatted("Key Alias:");
			ImGui::SameLine(inputX);
			ImGui::SetNextItemWidth(inputWidth);

			const char* shownAlias = HasKeyAlias() ? fKeyAliases[fKeyAliasIndex].c_str() : fKeyAliases.empty() ? "" : kChooseAlias;
			if (ImGui::BeginCombo("##keyAlias", shownAlias))
			{
				for (int i = 0; i < (int)fKeyAliases.size(); i++)
				{
					ImGui::PushID(i);
					if (ImGui::Selectable(fKeyAliases[i].c_str(), i == fKeyAliasIndex))
					{
						fKeyAliasIndex = i;
					}
					ImGui::PopID();
				}

				// the user can enter the password that was refused before
				const bool isEmpty = fKeyAliases.empty();
				if (isEmpty)
				{
					ImGui::CloseCurrentPopup();
				}
				ImGui::EndCombo();

				if (isEmpty)
				{
					OpenKeystore();
				}
			}
		}
	}

	static bool IsValidPackageName(const string& package)
	{
		const string validatorPath = string(GetStartupPath(NULL)) + "/Resources/AndroidValidation.lua";
		lua_State* L = Rtt_AndroidSupportTools_NewLuaState(validatorPath.c_str());
		const bool isValid = Rtt_AndroidSupportTools_IsAndroidPackageName(L, package.c_str());
		Rtt_AndroidSupportTools_CloseLuaState(L);
		return isValid;
	}

	bool DlgAndroidBuild::Validate()
	{
		const bool isAliasPasswordValid = fIsAliasPasswordValid;
		fIsAliasPasswordValid = false;

		if (!app->GetConfig().HasItem(kAcceptedSdkLicense) && LinuxAndroidDevice::IsSdkIncomplete())
		{
			AskForSdkLicense();
			return false;
		}

		if (!DlgBuild::Validate())
		{
			return false;
		}

		if (!ValidateVersionCode("Your version code is invalid.\n\nThis number represents the \"android:versionCode\" for your application. It must be a single number and may not contain dots. This version number cannot be less than 1."))
		{
			return false;
		}

		if (GetText(kVersionName).empty())
		{
			ShowWarning("You must provide a version name for your application.", kVersionName);
			return false;
		}

		if (GetText(kPackage).empty())
		{
			ShowWarning("You must provide a unique package name.", kPackage);
			return false;
		}

		if (!IsValidPackageName(GetText(kPackage)))
		{
			ShowWarning("Valid package names can have one or more letters, numbers or underscores separated by a dot, for example 'com.acme_co.games3'.  "
				"There must be at least two strings separated by dots, and each string can't start with a number.  "
				"Java language reserved words (for, interface, etc.) are not permitted.  "
				"See http://download.oracle.com/javase/tutorial/java/package/namingpkgs.html.", kPackage);
			return false;
		}

		if (GetText(kKeystore).empty())
		{
			ShowWarning("You must select a keystore file to be used to digitally sign your application.", kKeystore);
			return false;
		}

		error_code errorCode;
		if (!filesystem::is_regular_file(GetText(kKeystore), errorCode))
		{
			ShowWarning(kKeystoreNotFound + GetText(kKeystore), kKeystore);
			return false;
		}

		if (IsLiveBuild() && GetText(kKeystore) != GetDebugKeystorePath())
		{
			AskForDebugKeystore();
			return false;
		}

		if (fKeyAliases.empty() || GetText(kKeystore) != fOpenedKeystore)
		{
			OpenKeystore();

			if (fKeyAliases.empty())
			{
				return false;
			}
		}

		if (!HasKeyAlias())
		{
			ShowWarning("You must select a key alias that you want to sign your application with.", kNoField);
			return false;
		}

		if (IsJdkMissing())
		{
			ShowMissingJdk();
			return false;
		}

		if (!isAliasPasswordValid)
		{
			fAliasPasswordText = GetText(kKeystore) == GetDebugKeystorePath() ? "android" : FindPassword(GetAliasPasswordKey());

			if (fAliasPasswordText.empty() || !ValidateAliasPassword())
			{
				AskPassword(kAliasPassword);
				return false;
			}
		}

		Config& cfg = app->GetConfig();
		cfg[kLastKeystore] = GetText(kKeystore);
		cfg[kLastAppStore] = TargetAndroidAppStore::GetByIndex(fAppStoreIndex)->GetStringId();
		cfg[GetConfigKey("keyAlias")] = fKeyAliases[fKeyAliasIndex];
		return true;
	}

	DlgBuild::BuildFunction DlgAndroidBuild::GetBuildFunction()
	{
		const string appName = GetText(kApplicationName);
		const string versionName = GetText(kVersionName);
		const int versionCode = atoi(GetText(kVersionCode).c_str());
		const string package = GetText(kPackage);
		const string projectPath = GetText(kProjectPath);
		const string outputPath = GetDestinationPath();
		const string installPath = GetStartupPath(NULL);
		const string targetAppStore = TargetAndroidAppStore::GetByIndex(fAppStoreIndex)->GetStringId();
		const string keystore = GetText(kKeystore);
		const string keystorePassword = fKeystorePasswordText;
		const string keyAlias = fKeyAliases[fKeyAliasIndex];
		const string aliasPassword = fAliasPasswordText;
		const bool isLiveBuild = IsLiveBuild();

		return [=](const MPlatformServices& services, const char* temporaryFolder, string& message)
		{
			// ensure unzip is installed on the users system
			if (!Rtt_FileExists("/usr/bin/unzip"))
			{
				message = "/usr/bin/unzip not found";
				return (int)PlatformAppPackager::kLocalPackagingError;
			}

			if (!Rtt_FileExists((installPath + "/Solar2DBuilder").c_str()))
			{
				message = "Solar2DBuilder is not found";
				return (int)PlatformAppPackager::kLocalPackagingError;
			}

			const string resourcePath = installPath + "/Resources";
			if (filesystem::is_symlink(resourcePath))
			{
				message = "Resources path is a link, it must be regular folder";
				return (int)PlatformAppPackager::kLocalPackagingError;
			}

			error_code errorCode;
			filesystem::create_directories(outputPath, errorCode);
			if (errorCode)
			{
				message = "Failed to create the selected output directory.\n" + outputPath + "\n" + errorCode.message();
				return (int)PlatformAppPackager::kLocalPackagingError;
			}

			Rtt_Log("\nStarting Android build...\n");

			AndroidAppPackager packager(services, resourcePath.c_str());
			packager.ReadBuildSettings(projectPath.c_str());
			const char* customBuildId = packager.GetCustomBuildId();
			if (!Rtt_StringIsEmpty(customBuildId))
			{
				Rtt_Log("\nUsing custom Build Id %s\n", customBuildId);
			}

			AndroidAppPackagerParams params(appName.c_str(), versionName.c_str(), "no-identity", "",
				projectPath.c_str(), outputPath.c_str(), resourcePath.c_str(), TargetDevice::kAndroidPlatform, targetAppStore.c_str(),
				(S32)TargetDevice::VersionForPlatform(TargetDevice::kAndroidPlatform), customBuildId, NULL,
				package.c_str(), true, keystore.c_str(), keystorePassword.c_str(), keyAlias.c_str(), aliasPassword.c_str(), versionCode);
			params.SetBuildSettingsPath((projectPath + "/build.settings").c_str());
			params.SetLiveBuild(isLiveBuild);

			const int result = packager.Build(&params, temporaryFolder);
			message = GetResultMessage(result, params, "Android build failed.");
			return result;
		};
	}

	vector<DlgBuild::ResultAction> DlgAndroidBuild::GetResultActions()
	{
		vector<ResultAction> actions = DlgBuild::GetResultActions();
		const string folder = GetDestinationPath();
		const string package = GetText(kPackage);
		string fileName = GetAppFileName() + ".apk";

		// as the packager names the file
		ReplaceString(fileName, "\\", "_");
		const string apkPath = folder + "/" + fileName;

		actions.insert(actions.begin(), { "Copy to Device", [this, apkPath, package]()
		{
			StartCopy("Copying app...", [apkPath, package](string& message) { return LinuxAndroidDevice::RunApp(apkPath, package, message); });
		}, true });
		return actions;
	}

	//
	// DlgHTML5Build
	//

	DlgHTML5Build::DlgHTML5Build(const std::string& title, int w, int h)
		: DlgBuild(title, w, h, ".html5")
	{
		fShownFields = { kApplicationName, kVersionCode, kProjectPath, kSaveToFolder };
		fCheckBoxes = {
			{ "Include Standard Resources", "includeStandardResources", true },
			{ "Create FB Instant archive", "createFBInstantArchive", false } };
		LoadSettings();
		LoadVersionCode();
	}

	bool DlgHTML5Build::Validate()
	{
		return DlgBuild::Validate()
			&& ValidateVersionCode("Your version code is invalid.\n\nIt must be a single number and may not contain dots. This version number cannot be less than 1.");
	}

	string DlgHTML5Build::GetOutputError() const
	{
		return PlatformAppPackager::GetProjectAsOutputError(GetText(kProjectPath), GetDestinationPath());
	}

	DlgBuild::BuildFunction DlgHTML5Build::GetBuildFunction()
	{
		const string appName = GetAppFileName();
		const string version = GetText(kVersionCode);
		const string projectPath = GetText(kProjectPath);
		const string saveToFolder = GetText(kSaveToFolder);
		const bool includesStandardResources = fCheckBoxes[0].isChecked;
		const bool createsFBInstantArchive = fCheckBoxes[1].isChecked;

		return [=](const MPlatformServices& services, const char* temporaryFolder, string& message)
		{
			WebAppPackager packager(services);
			packager.ReadBuildSettings(projectPath.c_str());
			const char* customBuildId = packager.GetCustomBuildId();
			if (!Rtt_StringIsEmpty(customBuildId))
			{
				Rtt_Log("\nUsing custom Build Id %s\n", customBuildId);
			}

			WebAppPackagerParams params(appName.c_str(), version.c_str(), NULL, NULL,
				projectPath.c_str(), saveToFolder.c_str(), NULL, TargetDevice::kWebPlatform, TargetDevice::kWeb1_0,
				TargetDevice::kWebGenericBrowser, customBuildId, NULL, "bundleId", true,
				includesStandardResources, NULL, createsFBInstantArchive);
			params.SetBuildSettingsPath((projectPath + "/build.settings").c_str());

			const int result = packager.Build(&params, temporaryFolder);
			message = GetResultMessage(result, params, "Failed to build the application.");
			return result;
		};
	}

	vector<DlgBuild::ResultAction> DlgHTML5Build::GetResultActions()
	{
		vector<ResultAction> actions = DlgBuild::GetResultActions();
		const string folder = GetDestinationPath();
		actions.insert(actions.begin(), { "Open in Browser", [folder]() { solarSimulator->OpenLiveServer("html5:" + folder); } });
		return actions;
	}

	//
	// DlgLinuxBuild
	//

	DlgLinuxBuild::DlgLinuxBuild(const std::string& title, int w, int h)
		: DlgBuild(title, w, h, ".Linux")
	{
		fAsksToReplace = true;
		fShownFields = { kApplicationName, kVersion, kProjectPath, kSaveToFolder };
		fCheckBoxes = { { "Include Standard Resources", "includeStandardResources", true } };
		LoadSettings();
	}

	string DlgLinuxBuild::GetOutputError() const
	{
		return PlatformAppPackager::GetOutputInProjectError(GetText(kProjectPath), GetText(kSaveToFolder));
	}

	bool DlgLinuxBuild::Validate()
	{
		if (!DlgBuild::Validate())
		{
			return false;
		}

		if (GetText(kVersion).empty())
		{
			ShowWarning("You must provide a version string.", kVersion);
			return false;
		}

		return true;
	}

	DlgBuild::BuildFunction DlgLinuxBuild::GetBuildFunction()
	{
		const string appName = GetAppFileName();
		const string version = GetText(kVersion);
		const string projectPath = GetText(kProjectPath);
		const string saveToFolder = GetText(kSaveToFolder);
		const bool includesStandardResources = fCheckBoxes[0].isChecked;

		return [=](const MPlatformServices& services, const char* temporaryFolder, string& message)
		{
			LinuxAppPackager packager(services);
			packager.ReadBuildSettings(projectPath.c_str());
			const char* customBuildId = packager.GetCustomBuildId();
			if (!Rtt_StringIsEmpty(customBuildId))
			{
				Rtt_Log("\nUsing custom Build Id %s\n", customBuildId);
			}

			LinuxAppPackagerParams params(appName.c_str(), version.c_str(), NULL, NULL,
				projectPath.c_str(), saveToFolder.c_str(), NULL, TargetDevice::kLinuxPlatform, TargetDevice::kLinux,
				TargetDevice::kLinux, customBuildId, NULL, "bundleId", true, NULL, includesStandardResources, false, false);
			params.SetBuildSettingsPath((projectPath + "/build.settings").c_str());

			const int result = packager.Build(&params, temporaryFolder);
			message = GetResultMessage(result, params, "Failed to build the application.");
			return result;
		};
	}

	vector<DlgBuild::ResultAction> DlgLinuxBuild::GetResultActions()
	{
		vector<ResultAction> actions = DlgBuild::GetResultActions();
		const string folder = GetDestinationPath();
		const string appPath = folder + "/" + filesystem::path(folder).stem().string();
		actions.insert(actions.begin(), { "Run the App", [this, appPath]()
		{
			// the app and the project would play their sounds at once
			if (LinuxConsole::RunApp(appPath))
			{
				KeepAppSuspended();
			}
		} });
		return actions;
	}

#if defined(Rtt_SIMULATOR)

	//
	// DlgWindowsBuild
	//

	DlgWindowsBuild::DlgWindowsBuild(const std::string& title, int w, int h)
		: DlgBuild(title, w, h, ".Win32")
	{
		fAsksToReplace = true;
		fShownFields = { kApplicationName, kExeFileName, kVersion, kCopyright, kCompanyName, kDescription, kProjectPath, kSaveToFolder };
		fHelpAddress = "https://docs.coronalabs.com/daily/guide/distribution/win32Build";
		LoadSettings();

		// defaults
		if (GetText(kExeFileName).empty())
		{
			string exeFileName(GetText(kApplicationName));
			if (!Rtt_StringEndsWithNoCase(exeFileName.c_str(), ".exe"))
			{
				exeFileName.append(".exe");
			}
			fFields[kExeFileName].text = exeFileName;
		}

		if (GetText(kCopyright).empty())
		{
			const time_t now = time(NULL);
			fFields[kCopyright].text = "Copyright " + to_string(localtime(&now)->tm_year + 1900);
		}

		// a project can have an empty company name
		Config& cfg = app->GetConfig();
		if (!cfg.HasItem(GetConfigKey(fFields[kCompanyName].configName)) && cfg.HasItem(kLastCompanyName))
		{
			fFields[kCompanyName].text = cfg[kLastCompanyName].to_string();
		}
	}

	bool DlgWindowsBuild::Validate()
	{
		if (!DlgBuild::Validate())
		{
			return false;
		}

		const string& exeFileName = GetText(kExeFileName);
		if (exeFileName.empty())
		{
			ShowWarning("You must provide a name for the EXE file to be built.", kExeFileName);
			return false;
		}

		if (exeFileName.find_first_of("\\/:*?\"<>|") != string::npos)
		{
			ShowWarning("The EXE file name is invalid. It cannot contain the following characters:\n\n     \\ / : * ? \" < > |", kExeFileName);
			return false;
		}

		const string& version = GetText(kVersion);
		if (version.empty())
		{
			ShowWarning("You must provide a version string.", kVersion);
			return false;
		}

		if (!IsValidVersion(version))
		{
			ShowWarning("The given version string is invalid. It may only contain numbers and periods. It also must be formatted as follows:\n\n"
				"      <Major>.<Minor>.<Build>.<SpecialBuild>\n\n"
				"You do not have to provide all 4 parts of the version string. Any version number components not provided will be set to zero on the built EXE.", kVersion);
			return false;
		}

		return true;
	}

	DlgBuild::BuildFunction DlgWindowsBuild::GetBuildFunction()
	{
		const string appName = GetText(kApplicationName);
		const string exeFileName = GetText(kExeFileName);
		const string version = GetText(kVersion);
		const string copyright = GetText(kCopyright);
		const string companyName = GetText(kCompanyName);
		const string description = GetText(kDescription);
		const string projectPath = GetText(kProjectPath);
		const string outputPath = GetDestinationPath();

		return [=](const MPlatformServices& services, const char* temporaryFolder, string& message)
		{
			Win32AppPackagerParams::CoreSettings settings{};
			settings.AppName = appName.c_str();
			settings.VersionString = version.c_str();
			settings.SourceDirectoryPath = projectPath.c_str();
			settings.DestinationDirectoryPath = outputPath.c_str();

			Win32AppPackagerParams params(settings);
			params.SetExeFileName(exeFileName.c_str());
			params.SetCompanyName(companyName.c_str());
			params.SetCopyrightString(copyright.c_str());
			params.SetAppDescription(description.c_str());
			params.SetIncludeBuildSettings(true);
			params.SetStripDebug(true);
			params.SetBuildSettingsPath((projectPath + "/build.settings").c_str());

			Win32AppPackager packager(services);
			const int result = packager.Build(&params, temporaryFolder);
			message = GetResultMessage(result, params, "Failed to build the application.");
			return result;
		};
	}

	vector<DlgBuild::ResultAction> DlgWindowsBuild::GetResultActions()
	{
		const string folder = GetDestinationPath();
		return { { "View in File Manager", [folder]() { solarSimulator->OpenOnDesktop(folder); } } };
	}

#endif // Rtt_SIMULATOR

}	// Rtt
