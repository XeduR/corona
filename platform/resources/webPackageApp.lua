------------------------------------------------------------------------------
--
-- This file is part of the Corona game engine.
-- For overview and more information on licensing please refer to README.md 
-- Home page: https://github.com/coronalabs/corona
-- Contact: support@coronalabs.com
--
------------------------------------------------------------------------------


processExecute = processExecute or os.execute

local lfs = require "lfs"
local json = require "json"
local http = require( "socket.http" )
local debugBuildProcess = 0

local dirSeparator = package.config:sub(1,1)
local windows = (dirSeparator == '\\')
local buildSettings = nil		-- build.settings

local webappFolder
local args  -- args from C++ builder

local function log(...)
	myprint(...)
end

local function log3(...)
	if debugBuildProcess >= 3 then
		myprint(...)
	end
end

local function quoteString( str )
	str = str:gsub('\\', '\\\\')
	str = str:gsub('"', '\\"')
	return "\"" .. str .. "\""
end

function dir_exists(path)
    local cd = lfs.currentdir()
    local is = lfs.chdir(path) and true or false
    lfs.chdir(cd)
    return is
end

function file_exists(name)
   local f = io.open(name,"r")
   if f~=nil then io.close(f) return true else return false end
end

function globToPattern(g)
  local p = "^"  -- pattern being built
  local i = 0    -- index in g
  local c        -- char at index i in g.

  -- unescape glob char
  local function unescape()
    if c == '\\' then
      i = i + 1; c = g:sub(i,i)
      if c == '' then
        p = '[^]'
        return false
      end
    end
    return true
  end

  -- escape pattern char
  local function escape(c)
    return c:match("^%w$") and c or '%' .. c
  end

  -- Convert tokens at end of charset.
  local function charset_end()
    while 1 do
      if c == '' then
        p = '[^]'
        return false
      elseif c == ']' then
        p = p .. ']'
        break
      else
        if not unescape() then break end
        local c1 = c
        i = i + 1; c = g:sub(i,i)
        if c == '' then
          p = '[^]'
          return false
        elseif c == '-' then
          i = i + 1; c = g:sub(i,i)
          if c == '' then
            p = '[^]'
            return false
          elseif c == ']' then
            p = p .. escape(c1) .. '%-]'
            break
          else
            if not unescape() then break end
            p = p .. escape(c1) .. '-' .. escape(c)
          end
        elseif c == ']' then
          p = p .. escape(c1) .. ']'
          break
        else
          p = p .. escape(c1)
          i = i - 1 -- put back
        end
      end
      i = i + 1; c = g:sub(i,i)
    end
    return true
  end

  -- Convert tokens in charset.
  local function charset()
    i = i + 1; c = g:sub(i,i)
    if c == '' or c == ']' then
      p = '[^]'
      return false
    elseif c == '^' or c == '!' then
      i = i + 1; c = g:sub(i,i)
      if c == ']' then
        -- ignored
      else
        p = p .. '[^'
        if not charset_end() then return false end
      end
    else
      p = p .. '['
      if not charset_end() then return false end
    end
    return true
  end

  -- Convert tokens.
  while 1 do
    i = i + 1; c = g:sub(i,i)
    if c == '' then
      p = p .. '$'
      break
    elseif c == '?' then
      p = p .. '.'
    elseif c == '*' then
      p = p .. '.*'
    elseif c == '[' then
      if not charset() then break end
    elseif c == '\\' then
      i = i + 1; c = g:sub(i,i)
      if c == '' then
        p = p .. '\\$'
        break
      end
      p = p .. escape(c)
    else
      p = p .. escape(c)
    end
  end
  return p
end

local function pathJoin(p1, p2, ... )
	local res
	local p1s = p1:sub(-1) == dirSeparator
	local p2s = p2:sub(1, 1) == dirSeparator
	if p1s and p2s then
		res = p1:sub(1,-2) .. p2
	elseif p1s or p2s then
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

local function copyFile(src, dst)
	local fi = io.open(src, "rb")
	if (fi) then
		local buf = fi:read("*a")
		fi:close()
		fi = io.open(dst, "wb")
		if (fi) then
			fi:write(buf)
			fi:close()
			return true;
		end
		return false;
	end
	return false;
end

local function copyDir( src, dst )
	if windows then
		local cmd = 'robocopy "' .. src .. '" ' .. '"' .. dst.. '" /e 2> nul'
		-- robocopy failed when exit code is > 7... Windows  ¯\_(ツ)_/¯ 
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

local function webDownloadPlugins(buildRevision, tmpDir, pluginDstDir)
	if type(buildSettings) ~= 'table' then
		-- no build.settings file, so no plugins to download
		return nil
	end

	local collectorParams = { 
		pluginPlatform = 'web',
		plugins = buildSettings.plugins or {},
		destinationDirectory = tmpDir,
		build = buildRevision,
		extractLocation = pluginDstDir,
	}
	
	local pluginCollector = require "CoronaBuilderPluginCollector"
	return pluginCollector.collect(collectorParams)
end

