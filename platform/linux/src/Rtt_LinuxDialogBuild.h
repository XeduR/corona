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
#include "Rtt_LinuxDialogText.h"
#include "Rtt_LinuxBuildThread.h"
#include "Rtt_LinuxUtils.h"

namespace Rtt
{
	class MPlatformServices;

	// The fields, the build and the messages that the build dialogs have in common.
	struct DlgBuild : public Window
	{
		DlgBuild(const std::string& title, int w, int h, const char* outputExtension);
		virtual ~DlgBuild();

		void Draw() override;
		bool IsModal() const override { return true; }
		bool CanClose() const override { return !fIsBuilding; }

	protected:

		enum FieldId
		{
			kApplicationName,
			kExeFileName,
			kVersion,
			kVersionCode,
			kVersionName,
			kPackage,
			kCopyright,
			kCompanyName,
			kDescription,
			kProjectPath,
			kKeystore,
			kSaveToFolder,

			kFieldCount,
			kNoField = kFieldCount
		};

		struct TextField
		{
			const char* label;
			const char* configName;		// NULL when it is not remembered
			int maxLength;		// in characters
			int flags;
			std::string text;
		};

		struct CheckBox
		{
			const char* label;
			const char* configName;
			bool isChecked;
		};

		struct ResultAction
		{
			const char* label;
			std::function<void()> run;
			bool keepsDialogOpen = false;
		};

		struct Message
		{
			LinuxDialogText text;
			std::string title = "Warning";
			std::string acceptLabel = "OK";
			std::string refuseLabel;		// empty for a message without a choice
			const char* helpAddress = NULL;		// NULL without a Help button
			std::function<void()> onAccepted;
			std::function<void()> onRefused;
		};

		// Runs beside the main loop, so it must not use the dialog, the project's runtime or anything else that belongs to them.
		// Returns 0 or the number of the error.
		typedef std::function<int(const MPlatformServices& services, const char* temporaryFolder, std::string& message)> BuildFunction;

		virtual BuildFunction GetBuildFunction() = 0;
		virtual bool Validate();

		// Returns why the app cannot be built to the chosen folder, or an empty string.
		virtual std::string GetOutputError() const { return ""; }

		virtual void DrawControlsBelow(FieldId id, float inputX, float inputWidth) {}
		virtual void Browse(FieldId id);
		virtual void OnCheckBoxClicked(const CheckBox& checkBox) {}

		// Draws a window on top of the dialog, and returns false when there is none.
		virtual bool DrawPopup() { return false; }

		// Called in every frame in which no button was pressed and no window is on top of the dialog.
		virtual void OnIdle() {}

		// The field that has the keyboard focus for typing
		FieldId GetEditedField() const { return fEditedField; }

		virtual std::vector<ResultAction> GetResultActions();
		virtual void OnBuildSucceeded() {}

		void LoadSettings();
		void SaveSettings();
		std::string GetConfigKey(const char* configName) const;

		const std::string& GetText(FieldId id) const { return fFields[id].text; }
		void ShowMessage(const Message& message, FieldId fieldToFocus = kNoField);
		void ShowWarning(const std::string& message, FieldId fieldToFocus);
		bool HasMessage() const { return !fMessage.text.IsEmpty(); }

		void StartBuild(bool replacesOldBuild);

		// Copies the built app somewhere else while the dialog shows the progress. The work returns whether it succeeded, and its message is shown.
		void StartCopy(const char* progressText, const std::function<bool(std::string& message)>& copy);

		// The version code of the last build, or the one in "build.settings"
		void LoadVersionCode();
		bool ValidateVersionCode(const char* invalidCodeWarning);

		std::string GetAppFileName() const;
		std::string GetDestinationPath() const;

		TextField fFields[kFieldCount];
		std::vector<FieldId> fShownFields;
		std::vector<CheckBox> fCheckBoxes;

		// The packager deletes the folder of an earlier build.
		bool fAsksToReplace;

		// The page behind F1 and the Help button. Without one, F1 opens the documentation of Solar2D.
		const char* fHelpAddress;

