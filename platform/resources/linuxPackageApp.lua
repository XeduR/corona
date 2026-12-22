---------------------------------------------------------------------------
--
-- This file is part of the Corona game engine.
-- For overview and more information on licensing please refer to README.md 
-- Home page: https://github.com/coronalabs/corona
-- Contact: support@coronalabs.com
--
------------------------------------------------------------------------------

local pluginCollector = require "CoronaBuilderPluginCollector"
processExecute = processExecute or os.execute

local lfs = require("lfs")
local json = require("json")
local http = require("socket.http")
local ltn12 = require("ltn12")
debugBuildProcess = 0
local dirSeparator = package.config:sub(1,1)
local buildSettings = nil
local sFormat = string.format
local linuxBuilderPrefx = "Linux Builder:"
local windows = (dirSeparator == '\\')

-- check if /usr/bin/tar exists, it is in Mac but not in Linux
local tar = "/usr/bin/tar"

if (isFile(tar) == false) then
	tar = "tar"   -- for linux
end

local function printf(msg, ...)
	luaPrint(msg:format(...))
end

local function log(...)
	luaPrint(...)
end

local function log3(...)
	if (debugBuildProcess >= 3) then
		luaPrint(...)
	end
end

local function quoteString(str)
	if not windows then
		-- the shell expands $ and ` inside double quotes
		return "'" .. str:gsub("'", "'\\''") .. "'"
	end

	str = str:gsub('\\', '\\\\')
	str = str:gsub('"', '\\"')

	return sFormat("\"%s\"", str)
end

local function pathJoin(p1, p2, ... )
	local res
	local p1s = p1:sub(-1) == dirSeparator
	local p2s = p2:sub(1, 1) == dirSeparator
	
	if (p1s and p2s) then
		res = p1:sub(1,-2) .. p2
	elseif (p1s or p2s) then
		res = p1 .. p2
	else
		res = p1 .. dirSeparator .. p2
	end
	
	if ... then
		return pathJoin(res, ...)
	else
		return res
	end
end

local function extractTar(archive, dst)
	mkdirs(dst)
	local cmd = tar .. ' -xzf ' .. quoteString(archive) .. ' -C ' ..  quoteString(dst .. dirSeparator) 
--	printf("extract tar cmd: %s", cmd)
	return os.execute(cmd)
end

local function gzip( path, appname, ext, destFile )
	local dst = pathJoin(path, destFile)
	if windows then
		local src = ''
		for i = 1, #ext do	
			src = src .. '"' .. pathJoin(path, appname .. ext[i]) .. '"'
			src = src .. ' '
		end
		local cmd = '""%CORONA_PATH%\\7za.exe" a -tzip "' .. dst .. '" ' ..  src
		processExecute(cmd);
	else
		local src = ''
		for i = 1, #ext do	
			src = src .. appname .. ext[i]
			src = src .. ' '
		end
		local cmd = 'cd '.. quoteString(path) .. ' && /usr/bin/zip "' .. dst .. '" ' .. src
		os.execute(cmd)
	end

	-- delete source files
	for i = 1, #ext do	
		os.remove(pathJoin(path, appname .. ext[i]))
	end
end

local function zip( folder, zipfile )
	if windows then
		local cmd = '""%CORONA_PATH%\\7za.exe" a ' .. zipfile .. ' ' ..  folder .. '/*"'
		return processExecute(cmd)
	else
		local cmd = 'cd '.. folder .. ' && /usr/bin/zip -r -X ' .. zipfile .. ' ' .. '*'
		return os.execute(cmd)
	end
end

local function unzip( archive, dst )
	if windows then
		local cmd = '""%CORONA_PATH%\\7za.exe" x -aoa "' .. archive .. '" -o"' ..  dst .. '"'
		return processExecute(cmd)
	else
		return os.execute('/usr/bin/unzip -o -q ' .. quoteString(archive) .. ' -d ' ..  quoteString(dst))
	end
end

local function createTarGZ(srcDir, tarFile, tarGZFile)
	log('crerating', tarGZFile)

	local cmd = 'cd '.. quoteString(srcDir) .. ' && ' .. tar .. ' --exclude=' .. tarGZFile .. ' -czf ' .. tarGZFile .. ' .'
	log3('createTarGZ:', cmd)
	
	return os.execute(cmd)
end

local function setControlParams(args, localTmpDir)
	local path = pathJoin(localTmpDir, 'DEBIAN', 'control')
	local f = io.open(path, "rb")
	
	if (f) then
		local s = f:read("*a")
		io.close(f)

		local count
 		s, count = s:gsub('@package', args.applicationName, 1)
 		s, count = s:gsub('@version', args.versionName, 1)
 		s, count = s:gsub('@size', '10000', 1)		-- fixme
 		s, count = s:gsub('@maintainer', 'Corona Labs corp. <support@coronalabs.com>', 1)
 		s, count = s:gsub('@description', 'This is my app', 1)
 		s = s .. '  ' .. 'description1\n'
 		s = s .. '  ' .. 'description2\n'
 		s = s .. '  ' .. 'description3\n'

		f = io.open(path, "wb")

		if (f) then
			f:write(s)
			io.close(f)
		end
	end
end

-- create deb file
local function createDebArchive(debFile, srcDir)
	local fi = io.open(pathJoin(srcDir, debFile), "wb")
	
	if (fi) then
		fi:write('!<arch>\n')
		fi:write('debian-binary   1410122664  0     0     100644  4         `\n')
		fi:write('2.0\n')

		-- add control.tar.gz
		local path = pathJoin(srcDir, 'DEBIAN', 'control.tar.gz')
		local f = io.open(path, "rb")
		
		if (f) then
			local filesize = f:seek("end")
			local s = sFormat('%d', filesize)
			
			while s:len() < 10 do
				s = s .. ' '
			end
			
			fi:write('control.tar.gz  1410122664  0     0     100644  ' .. s .. '`\n')
			f:seek("set", 0)

			local buf = f:read("*a")
			fi:write(buf)

			if ((filesize % 2) ~= 0) then
				fi:write('\n')
			end

			f:close()
		end

		-- add data.tar.gz
		local path = pathJoin(srcDir, 'CONTENTS', 'data.tar.gz')
		local f = io.open(path, "rb")
		
		if (f) then
			local filesize = f:seek("end")
			local s = sFormat('%d', filesize)
			
			while s:len() < 10 do
				s = s .. ' '
			end
			
			fi:write('data.tar.gz     1410122664  0     0     100644  ' .. s .. '`\n')
			f:seek("set", 0)
	
			local buf = f:read("*a")
			fi:write(buf)

			if (filesize % 2) ~= 0 then
				fi:write('\n')
			end

			f:close()
		end

		fi:close()
	end