local function getExcludePredecate()
	local excludes = {
			"*.config",
			"*.lu",
			"*.lua",
			"*.bak",
			"*.orig",
			"*.swp",
			"*.DS_Store",
			"*.apk",
			"*.obb",
			"*.obj",
			"*.o",
			"*.lnk",
			"*.class",
			"*.log",
			".*",
			"build.properties",
		}

		-- append 'all:' and 'web:'
		if buildSettings and buildSettings.excludeFiles then
			if buildSettings.excludeFiles.all then
				-- append excludes from 'all:'
				local excl = buildSettings.excludeFiles.all		
				for i = 1, #excl do	
					excludes[#excludes + 1] = excl[i]
				end
			end
			if buildSettings.excludeFiles.web then
				-- append excludes from 'web:'
				local excl = buildSettings.excludeFiles.web
				for i = 1, #excl do	
					excludes[#excludes + 1] = excl[i]
				end
			end
		end

		-- glob ==> regexp
		for i = 1, #excludes do
			excludes[i] = globToPattern(excludes[i])
		end

		for i = 1, #excludes do
			log3('Exclude rule: ', excludes[i])
		end

		return

		function(fileName)
			for i = 1, #excludes do
				local rc = fileName:find(excludes[i])
				if rc ~= nil then
					return false
				end
			end
			return true
		end
end

-- copy all assets except .lua, .lu files into .data
local function pullDir(srcDir, dstDir, dataFiles, folders, out, excludePredicate)
	log3('Pulling assets from ' .. srcDir .. ' to ' .. dstDir)
	for file in lfs.dir(srcDir) do
		local xf = dstDir .. file
		xf = xf:sub(2)
		local f = pathJoin(srcDir, file)
		if excludePredicate(xf) and excludePredicate(file) then
			local attr = lfs.attributes (f)
			if attr.mode == "directory" then

				-- keep, it will be used later to generate .js
				folders[#folders+1] = { parent=dstDir , name=file };

				pullDir( pathJoin(srcDir, file), dstDir..file..'/', dataFiles, folders, out, excludePredicate)
			else
       	-- append the file to out
       	local fi = io.open(f, 'rb')
				if (fi) then
					 local block = 1024000			-- block size, 1mb
						while true do
							local bytes = fi:read(block)
							if not bytes then break end
							out:write(bytes)
						end
					fi:close()

					-- keep, it will be used later to generate .js
					dataFiles[#dataFiles+1] = { name=dstDir..file, size=attr.size };
					log3('Added ' .. f .. ' into .data')
				else
					log('Failed to add ' .. f .. ' into .data')
				end
			end
		else
			log3('Excluded ' .. f)
    end
	end
end

function GetFileName(url)
  return url:match("^.+/(.+)$")
end

function GetFileExtension(url)
  return url:match("^.+(%..+)$")
end

--
-- Native web plugins: link each plugin's static libraries into the engine's wasm
--

-- Raised whenever a change to this script alters the link command, so results linked by an older script are not reused.
local relinkKeyVersion = 1

local emscriptenDownloadBase = "https://storage.googleapis.com/webassembly/emscripten-releases-builds/"

-- Each range is held in memory once while it is appended to the partial file.
local downloadChunkBytes = 16 * 1024 * 1024

-- The managed Emscripten toolchains, by Emscripten version and host. Emscripten's release storage publishes no hashes,
-- so sha256 records each file as it was when this table was written. top is the archive's top folder, renamed to folder.
local emscriptenDownloads = {
	["2.0.34"] = {
		["windows-x64"] = {
			{ name = "Emscripten", path = "win/d8fc1b92dbc0ce8d740a7adb937c5137ba4755e0/wasm-binaries.zip", bytes = 465483445, unpackedBytes = 1213339717, sha256 = "8167a44bb895a0fdc153836bed91bf387be57f2dc1b8f103bf70e68923b61d39", format = "zip", top = "install", folder = "upstream" },
			{ name = "Node.js", path = "deps/node-v22.16.0-win-x64.zip", bytes = 37497627, unpackedBytes = 98429225, sha256 = "c2d6eb9645ffaa3d95665a3cfad49ab206e3cac26099ec23f5d17738abd01c40", format = "zip", top = "node-v22.16.0-win-x64", folder = "node" },
			{ name = "Python", path = "deps/python-3.13.3-0-win-amd64.zip", bytes = 29736374, unpackedBytes = 74249666, sha256 = "6fe7a540c6b8b185780467cf7495e884ee62316ec4abb19e1c735b8a77c62465", format = "zip", folder = "python" },
		},

		["macos-x86_64"] = {
			{ name = "Emscripten", path = "mac/d8fc1b92dbc0ce8d740a7adb937c5137ba4755e0/wasm-binaries.tbz2", bytes = 170614948, unpackedBytes = 599746531, sha256 = "975ae11000100362baf19d161fec04d82e1f7c9fb7d43c43864ddd65a47f1780", format = "tbz2", top = "install", folder = "upstream" },
			{ name = "Node.js", path = "deps/node-v22.16.0-darwin-x64.tar.gz", bytes = 49423532, unpackedBytes = 178095092, sha256 = "838d400f7e66c804e5d11e2ecb61d6e9e878611146baff69d6a2def3cc23f4ac", format = "tgz", top = "node-v22.16.0-darwin-x64", folder = "node" },
			{ name = "Python", path = "deps/python-3.13.3-0-macos-x86_64.tar.gz", bytes = 43704726, unpackedBytes = 124376337, sha256 = "d3f30e1b78354d6f74fae951175dc2bd22b386aafeab13edd6ac7c9613b0d33c", format = "tgz", top = "python-3.13.3-0", folder = "python" },
		},

		["macos-arm64"] = {
			{ name = "Emscripten", path = "mac/d8fc1b92dbc0ce8d740a7adb937c5137ba4755e0/wasm-binaries-arm64.tbz2", bytes = 165909157, unpackedBytes = 590876571, sha256 = "d20afbf5a5ed9290c4387478f91b4f2d6cd4afa62de6529d5bd7657d38b975ee", format = "tbz2", top = "install", folder = "upstream" },
			{ name = "Node.js", path = "deps/node-v22.16.0-darwin-arm64.tar.gz", bytes = 47716750, unpackedBytes = 174985431, sha256 = "1d7f34ec4c03e12d8b33481e5c4560432d7dc31a0ef3ff5a4d9a8ada7cf6ecc9", format = "tgz", top = "node-v22.16.0-darwin-arm64", folder = "node" },
			{ name = "Python", path = "deps/python-3.13.3-0-macos-arm64.tar.gz", bytes = 44280478, unpackedBytes = 122898014, sha256 = "2b0899d7ade9463b0c909ef23aeea27546a4f412637998d817a49718bc2bac19", format = "tgz", top = "python-3.13.3-0", folder = "python" },
		},

		-- Linux uses the system's python3, as the emsdk does.
		["linux-x64"] = {
			{ name = "Emscripten", path = "linux/d8fc1b92dbc0ce8d740a7adb937c5137ba4755e0/wasm-binaries.tbz2", bytes = 177751125, unpackedBytes = 645144389, sha256 = "a6304e3a52c172eb178c6f9817d74aa3ee411e97ef00bcae0884377799c49954", format = "tbz2", top = "install", folder = "upstream" },
			{ name = "Node.js", path = "deps/node-v22.16.0-linux-x64.tar.xz", bytes = 30425588, unpackedBytes = 185991341, sha256 = "f4cb75bb036f0d0eddf6b79d9596df1aaab9ddccd6a20bf489be5abe9467e84e", format = "txz", top = "node-v22.16.0-linux-x64", folder = "node" },
		},
	},
}

local tarDecompressFlags = { tbz2 = "j", tgz = "z", txz = "J" }

-- Linked results kept in the cache; older ones are deleted after each link.
local maxCachedLinks = 10

-- Seconds after which a link cache folder still under its temporary name counts as left by a stopped build and is deleted.
local partialLinkMaxAge = 3600

local function hostOS()
	if windows then
		return "windows"
	end

	if lfs.attributes( "/System/Library/CoreServices/SystemVersion.plist", "mode" ) == "file" then
		return "macos"
	end

	return "linux"
end

-- Quotes one argument for cmd.exe on Windows and for sh elsewhere.
local function shellQuote( text )
	if windows then
		return '"' .. text .. '"'
	end

	local escaped = text:gsub( "'", "'\\''" )
	return "'" .. escaped .. "'"
end

-- Runs a command line with its output redirected to a file, and returns the exit status and the output.
-- The macOS Simulator's processExecute returns 0 without running anything, so it is used on Windows only.
local function runProgram( command, workingDir )
	if workingDir then
		-- The group keeps a command made of several statements from running when the folder change fails.
		if windows then
			command = "cd /d " .. shellQuote( workingDir ) .. " && ( " .. command .. " )"
		else
			command = "cd " .. shellQuote( workingDir ) .. " && ( " .. command .. " )"
		end
	end

	local outputFile = pathJoin( args.tmpDir, "programOutput.txt" )
	local fullCommand = "( " .. command .. " ) > " .. shellQuote( outputFile ) .. " 2>&1"

	local status
	if windows then
		-- processExecute returns 0 for every program that ran, whatever its exit status, so a failure creates this file.
		local failedFile = pathJoin( args.tmpDir, "programFailed.txt" )
		os.remove( failedFile )

		processExecute( '"' .. fullCommand .. " || type nul > " .. shellQuote( failedFile ) .. '"' )
		status = 0
		if lfs.attributes( failedFile, "mode" ) then
			status = 1
			os.remove( failedFile )
		end
	else
		status = os.execute( fullCommand )
	end

	local output = ""
	local file = io.open( outputFile, "rb" )
	if file then
		output = file:read( "*a" ) or ""
		file:close()
	end
	os.remove( outputFile )

	return status, output
end

local function lastLines( text, count )
	local lines = {}
	for line in text:gmatch( "[^\r\n]+" ) do
		lines[#lines + 1] = line
	end

	return table.concat( lines, "\n", math.max( 1, #lines - count + 1 ), #lines )
end

local function isNonEmptyFile( file )
	local size = lfs.attributes( file, "size" )
	return lfs.attributes( file, "mode" ) == "file" and size ~= nil and size > 0
end

local function writeFile( file, text )
	local out = io.open( file, "wb" )
	if out == nil then
		return false
	end

	out:write( text )
	out:close()
	return true
end

-- Creates a folder together with every missing folder above it.
local function makeFolders( folder )
	local current = ""
	for part, separator in folder:gmatch( "([^/\\]*)([/\\]?)" ) do
		current = current .. part .. separator
		if part ~= "" and lfs.attributes( current, "mode" ) == nil then
			lfs.mkdir( current )
		end
	end

	return lfs.attributes( folder, "mode" ) == "directory"
end

local function hashFile( file )
	local system = hostOS()
	local command
	if system == "windows" then
		command = "certutil -hashfile " .. shellQuote( file ) .. " SHA256"
	elseif system == "macos" then
		command = "/usr/bin/shasum -a 256 " .. shellQuote( file )
	else
		command = "sha256sum " .. shellQuote( file )
	end

	local status, output = runProgram( command )
	if status == 0 then
		-- certutil of older Windows versions prints the hash as hexadecimal pairs separated by spaces.
		local digits = output:gsub( " ", "" )
		for run in digits:gmatch( "%x+" ) do
			if #run == 64 then
				return run:lower()
			end
		end
	end

	return nil, "Hashing " .. file .. " failed: " .. lastLines( output, 1 )
end

-- The Windows packager passes these variables in UTF-8, which io and lfs take there, while os.getenv returns the ANSI code page.
local function environmentVariable( name )
	if args.environment then
		return args.environment[name]
	end
	return os.getenv( name )
end

local function dataFolder()
	local system = hostOS()
	if system == "windows" then
		local localAppData = environmentVariable( "LOCALAPPDATA" )
		if localAppData and localAppData ~= "" then
			return pathJoin( localAppData, "Solar2D" )
		end
		return nil
	end

	local home = os.getenv( "HOME" )
	if home == nil or home == "" then
		return nil
	end

	if system == "macos" then
		return pathJoin( home, "Library", "Application Support", "Solar2D" )
	end

	return pathJoin( home, ".Solar2D" )
end

-- Runs a Lua data file, such as a plugin's metadata.lua, in an empty environment and returns its value.
local function loadDataFile( file )
	local chunk, message = loadfile( file )
	if not chunk then
		return nil, message
	end

	setfenv( chunk, {} )
	local ok, result = pcall( chunk )
	if not ok then
		return nil, tostring( result )
	end

	return result
end

-- An emsdk install writes "2.0.34" and a release archive 2.0.34-git; both name the same build.
local function normalizeEmscriptenVersion( text )
	local version = text:match( "^%s*(.-)%s*$" )
	version = version:match( '^"(.*)"$' ) or version
	version = version:gsub( "%-git$", "" )
	return version
end

-- emcc splits a response file with Python's shlex, which inside double quotes takes \ and " escaped.
local function responseFilePath( file )
	if windows then
		file = file:gsub( "\\", "/" )
	end

	file = file:gsub( '[\\"]', "\\%0" )
	return '"' .. file .. '"'
end

local function pluginNames( plugins )
	local names = {}
	for i = 1, #plugins do
		names[#names + 1] = plugins[i].name
	end

	return table.concat( names, ", " )
end

-- The command forms CoronaBuilderPluginCollector.lua uses to unpack a plugin's data.tgz.
local function extractPluginArchive( archive, destination, member )
	local command
	if windows then
		command = '"%CORONA_PATH%\\7za.exe" x ' .. shellQuote( archive ) .. ' -so 2> nul | "%CORONA_PATH%\\7za.exe" x -aoa -si -ttar -o' .. shellQuote( destination )
	else
		command = "/usr/bin/tar -xzf " .. shellQuote( archive ) .. " -C " .. shellQuote( destination )
	end

	if member then
		command = command .. " " .. member
	end

	return runProgram( command )
end

local function findNativeWebPlugins( pluginDownloadDir, nativeDir )
	local plugins = {}
	if lfs.attributes( pluginDownloadDir, "mode" ) ~= "directory" then
		return plugins
	end

	local names = {}
	for name in lfs.dir( pluginDownloadDir ) do
		if name ~= "." and name ~= ".." and lfs.attributes( pathJoin( pluginDownloadDir, name, "data.tgz" ), "mode" ) == "file" then
			names[#names + 1] = name
		end
	end
	table.sort( names )

	for i = 1, #names do
		local name = names[i]
		local archive = pathJoin( pluginDownloadDir, name, "data.tgz" )
		local folder = pathJoin( nativeDir, name )
		if not makeFolders( folder ) then
			return nil, "Failed to create " .. folder
		end

		extractPluginArchive( archive, folder, "metadata.lua" )

		local metadataFile = pathJoin( folder, "metadata.lua" )
		if file_exists( metadataFile ) then
			local metadata, message = loadDataFile( metadataFile )

			if message then
				log( name .. ": metadata.lua of the web package failed to load, not linked: " .. message )

			elseif type( metadata ) == "table" and type( metadata.plugin ) == "table" and metadata.plugin.format == "a" then
				if metadata.plugin.emscripten == nil then
					log( name .. ": web package has no Emscripten version, not linked" )
				else
					plugins[#plugins + 1] = {
						name = name,
						archive = archive,
						folder = folder,
						metadata = metadata.plugin,
						emscripten = tostring( metadata.plugin.emscripten ),
					}
				end
			end
		end
	end

	return plugins
end

local function validatePlugin( plugin )
	local status, output = extractPluginArchive( plugin.archive, plugin.folder )
	if status ~= 0 then
		return "Unpacking " .. plugin.archive .. " failed: " .. lastLines( output, 1 )
	end

	local libraries = {}
	for file in lfs.dir( plugin.folder ) do
		if file:match( "%.a$" ) and lfs.attributes( pathJoin( plugin.folder, file ), "mode" ) == "file" then
			libraries[#libraries + 1] = file
		end
	end
	table.sort( libraries )

	if #libraries == 0 then
		return "The web package of plugin " .. plugin.name .. " holds no static library (.a file)."
	end
	plugin.libraries = libraries

	-- The names go into the link command line.
	local exportedFunctions = plugin.metadata.exportedFunctions
	local exportsValid = type( exportedFunctions ) == "table" and #exportedFunctions > 0
	if exportsValid then
		for i = 1, #exportedFunctions do
			local functionName = exportedFunctions[i]
			if type( functionName ) ~= "string" or not functionName:match( "^_[%a_][%w_]*$" ) then
				exportsValid = false
			end
		end
	end

	if not exportsValid then
		return "The web package of plugin " .. plugin.name .. " has no valid exportedFunctions list in metadata.lua."
	end
	plugin.exportedFunctions = exportedFunctions

	local jsLibraries = plugin.metadata.jsLibraries or {}
	if type( jsLibraries ) ~= "table" then
		return "The web package of plugin " .. plugin.name .. " lists the JavaScript library " .. tostring( jsLibraries ) .. ", which it does not hold."
	end

	for i = 1, #jsLibraries do
		local file = jsLibraries[i]
		if type( file ) ~= "string" or file == "" or file:find( "[/\\]" ) or lfs.attributes( pathJoin( plugin.folder, file ), "mode" ) ~= "file" then
			return "The web package of plugin " .. plugin.name .. " lists the JavaScript library " .. tostring( file ) .. ", which it does not hold."
		end
	end
	plugin.jsLibraries = jsLibraries

	return nil
end

local function kitList( value )
	if type( value ) == "table" then
		return value
	end

	return {}
end

local function readLinkKit( template, binFolder, plugins )
	local kit = loadDataFile( pathJoin( binFolder, "linkkit.lua" ) )
	if type( kit ) ~= "table" then
		return nil, "Plugin " .. pluginNames( plugins ) .. " needs a web template with a link kit. " .. template .. " has none."
	end

	if ( tonumber( kit.version ) or 0 ) > 1 then
		return nil, "The web template's link kit has format " .. tostring( kit.version ) .. ". This build of Solar2D reads format 1."
	end

	local kitVersion = normalizeEmscriptenVersion( tostring( kit.emscripten ) )
	for i = 1, #plugins do
		local plugin = plugins[i]
		if normalizeEmscriptenVersion( plugin.emscripten ) ~= kitVersion then
			return nil, "Plugin " .. plugin.name .. " was built with Emscripten " .. plugin.emscripten .. ". This web template links with Emscripten " .. tostring( kit.emscripten ) .. "."
		end
	end

	kit.libraries = kitList( kit.libraries )
	kit.jsLibraries = kitList( kit.jsLibraries )
	kit.cacheFiles = kitList( kit.cacheFiles )

	local files = {}
	for i = 1, #kit.libraries do
		files[#files + 1] = kit.libraries[i]
	end

	for i = 1, #kit.jsLibraries do
		files[#files + 1] = kit.jsLibraries[i]
	end

	files[#files + 1] = tostring( kit.linkArguments )

	for i = 1, #kit.cacheFiles do
		files[#files + 1] = "cache/" .. kit.cacheFiles[i]
	end

	for i = 1, #files do
		if lfs.attributes( pathJoin( binFolder, files[i] ), "mode" ) ~= "file" then
			return nil, "The web template's link kit lacks " .. files[i] .. "."
		end
	end

	kit.emscriptenVersion = kitVersion
	return kit
end

local function hostKey()
	local system = hostOS()
	if system == "windows" then
		return "windows-x64"
	end

	if system == "macos" then
		-- Only the arm64 kernel has hw.optional.arm64, so it names the machine also for a Simulator running under Rosetta.
		local status, output = runProgram( "/usr/sbin/sysctl -n hw.optional.arm64" )
		if status == 0 and output:match( "^%s*1" ) then
			return "macos-arm64"
		end
		return "macos-x86_64"
	end

	local _, output = runProgram( "uname -m" )
	local machine = output:match( "^%s*(%S+)" ) or ""
	if machine == "x86_64" then
		return "linux-x64"
	end
	return "linux-" .. machine
end

local function emscriptenRoot()
	local root = environmentVariable( "SOLAR2D_EMSCRIPTEN_DIR" )
	if root and root ~= "" then
		return root
	end

	local dataDir = dataFolder()
	if dataDir then
		return pathJoin( dataDir, "Emscripten" )
	end
	return nil
end

local function nativePath( path )
	if windows then
		return ( path:gsub( "/", "\\" ) )
	end
	return path
end

local function megabytes( bytes )
	return string.format( "%d MB", math.floor( bytes / 1000000 + 0.5 ) )
end

local function appendFile( source, destination )
	local input = io.open( source, "rb" )
	if input == nil then
		return false
	end
	local data = input:read( "*a" ) or ""
	input:close()

	local output = io.open( destination, "ab" )
	if output == nil then
		return false
	end
	local written = output:write( data )
	local closed = output:close()
	return written ~= nil and closed ~= nil
end

local function archiveFileName( entry )
	return entry.path:match( "([^/]+)$" )
end

-- emcc lets the variable EM_<key> override each of these keys of its config file (tools/config.py of Emscripten 2.0.34).
local emscriptenConfigKeys = {
	"NODE_JS", "BINARYEN_ROOT", "SPIDERMONKEY_ENGINE", "V8_ENGINE", "LLVM_ROOT", "LLVM_ADD_VERSION", "CLANG_ADD_VERSION",
	"CLOSURE_COMPILER", "JAVA", "JS_ENGINE", "JS_ENGINES", "WASMER", "WASMTIME", "WASM_ENGINES", "FROZEN_CACHE", "CACHE",
	"PORTS", "COMPILER_WRAPPER",
}

-- emcc reads its response and config files in Python's default encoding, the ANSI code page on Windows; the script writes UTF-8.
local pythonUTF8 = 'set "PYTHONUTF8=1" & '

local function managedCommand( toolchainFolder )
	local system = hostOS()
	local python
	if system == "windows" then
		python = shellQuote( pathJoin( toolchainFolder, "python", "python.exe" ) )
	elseif system == "macos" then
		python = shellQuote( pathJoin( toolchainFolder, "python", "bin", "python3" ) )
	else
		python = "python3"
	end

	-- --em-config takes precedence over EM_CONFIG and every config file emcc would otherwise find, and the EM_<key>
	-- variables are removed for emcc alone, so an environment set up for another emsdk cannot redirect the link.
	local clearVariables
	if system == "windows" then
		-- & runs each statement whatever the status of the one before; set documents none for a variable that is not defined.
		local statements = {}
		for i = 1, #emscriptenConfigKeys do
			statements[i] = 'set "EM_' .. emscriptenConfigKeys[i] .. '="'
		end
		clearVariables = table.concat( statements, " & " ) .. " & " .. pythonUTF8
	else
		clearVariables = "unset EM_" .. table.concat( emscriptenConfigKeys, " EM_" ) .. " && "
	end

	return clearVariables .. python .. " " .. shellQuote( pathJoin( toolchainFolder, "upstream", "emscripten", "emcc.py" ) ) .. " --em-config " .. shellQuote( pathJoin( toolchainFolder, ".emscripten" ) )
end

local function writeEmscriptenConfig( configFile, toolchainFolder )
	local function configPath( ... )
		local path = pathJoin( toolchainFolder, ... ):gsub( "\\", "/" ):gsub( "'", "\\'" )
		return "'" .. path .. "'"
	end

	local node = windows and configPath( "node", "bin", "node.exe" ) or configPath( "node", "bin", "node" )
	local lines = {
		"NODE_JS = " .. node,
		"LLVM_ROOT = " .. configPath( "upstream", "bin" ),
		"BINARYEN_ROOT = " .. configPath( "upstream" ),
		-- emcc then never checks or rebuilds the cache shipped in the release archive, which would need the network.
		"FROZEN_CACHE = True",
	}

	return writeFile( configFile, table.concat( lines, "\n" ) .. "\n" )
end

-- Downloads one archive in ranges into <archive>.part, which a later build continues, and returns the checked archive.
local function downloadArchive( version, entry, partialFolder, progress )
	local name = archiveFileName( entry )
	local archive = pathJoin( partialFolder, name )
	if lfs.attributes( archive, "mode" ) == "file" then
		return archive
	end

	local partFile = archive .. ".part"
	local chunkFile = archive .. ".chunk"
	local url = emscriptenDownloadBase .. entry.path
	local received = lfs.attributes( partFile, "size" ) or 0
	if received > 0 then
		progress( received )
	end

	while received < entry.bytes do
		local last = math.min( received + downloadChunkBytes, entry.bytes ) - 1
		os.remove( chunkFile )

		local command = "curl --fail --location --silent --show-error --range " .. received .. "-" .. last .. " --output " .. shellQuote( chunkFile ) .. " " .. shellQuote( url )
		local status, output = runProgram( command )
		local chunkBytes = lfs.attributes( chunkFile, "size" ) or 0
		if status ~= 0 or chunkBytes ~= last - received + 1 then
			os.remove( chunkFile )
			local reason = lastLines( output, 1 )
			if status == 0 then
				reason = "the range " .. received .. "-" .. last .. " of " .. name .. " returned " .. chunkBytes .. " bytes"
			elseif reason == "" then
				reason = "curl exit status " .. tostring( status )
			end
			return nil, "Downloading Emscripten " .. version .. " failed: " .. reason .. ". Build again to continue the download."
		end

		local appended = appendFile( chunkFile, partFile )
		os.remove( chunkFile )
		if not appended then
			return nil, "Failed to write " .. partFile
		end

		received = last + 1
		progress( received )
	end

	local hash, hashError = nil, nil
	if received == entry.bytes then
		hash, hashError = hashFile( partFile )
		if not hash then
			return nil, hashError
		end
	end

	if hash ~= entry.sha256 then
		os.remove( partFile )
		return nil, "The downloaded file " .. name .. " is damaged. Build again to download it again."
	end

	if not os.rename( partFile, archive ) then
		return nil, "Failed to rename " .. partFile .. " to " .. archive
	end

	return archive
end

local function unpackFolderPath( entry, partialFolder )
	return pathJoin( partialFolder, entry.folder .. ".unpack" )
end

-- Unpacks an archive into <partialFolder>/<entry.folder> and deletes it. Returns an error text or nil.
local function unpackArchive( entry, archive, partialFolder )
	local name = archiveFileName( entry )
	local unpackFolder = unpackFolderPath( entry, partialFolder )
	if lfs.attributes( unpackFolder, "mode" ) then
		removeDir( unpackFolder )
	end
	if not makeFolders( unpackFolder ) then
		return "Failed to create " .. unpackFolder
	end

	local command
	if entry.format == "zip" then
		command = '"%CORONA_PATH%\\7za.exe" x -y ' .. shellQuote( archive ) .. ' -o' .. shellQuote( unpackFolder )
	else
		command = "/usr/bin/tar -x" .. tarDecompressFlags[entry.format] .. "f " .. shellQuote( archive ) .. " -C " .. shellQuote( unpackFolder )
	end

	local status, output = runProgram( command )
	if status ~= 0 then
		return "Unpacking " .. name .. " failed: " .. lastLines( output, 1 )
	end

	local unpacked = unpackFolder
	if entry.top then
		unpacked = pathJoin( unpackFolder, entry.top )
	end

	if lfs.attributes( unpacked, "mode" ) ~= "directory" then
		return "Unpacking " .. name .. " failed: it holds no folder " .. tostring( entry.top )
	end

	if not os.rename( unpacked, pathJoin( partialFolder, entry.folder ) ) then
		return "Unpacking " .. name .. " failed: renaming " .. unpacked .. " to " .. entry.folder .. " failed"
	end

	if entry.top then
		removeDir( unpackFolder )
	end
	os.remove( archive )

	return nil
end

-- Downloads and installs the managed toolchain into toolchainFolder. Returns an error text or nil.
local function installEmscripten( version, entries, toolchainFolder )
	local curlStatus = runProgram( "curl --version" )
	if curlStatus ~= 0 then
		return "Downloading Emscripten needs the curl program, which was not found."
	end

	-- Everything is downloaded and unpacked here; only a complete install is renamed to toolchainFolder.
	local partialFolder = toolchainFolder .. ".partial"
	if not makeFolders( partialFolder ) then
		return "Failed to create " .. partialFolder
	end

	local totalBytes = 0
	for i = 1, #entries do
		totalBytes = totalBytes + entries[i].bytes
	end
	log( "Downloading Emscripten " .. version .. " (" .. megabytes( totalBytes ) .. ") into " .. nativePath( partialFolder ) )

	local finishedBytes = 0
	for i = 1, #entries do
		local entry = entries[i]
		if lfs.attributes( pathJoin( partialFolder, entry.folder ), "mode" ) ~= "directory" then
			local function progress( received )
				log( "Emscripten " .. version .. ": " .. math.floor( ( finishedBytes + received ) / 1000000 + 0.5 ) .. " of " .. megabytes( totalBytes ) )
			end

			local archive, downloadError = downloadArchive( version, entry, partialFolder, progress )
			if not archive then
				return downloadError
			end

			log( "Unpacking " .. archiveFileName( entry ) )
			local unpackError = unpackArchive( entry, archive, partialFolder )
			if unpackError then
				return unpackError
			end

		else
			-- A build stopped after the unpacked folder was renamed into place leaves these behind.
			os.remove( pathJoin( partialFolder, archiveFileName( entry ) ) )
			local unpackFolder = unpackFolderPath( entry, partialFolder )
			if lfs.attributes( unpackFolder, "mode" ) then
				removeDir( unpackFolder )
			end
		end
		finishedBytes = finishedBytes + entry.bytes
	end

	local configFile = pathJoin( partialFolder, ".emscripten" )
	if not writeEmscriptenConfig( configFile, toolchainFolder ) then
		return "Failed to create " .. configFile
	end

	-- A folder without this file is never used.
	local installedFile = pathJoin( partialFolder, "installed" )
	if not writeFile( installedFile, version .. "\n" ) then
		return "Failed to create " .. installedFile
	end

	if lfs.attributes( toolchainFolder, "mode" ) then
		removeDir( toolchainFolder )
	end

	if not os.rename( partialFolder, toolchainFolder ) then
		return "Failed to rename " .. partialFolder .. " to " .. toolchainFolder
	end

	log( "Installed Emscripten " .. version .. " in " .. nativePath( toolchainFolder ) )
	return nil
end

-- Returns a table with the command prefix that runs emcc of the given version and, for the managed toolchain, its cache folder.
-- Otherwise returns nil and an error text, or nil, the download statement and "emscriptenRequired".
local function findEmscripten( version, plugins )
	local emsdk = environmentVariable( "EMSDK" )
	if emsdk and emsdk ~= "" then
		local emscriptenFolder = pathJoin( emsdk, "upstream", "emscripten" )
		local versionFile = io.open( pathJoin( emscriptenFolder, "emscripten-version.txt" ), "rb" )

		if versionFile then
			local found = normalizeEmscriptenVersion( versionFile:read( "*a" ) or "" )
			versionFile:close()

			if found == version then
				log( "Using Emscripten " .. version .. " of EMSDK " .. emsdk )
				if windows then
					-- Only a batch file started with call hands its exit status to the || that follows it.
					return { command = pythonUTF8 .. "call " .. shellQuote( pathJoin( emscriptenFolder, "emcc.bat" ) ) }
				end
				return { command = shellQuote( pathJoin( emscriptenFolder, "emcc" ) ) }
			end

			log( "EMSDK " .. emsdk .. " holds Emscripten " .. found .. ", not " .. version )
		else
			log( "EMSDK " .. emsdk .. " holds no upstream/emscripten/emscripten-version.txt" )
		end
	end

	local root = emscriptenRoot()
	if not root then
		return nil, "Failed to find the folder for Solar2D's data: " .. ( windows and "LOCALAPPDATA" or "HOME" ) .. " is not set."
	end

	local toolchainFolder = pathJoin( root, version )
	local toolchain = {
		command = managedCommand( toolchainFolder ),
		cacheFolder = pathJoin( toolchainFolder, "upstream", "emscripten", "cache" ),
	}

	if lfs.attributes( pathJoin( toolchainFolder, "installed" ), "mode" ) == "file" then
		log( "Using Emscripten " .. version .. " in " .. nativePath( toolchainFolder ) )
		return toolchain
	end

	local entries = emscriptenDownloads[version] and emscriptenDownloads[version][hostKey()]
	if not entries then
		return nil, "This build of Solar2D cannot download Emscripten " .. version .. " for this system. Install it with the emsdk and start Solar2D with EMSDK set."
	end

	if not args.emscriptenDownloadAllowed then
		local downloadBytes = 0
		local diskBytes = 0
		for i = 1, #entries do
			downloadBytes = downloadBytes + entries[i].bytes
			diskBytes = diskBytes + entries[i].unpackedBytes
		end

		local statement = pluginNames( plugins ) .. ( #plugins == 1 and " contains native code. Building it" or " contain native code. Building them" ) .. " for HTML5 needs Emscripten " .. version .. ", which is not installed.\n\n"
			.. "Download: " .. megabytes( downloadBytes ) .. "\n"
			.. "Disk space: " .. megabytes( diskBytes ) .. "\n"
			.. "Install folder: " .. nativePath( toolchainFolder )
		return nil, statement, "emscriptenRequired"
	end

	local installError = installEmscripten( version, entries, toolchainFolder )
	if installError then
		return nil, installError
	end

	return toolchain
end

-- The template's SDL2 library and its port marker go into the managed cache before each link, so each template links with its own.
local function copyCacheFiles( kit, binFolder, cacheFolder )
	for i = 1, #kit.cacheFiles do
		local file = kit.cacheFiles[i]
		local destination = pathJoin( cacheFolder, file )
		local folder = destination:match( "^(.*)[/\\]" )
		if not ( folder and makeFolders( folder ) and copyFile( pathJoin( binFolder, "cache", file ), destination ) ) then
			return "Failed to copy " .. file .. " into " .. cacheFolder
		end
	end

	return nil
end

local function linkCacheKey( template, plugins, relinkFolder )
	local templateHash, message = hashFile( template )
	if not templateHash then
		return nil, message
	end

	local lines = { "relink " .. relinkKeyVersion, "template " .. templateHash }
	for i = 1, #plugins do
		local pluginHash, pluginMessage = hashFile( plugins[i].archive )
		if not pluginHash then
			return nil, pluginMessage
		end
		lines[#lines + 1] = "plugin " .. plugins[i].name .. " " .. pluginHash
	end

	local keyFile = pathJoin( relinkFolder, "cachekey.txt" )
	if not writeFile( keyFile, table.concat( lines, "\n" ) .. "\n" ) then
		return nil, "Failed to create " .. keyFile
	end

	return hashFile( keyFile )
end

local function pruneLinkCache( cacheRoot )
	if lfs.attributes( cacheRoot, "mode" ) ~= "directory" then
		return
	end

	local entries = {}
	local stalePartials = {}
	local partialBefore = os.time() - partialLinkMaxAge
	for name in lfs.dir( cacheRoot ) do
		local folder = pathJoin( cacheRoot, name )
		if lfs.attributes( folder, "mode" ) == "directory" then
			if #name == 64 and name:match( "^%x+$" ) then
				local modified = lfs.attributes( pathJoin( folder, "coronaHtml5App.js" ), "modification" ) or lfs.attributes( folder, "modification" ) or 0
				entries[#entries + 1] = { folder = folder, modified = modified }

			elseif name:match( "^%x+%.partial%-" ) and ( lfs.attributes( folder, "modification" ) or 0 ) < partialBefore then
				stalePartials[#stalePartials + 1] = folder
			end
		end
	end

	for i = 1, #stalePartials do
		removeDir( stalePartials[i] )
	end

	table.sort( entries, function( first, second )
		return first.modified > second.modified
	end )

	for i = maxCachedLinks + 1, #entries do
		removeDir( entries[i].folder )
	end
end

local function writeResponseFile( responseFile, kit, binFolder, plugins, assetsFolder )
	local lines = {}
	for i = 1, #kit.libraries do
		lines[#lines + 1] = responseFilePath( pathJoin( binFolder, kit.libraries[i] ) )
	end

	for pluginIndex = 1, #plugins do
		local plugin = plugins[pluginIndex]
		for fileIndex = 1, #plugin.libraries do
			lines[#lines + 1] = responseFilePath( pathJoin( plugin.folder, plugin.libraries[fileIndex] ) )
		end
	end

	if kit.config == "Debug" then
		lines[#lines + 1] = "-g"
	end

	-- emcc does not expand an @file argument found inside a response file, so the kit's arguments are copied in.
	local argumentsFile = io.open( pathJoin( binFolder, kit.linkArguments ), "rb" )
	if argumentsFile == nil then
		return nil
	end
	local argumentsText = argumentsFile:read( "*a" ) or ""
	argumentsFile:close()

	for line in argumentsText:gmatch( "[^\r\n]+" ) do
		lines[#lines + 1] = line
	end

	for i = 1, #kit.jsLibraries do
		lines[#lines + 1] = "--js-library"
		lines[#lines + 1] = responseFilePath( pathJoin( binFolder, kit.jsLibraries[i] ) )
	end

	for pluginIndex = 1, #plugins do
		local plugin = plugins[pluginIndex]
		for fileIndex = 1, #plugin.jsLibraries do
			lines[#lines + 1] = "--js-library"
			lines[#lines + 1] = responseFilePath( pathJoin( plugin.folder, plugin.jsLibraries[fileIndex] ) )
		end
	end

	-- Exporting any function drops the default export of _main.
	local exports = { '"_main"' }
	for pluginIndex = 1, #plugins do
		local plugin = plugins[pluginIndex]
		for functionIndex = 1, #plugin.exportedFunctions do
			exports[#exports + 1] = '"' .. plugin.exportedFunctions[functionIndex] .. '"'
		end
	end
	lines[#lines + 1] = "'-sEXPORTED_FUNCTIONS=[" .. table.concat( exports, "," ) .. "]'"

	-- The preload gives the .js the loadPackage and FS_createPath calls the build replaces.
	lines[#lines + 1] = "--preload-file"
	lines[#lines + 1] = responseFilePath( assetsFolder .. "@/" )

	-- emcc writes the output path into the .js; a relative one keeps the developer's folders out of the app, as in the stock template.
	lines[#lines + 1] = "-o"
	lines[#lines + 1] = "./webtemplate_build/coronaHtml5App.html"

	local text = table.concat( lines, "\n" ) .. "\n"
	if not writeFile( responseFile, text ) then
		return nil
	end

	return text
end

-- The link inputs must not be packed into <App>.data.
local function removeLinkInputs( plugins, pluginExtractDir )
	for pluginIndex = 1, #plugins do
		local plugin = plugins[pluginIndex]
		for fileIndex = 1, #plugin.libraries do
			os.remove( pathJoin( pluginExtractDir, plugin.libraries[fileIndex] ) )
		end

		for fileIndex = 1, #plugin.jsLibraries do
			os.remove( pathJoin( pluginExtractDir, plugin.jsLibraries[fileIndex] ) )
		end
	end
end

-- Links the collected native web plugins into the unpacked template's coronaHtml5App.js and .wasm.
-- Returns an error text, or nil when the build can go on.
local function linkNativePlugins( template, templateFolder, pluginDownloadDir, pluginExtractDir )
	local plugins, pluginsError = findNativeWebPlugins( pluginDownloadDir, pathJoin( args.tmpDir, "nativeWebPlugins" ) )
	if not plugins then
		return pluginsError
	end

	if #plugins == 0 then
		return nil
	end

	local names = pluginNames( plugins )
	log( "Native web plugins: " .. names )

	for i = 1, #plugins do
		local err = validatePlugin( plugins[i] )
		if err then
			return err
		end
	end

	local binFolder = pathJoin( templateFolder, "bin" )
	local kit, kitError = readLinkKit( template, binFolder, plugins )
	if not kit then
		return kitError
	end

	local toolchain, toolchainError, marker = findEmscripten( kit.emscriptenVersion, plugins )
	if not toolchain then
		return toolchainError, marker
	end

	local relinkFolder = pathJoin( args.tmpDir, "relink" )
	if not makeFolders( relinkFolder ) then
		return "Failed to create " .. relinkFolder
	end

	local key, keyError = linkCacheKey( template, plugins, relinkFolder )
	if not key then
		return keyError
	end

	local dataDir = dataFolder()
	if not dataDir then
		return "Failed to find the folder for Solar2D's data: " .. ( windows and "LOCALAPPDATA" or "HOME" ) .. " is not set."
	end

	local cacheRoot = pathJoin( dataDir, "HTML5LinkCache" )
	local cacheEntry = pathJoin( cacheRoot, key )
	local templateJS = pathJoin( templateFolder, "html", "coronaHtml5App.js" )
	local templateWasm = pathJoin( templateFolder, "html", "coronaHtml5App.wasm" )

	local cachedJS = pathJoin( cacheEntry, "coronaHtml5App.js" )
	local cachedWasm = pathJoin( cacheEntry, "coronaHtml5App.wasm" )
	if isNonEmptyFile( cachedJS ) and isNonEmptyFile( cachedWasm ) then
		if not ( copyFile( cachedJS, templateJS ) and copyFile( cachedWasm, templateWasm ) ) then
			return "Failed to copy the linked native plugins from " .. cacheEntry
		end

		-- Eviction goes by this file's time, since touching a folder can fail on Windows.
		lfs.touch( cachedJS )
		removeLinkInputs( plugins, pluginExtractDir )
		log( "Native plugins " .. names .. " taken from the link cache " .. cacheEntry )
		return nil
	end

	local assetsFolder = pathJoin( relinkFolder, "assets" )
	local placeholderFolder = pathJoin( assetsFolder, "CORONA_FOLDER_PLACEHOLDER" )
	if not makeFolders( placeholderFolder ) then
		return "Failed to create " .. placeholderFolder
	end

	local placeholderFiles = { pathJoin( assetsFolder, "CORONA_FILE_PLACEHOLDER" ), pathJoin( placeholderFolder, "zzz" ) }
	for i = 1, #placeholderFiles do
		if not writeFile( placeholderFiles[i], "" ) then
			return "Failed to create " .. placeholderFiles[i]
		end
	end

	local buildFolder = pathJoin( relinkFolder, "webtemplate_build" )
	if not makeFolders( buildFolder ) then
		return "Failed to create " .. buildFolder
	end

	local responseFile = pathJoin( relinkFolder, "link.rsp" )
	local responseText = writeResponseFile( responseFile, kit, binFolder, plugins, assetsFolder )
	if not responseText then
		return "Failed to create " .. responseFile
	end

	if toolchain.cacheFolder then
		local cacheError = copyCacheFiles( kit, binFolder, toolchain.cacheFolder )
		if cacheError then
			return cacheError
		end
	end

	log( "Linking native plugins " .. names )
	local started = os.time()
	local status, output = runProgram( toolchain.command .. " @" .. shellQuote( responseFile ), relinkFolder )

	local linkedJS = pathJoin( buildFolder, "coronaHtml5App.js" )
	local linkedWasm = pathJoin( buildFolder, "coronaHtml5App.wasm" )
	if status ~= 0 or not ( isNonEmptyFile( linkedJS ) and isNonEmptyFile( linkedWasm ) ) then
		log( "Link response file " .. responseFile .. ":\n" .. responseText )
		log( "emcc exit status " .. tostring( status ) .. ", output:\n" .. output )
		return "Linking native plugins failed.\n" .. lastLines( output, 20 )
	end

	local seconds = os.difftime( os.time(), started )

	-- Written under a temporary name and renamed, so an interrupted build leaves no half-written entry.
	local tmpName = args.tmpDir:match( "([^/\\]+)[/\\]*$" ) or tostring( os.time() )
	local partialEntry = pathJoin( cacheRoot, key .. ".partial-" .. tmpName )

	local stored = makeFolders( partialEntry )
	if stored then
		stored = copyFile( linkedJS, pathJoin( partialEntry, "coronaHtml5App.js" ) ) and copyFile( linkedWasm, pathJoin( partialEntry, "coronaHtml5App.wasm" ) )
		if stored then
			if lfs.attributes( cacheEntry, "mode" ) == "directory" then
				removeDir( cacheEntry )
			end
			stored = os.rename( partialEntry, cacheEntry )
		end

		if not stored then
			removeDir( partialEntry )
		end
	end

	if not stored then
		log( "Failed to store the linked native plugins in the link cache " .. cacheRoot )
	end

	if not ( copyFile( linkedJS, templateJS ) and copyFile( linkedWasm, templateWasm ) ) then
		return "Failed to copy the linked native plugins into " .. templateFolder
	end

	pruneLinkCache( cacheRoot )
	removeLinkInputs( plugins, pluginExtractDir )
	log( "Linked native plugins " .. names .. " in " .. seconds .. " s" )

	return nil
end

local function makeHtmlFile(name)
	local htmlFile = pathJoin(webappFolder, name..".html")
	log3(htmlFile)
	local fi = io.open(htmlFile, 'rb')
	if (fi == nil) then
		return 'Failed to open '..htmlFile;
	end
	local s = fi:read("*a")	-- read file
	fi:close()

	local count
 	s, count = s:gsub('coronaHtml5App.bin', args.applicationName .. ".bin", 1)
	if count > 0 then
		-- replace title
		s = s:gsub('Corona HTML5 App', args.applicationName)

		-- rewrite file
		local out = io.open(htmlFile, "wb");
		if (out == nil) then
			return 'Failed to update '..htmlFile
		end
		out:write(s)
		out:close() 	
		log3('Created ' .. htmlFile)
		return nil
	end
	return "Invalid "..htmlFile
end

--
-- global script to call from C++
---
function webPackageApp( options )
	args = options	-- keep for local functions
	debugBuildProcess = tonumber(args.debugBuildProcess) or 0
	log('HTML5 builder started')
	log3(json.prettify(args))

	local template = args.webtemplateLocation
	log3('using template ' .. json.prettify(args))

-- for debugging
--	local template = 'g:/webtemplate/webtemplate.zip'
--	local template = '/Users/mymac/corona/main-vitaly/platform/emscripten/webtemplate.zip'


	-- check if user purchased splash screen
	if not template then
		local coronaRoot
		if windows then
			coronaRoot = os.getenv("CORONA_PATH")
		else
			local coronaDir = lfs.symlinkattributes(os.getenv('HOME') .. '/Library/Application Support/Corona/Native', "target")
			if coronaDir then
				coronaRoot = coronaDir .. "../Corona Simulator.app/Contents"
			end
		end
		template = pathJoin(coronaRoot , 'Resources', 'webtemplate.zip')
	end

	-- read settings
	local buildSettingsFile = pathJoin(args.srcDir, 'build.settings')
	local oldSettings = _G['settings']
	_G['settings'] = nil
	pcall( function() dofile(buildSettingsFile) end	)
	buildSettings = _G['settings']
	_G['settings'] = oldSettings

	local success = false;

	-- create app folder if it does not exists
	webappFolder = pathJoin(args.dstDir, args.applicationName .. '.html5')
	if not dir_exists(webappFolder) then
		success = lfs.mkdir(webappFolder)
		if not success then
			return 'Failed to create app folder: ' .. webappFolder
		end
		log3('Created app folder: ' .. webappFolder)
	end

	local appFolder = pathJoin(args.tmpDir, 'webapp')
	success = removeDir(appFolder)	-- clear
--	if not success then
--		return 'Failed to clear tmp folder: ' .. appFolder
--	end

	success = lfs.mkdir(appFolder)
	if not success then
		return 'Failed to create tmp folder: ' .. appFolder
	end
	log3('TMP folder: ' .. appFolder)

	-- unzip standard template
	local templateFolder = pathJoin(args.tmpDir, 'webtemplate')
	success = removeDir(templateFolder)	
--	if not success then
--		return 'Failed to clear template folder: ' .. templateFolder
--	end

	success = lfs.mkdir(templateFolder)
	if not success then
		return 'Failed to create template folder: ' .. templateFolder
	end
	log3('Template folder: ' .. templateFolder)

	-- sanity check
	local archivesize = lfs.attributes (template, "size")
	if archivesize == nil or archivesize == 0 then
		return 'Failed to open template: ' .. template
	end

	local ret = unzip(template, templateFolder)
	if ret ~= 0 then
		return 'Failed to unpack template ' .. template .. ' to ' .. templateFolder ..  ', err=' .. ret
	end
	log3('Unzipped ' .. template .. ' to ' .. templateFolder)

	-- dowmload plugins
	local pluginDownloadDir = pathJoin(args.tmpDir, "pluginDownloadDir")
	local pluginExtractDir = pathJoin(args.tmpDir, "pluginExtractDir")
	lfs.mkdir(pluginDownloadDir)
	lfs.mkdir(pluginExtractDir)
	local msg = webDownloadPlugins(args.buildRevision, pluginDownloadDir, pluginExtractDir)
	if type(msg) == 'string' then
		return msg
	end

	local luaPluginDir = pathJoin(pluginExtractDir, 'lua', 'lua_51')
	if dir_exists( luaPluginDir ) then
		copyDir(luaPluginDir, pluginExtractDir)
		removeDir(pathJoin(pluginExtractDir, 'lua'))
	end
	local luaPluginDir = pathJoin(pluginExtractDir, 'lua_51')
	if dir_exists( luaPluginDir ) then
		copyDir(luaPluginDir, pluginExtractDir)
		removeDir(pathJoin(pluginExtractDir, 'lua_51'))
	end

	local marker
	msg, marker = linkNativePlugins( template, templateFolder, pluginDownloadDir, pluginExtractDir )
	if msg then
		return msg, marker
	end

	if dir_exists( pluginExtractDir ) then
		copyDir(pluginExtractDir, appFolder)
	end

	local function copyHtmlTemplateFile(srcFileName, dstFileName, skipIfExists)
		local destinationFile = pathJoin(webappFolder, dstFileName)
		if skipIfExists and file_exists(dstFileName) then
			log('Using existing ', dstFileName)
		else
			local templateFile = pathJoin(templateFolder, 'html', srcFileName)
			local ret = copyFile(templateFile, destinationFile)
			if not ret then
					return "Failed to copy " .. templateFile .. ' to ' .. destinationFile
			end
			log3("Copied " .. templateFile .. ' to ' .. destinationFile)
		end
	end

	-- copy html template files
	local err
	err = copyHtmlTemplateFile('index.html', 'index.html', true)
	if err then
		return err
	end

	err = copyHtmlTemplateFile('index-nosplash.html', 'index-nosplash.html', true)
	if err then
		return err
	end

	local err = copyHtmlTemplateFile('index-debug.html', 'index-debug.html', true)
	if err then
		return err
	end

	local err = copyHtmlTemplateFile('coronaHtml5App.js', args.applicationName ..".js")
	if err then
		return err
	end

	local err = copyHtmlTemplateFile('coronaHtml5App.wasm', args.applicationName ..".wasm")
	if err then
		return err
	end

	-- gather files into appFolder (tmp folder)
	local ret = copyDir( args.srcDir, appFolder )
	if ret ~= 0 then
		return "Failed to copy " .. args.srcDir .. ' to ' .. appFolder
	end
	log3("Copied " .. args.srcDir .. ' to ' .. appFolder)

	if args.useStandartResources then
		local ret = copyDir( pathJoin(templateFolder, 'res_widget'), appFolder )
		if ret ~= 0 then
			return "Failed to copy standard resources"
		end
		log3("Copied startard resources")
	end

	-- compile .lua
	local rc = compileScriptsAndMakeCAR(args.webParams, appFolder, appFolder, args.tmpDir)
	if not rc then
		return "Failed to create .car file"
	end
	log3("Created .car file")

	-- open emscripten .data for output

	local outPath = pathJoin(webappFolder, args.applicationName .. ".data")
	local out = io.open(outPath, "wb");
	if out == nil then
		return 'Failed to create .data file';
	end
	log3("Created .data file")
	
	local dataFiles = {};
	local folders = {};

	pullDir(appFolder, "/", dataFiles, folders, out, getExcludePredecate());
	out:close();

	if #dataFiles == 0 then
		return 'No files in ' .. appFolder;
	end

	--log3('DataFiles: size=', #dataFiles, json.prettify(dataFiles))
	--log3('folders: size=', #folders, json.prettify(folders))

	--generate new loadPackaghe for .js

	local loadPackage = 'loadPackage({"files":[';
	local pos = 0

	log('.data file map (size/name)');
	local totalDataSize = 0;
	for i = 1, #dataFiles do
		-- {"audio":0,"start":0,"crunched":0,"end":5,"filename":"/main.lua"}
		loadPackage = loadPackage .. '{"audio":0,';
		loadPackage = loadPackage .. '"start":' .. pos .. ','; 
		pos = pos + dataFiles[i].size
		loadPackage = loadPackage .. '"crunched":0,';
		loadPackage = loadPackage .. '"end":' .. pos .. ',';
		loadPackage = loadPackage .. '"filename":"' .. dataFiles[i].name ..'"}';
		if i == #dataFiles then loadPackage = loadPackage .. ']' else loadPackage = loadPackage .. "," end

		-- print log
		local s = dataFiles[i].size;
		while string.len(s) < 7 do
			s = ' ' .. s
		end
		log('Size = ' .. s .. ', ' .. dataFiles[i].name);
		totalDataSize = totalDataSize + dataFiles[i].size;
	end
	log('Total data file size = ' .. totalDataSize .. ' = ' .. math.floor(totalDataSize / 1024) .. 'KB = ' .. math.floor(totalDataSize / 1024 / 1024) .. 'MB');

	-- ,"remote_package_size":5,"package_uuid":"134361ad-01a4-42aa-aea6-5b48c05818f7"})
	loadPackage = loadPackage .. ',"remote_package_size":' .. pos;

	-- fixme UUID
	loadPackage = loadPackage .. ',"package_uuid":"134361ad-01a4-42aa-aea6-5b48c05818f7"})';
	--log3('loadPackage:', loadPackage);

	--generate new FS_createPath for .js
	
	local createPaths = ''
	for i = 1, #folders do
		createPaths = createPaths .. 'Module["FS_createPath"]("'
		createPaths = createPaths .. folders[i].parent
		createPaths = createPaths .. '","'
		createPaths = createPaths .. folders[i].name
		createPaths = createPaths .. '",true,true);'
	end
	log3('FS_createPath:',createPaths);

	-- generate .js

	-- read template .js file
	local jsfile = pathJoin(webappFolder, args.applicationName ..".js")
	local fi = io.open(jsfile, 'rb')
	if (fi == nil) then
		return 'Failed not open ' .. jsfile
	end
	local src = fi:read("*a")	-- .js file
	fi:close()

	-- seek loadPackage({"files":[{"audio":0,"start":0,"crunched":0,"end":359,"filename":"/main.lua"},{"audio":0,"start":359,"crunched":0,"end":718,"filename":"/zzz/main.lua"}],"remote_package_size":718,"package_uuid":"be67bd33-1e30-46ab-85c8-ab4d3f06cf1d"})
	local count
 	src, count = src:gsub('loadPackage%b()', loadPackage, 1)
 	if count < 1 then
		return 'Source .js file does not contain loadPackage(...)';
 	end

	-- seek Module["FS_createPath"]("/","CORONA_FOLDER_PLACEHOLDER",true,true);
 	src, count = src:gsub("Module%['FS_createPath']%b();", createPaths, 1)
 	if count < 1 then
	 	src, count = src:gsub('Module%["FS_createPath"]%b();', createPaths, 1)
	 	if count < 1 then
			return 'Source .js file does not contain FS_createPath()';
		end
 	end

 	-- rename .data
 	src, count = src:gsub('coronaHtml5App.data', args.applicationName .. ".data")
 	if count < 1 then
		return 'Source .js file does not contain coronaHtml5App.data';
 	end

 	-- rename .wasm
 	src, count = src:gsub('coronaHtml5App.wasm', args.applicationName .. ".wasm")
 	if count < 1 then
		return 'Source .js file does not contain coronaHtml5App.wasm';
 	end

	-- write .js
	local out = io.open(jsfile, "wb");
	if (out == nil) then
		return 'Failed to update ' .. jsfile
	end

	out:write(src)
	out:close()
	log3('Created ' .. jsfile)

	-- make index.html 
	local err = makeHtmlFile("index")
	if (res ~= nil) then return res end
	err = makeHtmlFile("index-debug")
	if (res ~= nil) then return res end
	err = makeHtmlFile("index-nosplash")
	if (res ~= nil) then return res end

	-- compress .js & .wasm into .bin
	gzip(webappFolder, args.applicationName , {'.js', '.wasm'}, args.applicationName .. '.bin')
	log3('Created ' .. args.applicationName .. '.bin')
	--
	-- build FB Instant app
	--
	if args.createFBInstantArchive then
		-- create tmp folder for fb app
		local appFolder = pathJoin(args.tmpDir, 'fbapp')
		success = removeDir(appFolder)	-- clear
		success = lfs.mkdir(appFolder)
		if not success then
			return 'Failed to create tmp folder: ' .. appFolder
		end
		log3('TMP folder: ' .. appFolder)

		-- copy template files into appFolder (tmp folder)
		local srcDir =  pathJoin(templateFolder, 'fbinstant')
		local ret = copyDir(srcDir, appFolder)
		if ret ~= 0 then
			return "Failed to copy " ..  srcDir .. ' to ' .. appFolder
		end
		log3("Copied " .. srcDir .. ' to ' .. appFolder)

		-- copy .data
		local src = pathJoin(webappFolder, args.applicationName .. '.data')
		local dst = pathJoin(appFolder, args.applicationName .. '.data')
		local ret = copyFile(src, dst)
		if not ret then
				return "Failed to copy " .. src .. ' to ' .. dst
		end
		log3("Copied " .. src .. ' to ' .. dst)

		-- copy .js and .mem files
		local src = pathJoin(webappFolder, args.applicationName .. '.bin')
		local ret = unzip(src, appFolder)
		if ret ~= 0 then
			return 'Failed to unpack ' .. src .. ' to ' .. appFolder ..  ', err=' .. ret
		end
		log3('Unzipped ' .. src, ' to ', appFolder)

		-- replace  coronaHtml5App.data
		-- read file
		local src = pathJoin(appFolder, "index.html")
		local fi = io.open(src, 'rb')
		if (fi == nil) then
			return 'Failed to open ' .. src
		end
		local s = fi:read("*a")	-- read file
		fi:close()

		local count
 		s, count = s:gsub('coronaHtml5App.data', args.applicationName .. ".data", 1)
		if count > 0 then
			-- rewrite file
			local out = io.open(src, "wb");
			if (out == nil) then
				return 'Failed to renew ' .. src
			end
			out:write(s)
			out:close() 	
			log3('Created ' .. src)
		end

		-- compress folder
		local src = quoteString(appFolder)
		local dst = quoteString(pathJoin(webappFolder, args.applicationName .. '_fbinstant_app.zip'))
		local ret = zip(src, dst)
		if ret ~= 0 then
			return 'Failed to create ' .. dst
		end
		log3('Created FB instant app: ' .. dst)

	end

	log('HTML5 builder ended')

	return nil 
end