		// Leaves the project suspended when the dialog is closed.
		void KeepAppSuspended() { fHasSuspendedApp = false; }

	private:

		struct BuildResult
		{
			int errorCode;
			bool isStopped;
			std::string message;
		};

		static int OnFieldEdited(ImGuiInputTextCallbackData* data);
		static void RunBuild(const BuildFunction& build, const std::string& installPath, const std::string& destinationPath, BuildResult& result);

		void DrawField(FieldId id, float labelWidth, bool& isEnterPressed);
		void DrawMessage();
		void DrawProgress();
		void DrawResult();
		void OnBuildEnded();
		void OnCopyEnded();

		const char* fOutputExtension;
		bool fHasSuspendedApp;

		ImGui::FileBrowser fFolderBrowser;
		FieldId fFieldToFocus;
		FieldId fEditedField;

		Message fMessage;

		bool fIsBuilding;
		bool fIsStopping;
		bool fIsResultShown;
		const char* fProgressText;
		LinuxDialogText fResultText;

		// The build writes the result, so the thread has to end first.
		BuildResult fResult;
		LinuxBuildThread fBuildThread;
	};

	struct DlgAndroidBuild : public DlgBuild
	{
		DlgAndroidBuild(const std::string& title, int w, int h);
		virtual ~DlgAndroidBuild();

	protected:

		BuildFunction GetBuildFunction() override;
		bool Validate() override;
		void DrawControlsBelow(FieldId id, float inputX, float inputWidth) override;
		void Browse(FieldId id) override;
		void OnCheckBoxClicked(const CheckBox& checkBox) override;
		void OnBuildSucceeded() override;
		bool DrawPopup() override;
		void OnIdle() override;
		std::vector<ResultAction> GetResultActions() override;

	private:

		enum PasswordKind
		{
			kNoPassword,
			kKeystorePassword,
			kAliasPassword
		};

		void OpenKeystore();
		bool ReadKeystore();
		bool HasKeyAlias() const { return fKeyAliasIndex >= 0; }
		bool ValidateAliasPassword();
		std::string GetAliasPasswordKey() const;
		static std::string FindPassword(const std::string& key);
		void AskPassword(PasswordKind kind);
		void OnPasswordEntered();
		bool IsLiveBuild() const { return fCheckBoxes[0].isChecked; }
		void AskForDebugKeystore();
		void AskForSdkLicense();
		void ShowMissingJdk();

		ImGui::FileBrowser fKeystoreBrowser;
		bool fIsKeystoreBrowserShown;

		// The keystore that the aliases belong to, also when it could not be read
		std::string fOpenedKeystore;
		std::vector<std::string> fKeyAliases;

		// Negative while the user has not chosen one of several aliases.
		int fKeyAliasIndex;
		int fAppStoreIndex;
		std::string fKeystorePasswordText;
		std::string fAliasPasswordText;
		bool fIsAliasPasswordValid;

		PasswordKind fAskedPassword;
		char fPasswordInput[64];
		bool fSavesPassword;
		bool fFocusesPassword;
		std::string fPasswordError;

		bool fHasBuiltApp;

		// Tells whether Corona Live Server has to serve the project.
		bool fHasLiveBuild;
	};

	struct DlgLinuxBuild : public DlgBuild
	{
		DlgLinuxBuild(const std::string& title, int w, int h);

	protected:

		std::string GetOutputError() const override;
		BuildFunction GetBuildFunction() override;
		bool Validate() override;
		std::vector<ResultAction> GetResultActions() override;
	};

	struct DlgHTML5Build : public DlgBuild
	{
		DlgHTML5Build(const std::string& title, int w, int h);

	protected:

		std::string GetOutputError() const override;
		BuildFunction GetBuildFunction() override;
		bool Validate() override;
		std::vector<ResultAction> GetResultActions() override;
	};

#if defined(Rtt_SIMULATOR)
	struct DlgWindowsBuild : public DlgBuild
	{
		DlgWindowsBuild(const std::string& title, int w, int h);

	protected:

		BuildFunction GetBuildFunction() override;
		bool Validate() override;
		std::vector<ResultAction> GetResultActions() override;
	};
#endif

}