end

local function copyFile(src, dst)
	local fi = io.open(src, "rb")
	
	if (fi) then
		local buf = fi:read("*a")
		fi:close()
		fi = io.open(dst, "wb")

		if (fi) then
			fi:write(buf)
			fi:close()
			return true
		end

		log3('copyFile failed to write: ', src, dst)
		return false
	end

	log3('copyFile failed to read: ', src, dst)
	return false;
end

local function copyFiles(srcFolder, dstFolder)
	for file in lfs.dir(srcFolder) do
		if (file ~= "." and file ~= "..") then
			fullPath = pathJoin(srcFolder, file)
			attributes = lfs.attributes(fullPath)
			if (attributes) then
				if (attributes.mode == "file") then
					copyFile(fullPath, pathJoin(dstFolder, file))
				end
			end
		end
	end
end

local function copyDir( src, dst )
	if windows then
		local cmd = 'robocopy "' .. src .. '" ' .. '"' .. dst.. '" /e 2> nul'
		return processExecute(cmd)>7 and 1 or 0
	else
		local cmd = 'cp -R ' .. quoteString(src) .. '/. ' ..  quoteString(dst)
		return os.execute(cmd)
	end
end

local function removeDir( dir )
	if windows then
		local cmd = 'rmdir /s/q "' .. dir .. '"'
		return processExecute(cmd)
	else
		os.execute("rm -f -r " .. quoteString(dir))
	end
