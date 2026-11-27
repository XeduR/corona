-- Creates the ~/Library/Application Support/Solar2D/Native symlink pointing at the Native folder shipped next to this app.
-- Compiled into "Setup Solar2D Native.app" by bin/mac/build_dmg.sh (osacompile) at DMG build time.
on run
	set dialog_header to "Setup Solar2D Native"
	-- The link target is this applet's parent (the Native folder) with a trailing slash, since readers append "../Solar2D Simulator.app" directly.
	set native_source to (do shell script "dirname " & quoted form of POSIX path of (path to me)) & "/"
	set support_folder to POSIX path of (path to application support folder from user domain) & "Solar2D"
	set native_link to support_folder & "/Native"
	activate
	try
		do shell script "mkdir -p " & quoted form of support_folder
		-- Replaces an existing link only; a real directory at the link path is left alone and reported below.
		do shell script "rm -f " & quoted form of native_link
		do shell script "ln -s " & quoted form of native_source & " " & quoted form of native_link
		display dialog "Created symbolic link:\n\n" & native_link & " -> " & native_source & "\n\nSolar2D Native is ready." buttons {"OK"} default button "OK" with title dialog_header
	on error errMsg
		display dialog "Failed to create:\n\n" & native_link & "\n\nThis step must be performed manually.\n\nError: " & errMsg buttons {"OK"} default button "OK" with title dialog_header with icon caution
	end try
end run