end

-- returns nil for a folder that cannot be opened
local function getRealPath(dir)
	-- changing the current folder would change it for the Simulator that runs beside the build
	if resolvePath then
		return resolvePath(dir)
	end

	local currentDir = lfs.currentdir()

	if not lfs.chdir(dir) then
		return nil
	end

	local realPath = lfs.currentdir()

	if currentDir then
		lfs.chdir(currentDir)
	end

	return realPath
end

-- equal for two paths of the same folder, and for a link its own, because deleting a link keeps the folder it leads to
local function getFolderId(path)
	if windows then
		-- lfs has no inode numbers on Windows
		local realPath = getRealPath(path)
		return realPath and realPath:gsub("[A-Z]", string.lower) or nil
	end

	local attributes = lfs.symlinkattributes(path)
	return attributes and sFormat("%.0f:%.0f", attributes.dev, attributes.ino)
end

local function isInFolder(dir, folder)
	local folderId = getFolderId(folder)
	local separators = windows and "/\\" or "/"
	local separatorPattern = sFormat("[%s]", separators)
	local parentPattern = sFormat("^(.+)[%s][^%s]+$", separators, separators)

	-- the folder can hold the directory itself or a link that leads to it
	for _, path in pairs({getRealPath(dir), dir}) do
		while folderId and path do
			path = path:gsub(separatorPattern .. "+$", "")

			-- the rest is a relative name or a drive
			if not path:find(separatorPattern) then
				break
			end

			if getFolderId(path) == folderId then
				return true
			end

			path = path:match(parentPattern)
		end
	end

	return false
end

local function loadTable(path)
	local loc = location

	if not location then
		loc = defaultLocation
	end

	local file, errorString = io.open(path, "r")

	if not file then
		return {}
	else
		local contents = file:read("*a")
		local t = json.decode(contents)
		io.close(file)

		return t
	end
end

local function saveTable(t, path)
	local loc = location

	if not location then
		loc = defaultLocation
	end

	local file, errorString = io.open(path, "w")

	if not file then
		print("File error: " .. errorString)
		return false
	else
		file:write(json.encode(t))
		io.close(file)

		return true
	end
end

local function linuxDownloadPlugins(buildRevision, tmpDir, pluginDstDir, platform)
	if type(buildSettings) ~= 'table' then
		-- no build.settings file, so no plugins to download
		return nil
	end

	local collectorParams = { 
		pluginPlatform = 'linux',
		plugins = buildSettings.plugins or {},
		destinationDirectory = tmpDir,
		build = buildRevision,
		extractLocation = pluginDstDir,
		warn = log
	}
	return pluginCollector.collect(collectorParams)
end

-- "*" stands for any text and "?" for one character, as in the other packagers
local function getPatternFromWildcards(wildcards)
	local pattern = wildcards:gsub("[^%w*?]", "%%%0"):gsub("%*", ".*"):gsub("%?", ".")

	return "^" .. pattern .. "$"
end

-- The returned function takes a path inside the project
local function getExcludePredecate(isForScripts)
	local excludes = 
	{
		".*", -- hidden files/folders
		"*.lu", -- lu files
		"*.lua", -- lua files
		"build.settings", -- build.settings
		"*.storyboardc", -- storyboard assets
		"*.xcassets", -- xcode assets
		"AndroidResources", -- android resources
		"*.icns", -- icns files
		"*.ico", -- ico files
		"Icon.png", -- project icon
		"Icon-xxxhdpi.png", -- android icons
		"Icon-xxhdpi.png", -- android icons
		"Icon-xhdpi.png", -- android icons
		"Icon-hdpi.png", -- android icons
		"Icon-mdpi.png", -- android icons
		"Icon-ldpi.png", -- android icons
		"Banner-xhdpi.png", -- android tv banner
	}

	-- append 'all:' and 'linux:'
	if (buildSettings and buildSettings.excludeFiles) then
		if (buildSettings.excludeFiles.all) then
			-- append excludes from 'all:'
			local excl = buildSettings.excludeFiles.all

			for i = 1, #excl do	
				excludes[#excludes + 1] = excl[i]
			end
		end

		if (buildSettings.excludeFiles.linux) then
			-- append excludes from 'linux:'
			local excl = buildSettings.excludeFiles.linux

			for i = 1, #excl do	
				excludes[#excludes + 1] = excl[i]
			end
		end
	end

	for i = #excludes, 1, -1 do
		-- some projects have Lua patterns here
		if (not excludes[i]:find("%", 1, true) and not excludes[i]:find("%$$")) then
			excludes[i] = getPatternFromWildcards(excludes[i])
		end

		-- a pattern that covers the main script leaves out files that are in resource.car already
		if (isForScripts and (("main.lua"):find(excludes[i]) or ("main.lu"):find(excludes[i]))) then
			table.remove(excludes, i)
		end
	end

	return function(filePath)
		local fileName = filePath:match("[^/]*$")

		for i = 1, #excludes do
			if (filePath:find(excludes[i]) or fileName:find(excludes[i])) then
				return true
			end
		end
	
		return false
	end
end

local function deleteUnusedFiles(srcDir, excludePredicate)
	local paths = {srcDir}
	local count = 0
	local dirCount = 0
	local fileList = {}
	local directoryList = {}

	local function scanFoldersRecursively(event)
		if (#paths == 0) then
			paths = nil
			
			for i = 1, #fileList do
				local file = fileList[i]

				if (excludePredicate(file:sub(#srcDir + 2))) then
					local result, reason = os.remove(file)

					if (result) then
						--printf("removed file at  %s", file)
					else
						printf("! couldn't remove file at %s", file) 
					end
				end
			end

			for i = 1, #directoryList do
				local dir = directoryList[i]
				
				-- a parent folder can have been removed already
				if (excludePredicate(dir:sub(#srcDir + 2)) and lfs.attributes(dir, "mode")) then
					--printf("removing directory: %s", dir)
					removeDir(dir)
				end
			end

			fileList = nil
			directoryList = nil

			return
		end

		local fullPath = nil
		local attributes = nil

		for file in lfs.dir(paths[1]) do
			if (file ~= "." and file ~= "..") then
				fullPath = sFormat("%s/%s", paths[1], file)
				attributes = lfs.attributes(fullPath)

				if (attributes) then
					if (attributes.mode == "directory") then
						--print("file: " .. file .. " is directory")
						table.insert(paths, fullPath)
						dirCount = dirCount + 1
						directoryList[dirCount] = fullPath
					elseif (attributes.mode == "file") then
						count = count + 1
						fileList[count] = fullPath
					end
				end
			end
		end

		table.remove(paths, 1)
		scanFoldersRecursively()
	end

	scanFoldersRecursively()
end

local function getPathFromString(str)
	local pathIndexes = {}

	for i = 1, #str do
		if (str:sub(i, i) == dirSeparator) then
			pathIndexes[#pathIndexes + 1] = i
		end
	end

	return string.sub(str, 1, pathIndexes[#pathIndexes])
end

local function getLastPathComponent(str)
	local pathIndexes = {}

	for i = 1, #str do
		if (str:sub(i, i) == dirSeparator) then
			pathIndexes[#pathIndexes + 1] = i
		end
	end

	return string.sub(str, pathIndexes[#pathIndexes] + 1)
end

local function isScript(file)
	return file:match("%.lua$") ~= nil or file:match("%.lu$") ~= nil
end

local function isSharedLibrary(file)
	return file:match("%.so$") ~= nil or file:match("%.so%.[%d%.]+$") ~= nil
end

local function copyTree(srcFolder, dstFolder, shouldCopy)
	for file in lfs.dir(srcFolder) do
		if (file ~= "." and file ~= "..") then
			local src = pathJoin(srcFolder, file)
			local dst = pathJoin(dstFolder, file)

			if (isDir(src)) then
				copyTree(src, dst, shouldCopy)
			elseif (shouldCopy(file, dst)) then
				mkdirs(dstFolder)
				copyFile(src, dst)
			end
		end
	end
end

-- An unpacked plugin has its libraries in a folder per architecture or at the root, and its Lua files under
-- 'lua/lua_51' or at the root, where the plugin collector has already merged 'lua_51'.
local function copyPluginLibraries(pluginDir, arch, appFolder)
	local archDir = pathJoin(pluginDir, arch)

	if (isDir(archDir)) then
		copyDir(archDir, appFolder)
	end

	for file in lfs.dir(pluginDir) do
		local src = pathJoin(pluginDir, file)

		if (isFile(src) and isSharedLibrary(file)) then
			copyFile(src, pathJoin(appFolder, file))
		end
	end
end

local function copyPluginScripts(pluginDir, resourcesFolder)
	local luaDir = pathJoin(pluginDir, 'lua', 'lua_51')
	local nestedLuaDir = pathJoin(resourcesFolder, 'lua', 'lua_51') .. dirSeparator

	copyTree(pluginDir, resourcesFolder, function(file, dst)
		return isScript(file) and dst:sub(1, #nestedLuaDir) ~= nestedLuaDir
	end)

	if (isDir(luaDir)) then
		copyTree(luaDir, resourcesFolder, isScript)
	end
end

local function copyPluginAssets(pluginDir, resourcesFolder)
	-- a file of the project replaces the plugin's file at the same path
	local function isMissingAsset(file, dst)
		return not isScript(file) and not isFile(dst)
	end

	local assetDir = pathJoin(pluginDir, 'plugin')
	local luaDir = pathJoin(pluginDir, 'lua', 'lua_51')

	if (isDir(assetDir)) then
		copyTree(assetDir, pathJoin(resourcesFolder, 'plugin'), isMissingAsset)
	end

	if (isDir(luaDir)) then
		copyTree(luaDir, resourcesFolder, isMissingAsset)
	end
end

-- The program that shows web views, in the folder it needs beside it
local webViewProgram = "Solar2DWebView"
local webViewFolderName = "webview"
local webViewFunctions = { "newWebView", "showWebPopup" }

-- Leaves out comments and texts, except a text that is the name of a web view function, as in native["newWebView"].
local function getCodeOnly(source)
	local parts = {}
	local position = 1

	while true do
		local first = source:find("[%-%[\"']", position)

		if (not first) then
			break
		end

		local isComment = source:sub(first, first + 1) == "--"
		local start = isComment and first + 2 or first
		local quote = not isComment and source:match("^[\"']", first)
		local level = source:match("^%[(=*)%[", start)
		local textStart, textEnd, last

		if (quote) then
			textStart = first + 1
			last = source:find("[\\" .. quote .. "]", textStart)

			while last and source:sub(last, last) == "\\" do
				last = source:find("[\\" .. quote .. "]", last + 2)
			end

			textEnd = last and last - 1
		elseif (level) then
			textStart = start + #level + 2
			textEnd, last = source:find("]" .. level .. "]", textStart, true)
			textEnd = textEnd and textEnd - 1
		elseif (isComment) then
			last = source:find("\n", start, true)
		end

		if (quote or level or isComment) then
			local text = not isComment and source:sub(textStart, textEnd)
			local isFunctionName = false

			for i = 1, #webViewFunctions do
				isFunctionName = isFunctionName or text == webViewFunctions[i]
			end

			parts[#parts + 1] = source:sub(position, first - 1)
			parts[#parts + 1] = isComment and "\n" or isFunctionName and " " .. text .. " " or '""'
			position = (last or #source) + 1
		else
			parts[#parts + 1] = source:sub(position, first)
			position = first + 1
		end
	end

	parts[#parts + 1] = source:sub(position)
	return table.concat(parts)
end

-- True for a call of the function, and for native.<name> that is stored or passed on.
local function isFunctionUsed(code, name)
	local position = 1

	while true do
		local first, last = code:find("%f[%w_]" .. name .. "%f[^%w_]", position)

		if (not first) then
			return false
		end

		local before = code:sub(math.max(1, first - 100), first - 1)
		local isDefinition = before:find("%f[%w_]function%s[%w_%s%.:]*$") or code:find("^%s*%]?%s*=[^=]", last + 1)
		local isCall = code:find("^%s*%]?%s*[%({\"]", last + 1)
		local isOfNative = before:find("%f[%w_]native%s*[%.%[]%s*$")

		if (not isDefinition and (isCall or isOfNative)) then
			return true
		end

		position = last + 1
	end
end

-- Returns the path of a Lua file that uses web views, and the function it uses.
local function findWebViewUse(folder, isExcluded, parentPath)
	for file in lfs.dir(folder) do
		local fullPath = pathJoin(folder, file)
		local filePath = parentPath and parentPath .. "/" .. file or file

		if (file ~= "." and file ~= ".." and not (isExcluded and isExcluded(filePath))) then
			if (isDir(fullPath)) then
				local foundPath, name = findWebViewUse(fullPath, isExcluded, filePath)

				if (foundPath) then
					return foundPath, name
				end
			elseif (isScript(file)) then
				local script, message = io.open(fullPath, "rb")

				if (script) then
					local source = script:read("*a")
					script:close()

					local isCompiled = source:sub(1, 4) == "\27Lua"
					local code = nil

					for i = 1, #webViewFunctions do
						local name = webViewFunctions[i]

						if (isCompiled) then
							-- the names a compiled script uses are zero-terminated texts
							if (source:find(name .. "\0", 1, true)) then
								return filePath, name
							end
						elseif (source:find(name, 1, true)) then
							code = code or getCodeOnly(source)

							if (isFunctionUsed(code, name)) then
								return filePath, name
							end
						end
					end
				else
					printf("%s WARNING: failed to look for web views in a file: %s", linuxBuilderPrefx, message)
				end
			end
		end
	end
end

-- Returns whether the app gets the program that shows web views, and why.
local function needsWebViews(projectDir, pluginDir)
	local linuxSettings = type(buildSettings) == "table" and buildSettings.linux

	if (type(linuxSettings) == "table" and linuxSettings.webView ~= nil) then
		local isWanted = linuxSettings.webView and true or false
		return isWanted, sFormat("settings.linux.webView is %s in build.settings", tostring(isWanted))
	end

	local filePath, name = findWebViewUse(projectDir, getExcludePredecate(true))

	if (filePath) then
		return true, sFormat("%s uses native.%s", filePath, name)
	end

	filePath, name = findWebViewUse(pluginDir)

	if (filePath) then
		return true, sFormat("%s of a plugin uses native.%s", filePath, name)
	end

	return false, "no Lua file uses native." .. table.concat(webViewFunctions, " or native.")
end

-- Returns an error, or nil and a warning for an app whose web views will not show.
local function addWebViews(appFolder, args, isNeeded, reason)
	if (not isNeeded) then
		printf("%s web views are left out, because %s", linuxBuilderPrefx, reason)
		return
	end

	-- an app of that name has its program there, and the engine looks in both places
	local isNameTaken = args.applicationName == webViewFolderName
	local dstFolder = pathJoin(appFolder, isNameTaken and pathJoin("Resources", webViewFolderName) or webViewFolderName)

	if (not isFile(pathJoin(args.webViewFolder, webViewProgram))) then
		local warning = sFormat("WARNING: The web views of this app will not show. It needs them, because %s, but there is no %s in '%s'. Copy the folder 'Resources/webview' of a Solar2D Simulator for Linux to '%s'.",
			reason, webViewProgram, args.webViewFolder, dstFolder)
		log(linuxBuilderPrefx .. " " .. warning)
		return nil, warning
	end

	mkdirs(dstFolder)
	local ret = copyDir(args.webViewFolder, dstFolder)

	if (ret ~= 0) then
		return sFormat("%s Failed to copy %s to %s", linuxBuilderPrefx, args.webViewFolder, dstFolder)
	end

	printf("%s web views are included, because %s", linuxBuilderPrefx, reason)
end

local function makeApp(arch, linuxAppFolder, template, args, templateName)
	-- sanity check
	local archivesize = lfs.attributes(template, "size")
	local templatePath = getPathFromString(template)

	if (archivesize == nil or archivesize == 0) then
		return sFormat('%s failed to open template: %s', linuxBuilderPrefx, template)
	end
	
	local ret = extractTar(template, linuxAppFolder)

	if (ret ~= 0) then
		return sFormat('%s failed to unpack template %s to %s - error: %s', linuxBuilderPrefx, template, linuxAppFolder, ret)
	end

	printf('%s extractTar %s to %s', linuxBuilderPrefx, template, linuxAppFolder)

	-- copy binary
	local binaryPath = pathJoin(linuxAppFolder, "Solar2D")
	printf("%s Renaming binary to %s", linuxBuilderPrefx, args.applicationName)
	os.rename(binaryPath, sFormat("%s/%s", linuxAppFolder , args.applicationName))

	-- gather files into appFolder/Resources
	local resourcesFolder = pathJoin(linuxAppFolder, "Resources")
	mkdirs(resourcesFolder)

	local pluginDownloadDir = pathJoin(args.tmpDir, "pluginDownloadDir")
	local pluginExtractDir = pathJoin(args.tmpDir, "Plugins")
	copyPluginLibraries(pluginExtractDir, arch, linuxAppFolder)
	copyPluginScripts(pluginExtractDir, resourcesFolder)

	ret = copyDir(args.srcDir, resourcesFolder)
	if (ret ~= 0) then
		return sFormat("%s Failed to copy %s to %s", linuxBuilderPrefx, args.srcDir, resourcesFolder)
	end
	printf("%s Copied app files from %s to %s", linuxBuilderPrefx, args.srcDir, resourcesFolder)

	-- compile .lua
	local rc = compileScriptsAndMakeCAR(args.linuxParams, resourcesFolder, resourcesFolder, resourcesFolder)

	if (not rc) then
		return sFormat("%s failed to create resource.car file", linuxBuilderPrefx)
	end
	printf("%s created resource.car", linuxBuilderPrefx)

	-- copy default font
	local defaultFontPath = sFormat("%s/%s", templatePath, "FreeSans.ttf")
	copyFile(defaultFontPath, pathJoin(resourcesFolder, "FreeSans.ttf"))

	-- copy standard resources
	if (args.useWidgetResources) then
		for file in lfs.dir(templatePath) do
			if (file ~= "." and file ~= "..") then
				if (file:find("widget_")) then
					copyFile(pathJoin(templatePath, file), pathJoin(resourcesFolder, file))
				end
			end
		end
		printf("%s copied widget resources", linuxBuilderPrefx)
	end

	-- delete unused files
	deleteUnusedFiles(resourcesFolder, getExcludePredecate())

	-- after the excludes, which are the project's and do not apply to plugins
	copyPluginAssets(pluginExtractDir, resourcesFolder)

	-- the value of system.getInfo("appVersionString")
	local versionFile, versionError = io.open(pathJoin(resourcesFolder, "app.version"), "wb")

	if (not versionFile) then
		return sFormat("%s failed to write the version file: %s", linuxBuilderPrefx, versionError)
	end

	versionFile:write(args.versionName or "", "\n")
	versionFile:close()

	local isWebViewNeeded, webViewReason = needsWebViews(args.srcDir, pluginExtractDir)
	local webViewError, webViewWarning = addWebViews(linuxAppFolder, args, isWebViewNeeded, webViewReason)

	if (webViewError) then
		return webViewError
	end

	-- remove plugin dirs
	removeDir(pluginDownloadDir)
	removeDir(pluginExtractDir)

	-- remove empty folders
--fixme	os.execute(sFormat('find "%s" -type d -empty -delete', linuxAppFolder))

	return nil, webViewWarning
end

-- global script to call from C++, returns an error, or nil and a warning about the app that was built
function linuxPackageApp(args)
	debugBuildProcess = tonumber(args.debugBuildProcess) or 0

	if not args.onlyGetPlugins then
		log('Linux app builder started')
	end

	log3(json.prettify(args))

	local template = args.templateLocation
	if template == nil and args.onlyGetPlugins == false then
			return 'No templateLocation'
	end

	-- read settings
	local buildSettingsFile = pathJoin(args.srcDir, 'build.settings')
	local oldSettings = _G['settings']
	_G['settings'] = nil
	pcall( function() dofile(buildSettingsFile) end	)
	buildSettings = _G['settings']
	_G['settings'] = oldSettings

	local success = false;

		-- dowmload plugins
	local pluginsFolder = pathJoin(args.tmpDir, "Plugins")
	mkdirs(pluginsFolder)
	local pluginDownloadDir = pathJoin(args.tmpDir, "pluginDownloadDir")
	mkdirs(pluginDownloadDir)
	local msg = nil

	-- CoronaBuilder has already downloaded and unpacked the plugins
	if not args.pluginsDownloaded then
		msg = linuxDownloadPlugins(args.buildRevision, pluginDownloadDir, pluginsFolder)
	end

	if type(msg) == 'string' then
		return msg
	end

	if (args.onlyGetPlugins) then

		local simulatorPluginsFolder = pathJoin(os.getenv("HOME"), ".Solar2D", "Plugins")
		local binPlugnDir = pathJoin(pluginsFolder, 'x86-64')
		local luaPluginDir = pathJoin(pluginsFolder, 'lua', 'lua_51')

		if (isDir(binPlugnDir)) then
			copyDir(binPlugnDir, simulatorPluginsFolder)
		end
		if (isDir(luaPluginDir)) then
			copyDir(luaPluginDir, simulatorPluginsFolder)
		end

		return msg
	else 
		local startTime = os.time()

		-- create app folder
		local linuxAppFolder = pathJoin(args.dstDir, args.applicationName) .. '.Linux'
		if isDir(linuxAppFolder) then
			if isInFolder(args.srcDir, linuxAppFolder) then
				return sFormat("%s The build would delete the project, because the project is in the folder that the app is built to:\n   %s\nPlease choose another destination directory or another application name.", linuxBuilderPrefx, linuxAppFolder)
			end

			removeDir(linuxAppFolder)
			log("Deleting existing directory " .. linuxAppFolder)
		end

		mkdirs(linuxAppFolder)
		printf("%s App folder %s", linuxBuilderPrefx, linuxAppFolder)

		local templateFilename = getLastPathComponent(template);
		log3('templateFilename: ' .. templateFilename)

		local rc, warning = makeApp('x86-64', linuxAppFolder, template, args, templateFilename:sub(1, templateFilename:len() - 4))

		if (rc ~= nil) then
			return rc
		end
		printf("%s build finished in %s seconds", linuxBuilderPrefx, os.difftime(os.time(), startTime))
		log('Linux builder ended')
		return nil, warning
	end
end
