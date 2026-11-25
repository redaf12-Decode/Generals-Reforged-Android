/*
**	Copyright 2026 İlyas Akın
**	Additional terms under GNU GPL section 7 apply: see LICENSE.md.
**
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
**
**	This program is distributed in the hope that it will be useful,
**	but WITHOUT ANY WARRANTY; without even the implied warranty of
**	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**	GNU General Public License for more details.
**
**	You should have received a copy of the GNU General Public License
**	along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

// PosixInstallRoot.cpp: see PosixInstallRoot.h.  No engine state and no SDL: its own small library
// (installroot), so test_install_root links it alone.

#include "PosixDevice/Common/PosixInstallRoot.h"

#include <ctype.h>
#include <dirent.h>
#include <glob.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#if defined(ZH_PLATFORM_ANDROID)
#include <android/log.h>

#define LOG_TAG "GeneralsAndroid"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)
#endif

#include "Common/EarlyOptions.h"	// findEarlyOptionValueIn: Registry.ini's reader
#include "zhio.h"

namespace {

// The archive each game's folder is known by (Win32BIGFileSystem's BASE_GAME_ARCHIVE is Textures.big).
const char ZERO_HOUR_ARCHIVE[] = "INIZH.big";
const char BASE_GAME_ARCHIVE[] = "Textures.big";
const char BASE_GAME_TERRAIN[] = "Terrain.big";
const char BASE_GAME_WATER[] = "Art\\Textures\\TWWater01.dds";

// Win32BIGFileSystem::init's places for the base game, relative to the Zero Hour folder.  This
// list and GameFolderValidator.java's BASE_GAME_FOLDERS are one contract: the launcher accepts a
// staged copy and the engine validates the same folder, so both must name the same layouts.
const char *const BASE_GAME_FOLDERS[] = { "", "ZH_Generals", "../Command & Conquer Generals",
	"../Command and Conquer Generals", "../Command & Conquer(tm) Generals" };
const char FIRST_DECADE_GENERALS_FOLDER[] = "Command & Conquer(tm) Generals";

// The Zero Hour folder's names on the installs players have (retail, First Decade, Steam, EA App).
const char *const ZERO_HOUR_FOLDER_NAMES[] = {
	"Command & Conquer Generals Zero Hour",
	"Command and Conquer Generals Zero Hour",
	"Command & Conquer Generals - Zero Hour",
	"Command & Conquer(tm) Generals Zero Hour",
	"Zero Hour" };

bool isFolder( const std::string &path )
{
	struct stat status;
	return !path.empty() && stat( path.c_str(), &status ) == 0 && S_ISDIR( status.st_mode );
}

std::string join( const std::string &folder, const std::string &name )
{
	if (name.empty())
		return folder;
	return folder.empty() || folder[folder.size() - 1] == '/' ? folder + name : folder + "/" + name;
}

std::string realOf( const std::string &path )
{
	char real[ PATH_MAX ];
	return realpath( path.c_str(), real ) != NULL ? std::string( real ) : std::string();
}

bool isInside( const std::string &path, const std::string &folder )
{
	return !folder.empty() && (path == folder || (path.size() > folder.size() && path.compare( 0, folder.size(), folder ) == 0
		&& path[folder.size()] == '/'));
}

bool readRegistryValue( const std::string &file, const char *key, std::string &value )
{
	if (file.empty())
		return false;
	FILE *fp = zh_fopen( file.c_str(), "r" );
	if (fp == NULL)
		return false;
	char buffer[ 1024 ];
	const bool found = findEarlyOptionValueIn( fp, key, buffer, sizeof( buffer ) );
	fclose( fp );
	if (found)
		value = buffer;
	return found && !value.empty();
}

/// Whether a BIGF archive's index names `entry`, matched without case and with either slash.
/// Only the index is read: the same first check GameEngine::init makes when it opens its INIs.
bool bigContains( const std::string &archive, const char *entry )
{
    FILE *fp = fopen( archive.c_str(), "rb" );
    if (fp == NULL)
        return false;
    char header[4];
    if (fread( header, 1, 4, fp ) != 4 || memcmp( header, "BIGF", 4 ) != 0) {
        fclose( fp );
        return false;
    }
    unsigned char sizeBytes[4], countBytes[4];
    if (fread( sizeBytes, 1, 4, fp ) != 4 || fread( countBytes, 1, 4, fp ) != 4) {
        fclose( fp );
        return false;
    }
    const unsigned long declared = (unsigned long)sizeBytes[0] | ((unsigned long)sizeBytes[1] << 8)
            | ((unsigned long)sizeBytes[2] << 16) | ((unsigned long)sizeBytes[3] << 24);
    const unsigned long count = (unsigned long)countBytes[0] | ((unsigned long)countBytes[1] << 8)
            | ((unsigned long)countBytes[2] << 16) | ((unsigned long)countBytes[3] << 24);
    struct stat fileInfo;
    if (declared == 0 || count == 0 || count > 4000000UL || fstat( fileno( fp ), &fileInfo ) != 0
            || declared > (unsigned long)fileInfo.st_size) {
        fclose( fp );
        return false;
    }
    std::string wanted( entry );
    for (size_t i = 0; i < wanted.size(); ++i) {
        if (wanted[i] == '/') wanted[i] = '\\';
        wanted[i] = (char)tolower((unsigned char)wanted[i]);
    }
    bool found = false;
    for (unsigned long i = 0; i < count && !found; ++i) {
        unsigned char offset[4], length[4];
        if (fread( offset, 1, 4, fp ) != 4 || fread( length, 1, 4, fp ) != 4)
            break;
        std::string name;
        for (int c = 0; c < 4096; ++c) {
            const int ch = fgetc( fp );
            if (ch == EOF) { name.clear(); break; }
            if (ch == 0) break;
            name.push_back((char)tolower((unsigned char)ch));
        }
        if (name.empty())
            break;
        for (size_t j = 0; j < name.size(); ++j)
            if (name[j] == '/') name[j] = '\\';
        found = name == wanted;
    }
    fclose( fp );
    return found;
}

/// The real path of `name` inside `folder`, matched without regard to case, or empty.
std::string findInFolder( const std::string &folder, const char *name )
{
    DIR *dir = opendir( folder.c_str() );
    if (dir == NULL)
        return std::string();
    std::string found;
    struct dirent *entry;
    while ((entry = readdir( dir )) != NULL)
    {
        if (strcasecmp( entry->d_name, name ) == 0)
        {
            found = folder + "/" + entry->d_name;
            break;
        }
    }
    closedir( dir );
    return found;
}

std::string parentOf( const std::string &path )
{
    const size_t slash = path.find_last_of( '/' );
    if (slash == std::string::npos)
        return std::string();
    return slash == 0 ? std::string( "/" ) : path.substr( 0, slash );
}

/// `relative` under `folder`, resolving each component without regard to case.  A leading `..`
/// goes to the parent, as the launcher's GameFolderValidator resolves the same layouts.
std::string resolveRelative( const std::string &folder, const std::string &relative )
{
    std::string current = folder;
    size_t start = 0;
    while (start <= relative.size())
    {
        const size_t slash = relative.find( '/', start );
        const std::string part = relative.substr( start, slash == std::string::npos ? std::string::npos : slash - start );
        if (!part.empty() && part != ".")
        {
            if (part == "..")
            {
                current = parentOf( current );
                if (current.empty())
                    return std::string();
            }
            else
            {
                current = findInFolder( current, part.c_str() );
                if (current.empty())
                    return std::string();
            }
        }
        if (slash == std::string::npos)
            break;
        start = slash + 1;
    }
    return current;
}

bool holdsZeroHour( const std::string &folder )
{
    // Presence only: the launcher and the engine must both accept an INIZH.big whose index is
    // unusual or unreadable.  The real BIG reader reports a runtime failure if the archive cannot
    // actually be mounted; installation detection is not the place for that check.
    const std::string archive = findInFolder( folder, ZERO_HOUR_ARCHIVE );
    if (archive.empty())
        return false;
    struct stat info;
    return stat( archive.c_str(), &info ) == 0 && S_ISREG( info.st_mode );
}

bool holdsBaseGameArchives( const std::string &folder )
{
    const std::string textures = findInFolder( folder, BASE_GAME_ARCHIVE );
    const std::string terrain = findInFolder( folder, BASE_GAME_TERRAIN );
    return !textures.empty() && !terrain.empty() && bigContains( textures, BASE_GAME_WATER );
}

/// A folder the original Generals is installed in: its Textures.big and Terrain.big at the top, or
/// in First Decade's subfolder.
bool isGeneralsFolder( const std::string &generals )
{
        return holdsBaseGameArchives( generals )
                || holdsBaseGameArchives( findInFolder( generals, FIRST_DECADE_GENERALS_FOLDER ) );
}

bool holdsBaseGame( const std::string &zeroHour, const std::string &registryFile, const std::string &generalsFolder )
{
	// An explicit -generals folder (the Android launcher's second picker) is authoritative: if the
	// player named it and it is incomplete, silently substituting a guessed folder would hide the
	// mistake.  This is the same rule as GameFolderValidator.findBaseGame.
	if (!generalsFolder.empty())
		return isGeneralsFolder( generalsFolder );
	for (size_t i = 0; i < sizeof( BASE_GAME_FOLDERS ) / sizeof( BASE_GAME_FOLDERS[0] ); ++i)
	{
		const std::string base = BASE_GAME_FOLDERS[i][0] == '\0'
			? zeroHour : resolveRelative( zeroHour, BASE_GAME_FOLDERS[i] );
		if (base.empty())
			continue;
		if (holdsBaseGameArchives( base ))
			return true;
		// First Decade keeps the base game in a subfolder of the game's own folder, so a Zero
		// Hour folder from that release has it at Command & Conquer(tm) Generals/.
		if (holdsBaseGameArchives( findInFolder( base, FIRST_DECADE_GENERALS_FOLDER ) ))
			return true;
	}
	// Registry.ini's Generals InstallPath, as GetStringFromGeneralsRegistry("", "InstallPath") reads it
	std::string generals;
	if (readRegistryValue( registryFile, "Generals\\InstallPath", generals ))
		return isGeneralsFolder( generals );
	return false;
}

/// The Steam libraries below `home` (P3, the Steam Deck): each Steam folder's own library and every other
/// library its steamapps/libraryfolders.vdf lists ("path" entries, an SD card's among them), in file
/// order, without repeats.  Read only; a missing or unreadable file lists nothing.
std::vector<std::string> steamLibraries( const std::string &home )
{
	static const char *const steamFolders[] = { ".local/share/Steam", ".steam/steam", ".steam/root",
		".var/app/com.valvesoftware.Steam/.local/share/Steam", "Library/Application Support/Steam" };
	std::vector<std::string> libraries;
	std::vector<std::string> seen;		// real paths, so ~/.steam/steam -> ~/.local/share/Steam is one library
	const auto add = [&]( const std::string &library )
	{
		const std::string key = realOf( library );
		for (size_t i = 0; i < seen.size(); ++i)
			if (seen[i] == key)
				return;
		seen.push_back( key );
		libraries.push_back( library );
	};
	for (size_t f = 0; f < sizeof( steamFolders ) / sizeof( steamFolders[0] ); ++f)
	{
		const std::string steam = join( home, steamFolders[f] );
		if (!isFolder( steam ))
			continue;
		add( steam );
		FILE *vdf = zh_fopen( join( steam, "steamapps/libraryfolders.vdf" ).c_str(), "rb" );
		if (vdf == NULL)
			continue;
		char line[ 4096 ];
		while (fgets( line, sizeof( line ), vdf ) != NULL)
		{
			// "path"		"/run/media/deck/SD/SteamLibrary", the value's backslashes escaped
			const char *key = strstr( line, "\"path\"" );
			if (key == NULL)
				continue;
			const char *open = strchr( key + 6, '"' );
			if (open == NULL)
				continue;
			std::string value;
			const char *c = open + 1;
			for (; *c != 0 && *c != '"'; ++c)
				value += (*c == '\\' && c[1] != 0) ? *++c : *c;
			if (*c == '"' && !value.empty())
				add( value );
		}
		fclose( vdf );
	}
	return libraries;
}

/// What the arguments say about -root.  The first occurrence is the one that counts, so two of them have
/// one deterministic meaning: the first one, every later one ignored.
enum ArgumentRoot
{
	ARGUMENT_ROOT_ABSENT,           ///< no -root at all
	ARGUMENT_ROOT_OK,                       ///< -root followed by a non-empty folder
	ARGUMENT_ROOT_WITHOUT_FOLDER,   ///< -root is the last argument
	ARGUMENT_ROOT_EMPTY                     ///< -root followed by an empty string
};

ArgumentRoot argumentRoot( const std::vector<std::string> &arguments, std::string &folder, const char *option = "-root" )
{
	for (size_t i = 0; i < arguments.size(); ++i)
	{
		if (strcasecmp( arguments[i].c_str(), option ) != 0)
			continue;
		if (i + 1 >= arguments.size())
			return ARGUMENT_ROOT_WITHOUT_FOLDER;
		folder = arguments[i + 1];
		return folder.empty() ? ARGUMENT_ROOT_EMPTY : ARGUMENT_ROOT_OK;
	}
	return ARGUMENT_ROOT_ABSENT;
}

}  // namespace

PosixInstallCheck PosixCheckInstallFolder( const std::string &folder, const std::vector<std::string> &forbidden )
{
	return PosixCheckInstallFolderWith( folder, forbidden, std::string() );
}

PosixInstallCheck PosixCheckInstallFolderWith( const std::string &folder, const std::vector<std::string> &forbidden,
	const std::string &registryFile, const std::string &generalsFolder )
{
	PosixInstallCheck result = INSTALL_OK;
	const std::string real = realOf( folder );
	if (real.empty() || !isFolder( real ))
		result = INSTALL_NOT_A_FOLDER;
	else
	{
		for (size_t i = 0; i < forbidden.size(); ++i)
		{
			const std::string inside = realOf( forbidden[i] );
			if (isInside( real, inside ))
			{
				result = INSTALL_INSIDE_THE_APP;
				break;
			}
		}
		if (result == INSTALL_OK && !holdsZeroHour( real ))
			result = INSTALL_NO_ZERO_HOUR;
		if (result == INSTALL_OK && !holdsBaseGame( real, registryFile, generalsFolder ))
			result = INSTALL_NO_BASE_GAME;
	}
#if defined(ZH_PLATFORM_ANDROID)
	LOGI( "GAME_FOLDER_VALIDATION: %s -> %d (%s)", folder.c_str(), (int)result,
		PosixInstallCheckMessage( result, folder ).c_str() );
#endif
	return result;
}

std::string PosixInstallCheckMessage( PosixInstallCheck check, const std::string &folder )
{
	switch (check)
	{
		case INSTALL_OK:
			return std::string();
		case INSTALL_NOT_A_FOLDER:
			return "\"" + folder + "\" is not a folder.";
		case INSTALL_NO_ZERO_HOUR:
			return "\"" + folder + "\" is not a Command & Conquer Generals Zero Hour folder: it has no INIZH.big.\n\n"
				"Choose the folder Zero Hour is installed in, the one with INIZH.big in it.";
		case INSTALL_NO_BASE_GAME:
			return "\"" + folder + "\" holds Zero Hour, but not the original Command & Conquer Generals it needs: "
				"its Textures.big and Terrain.big are not there, in a ZH_Generals folder inside it, or in a \"Command & Conquer "
				"Generals\" folder beside it.\n\n"
				"Copy Generals' .big files into a folder named ZH_Generals inside the Zero Hour folder, then choose "
				"the Zero Hour folder again.";
		case INSTALL_INSIDE_THE_APP:
			return "\"" + folder + "\" is inside the game's own app. Choose the folder your copy of Zero Hour is "
				"installed in.";
	}
	return std::string();
}

std::vector<std::string> PosixKnownInstallPlaces( const std::string &home )
{
	std::vector<std::string> places;
	const size_t names = sizeof( ZERO_HOUR_FOLDER_NAMES ) / sizeof( ZERO_HOUR_FOLDER_NAMES[0] );
	for (size_t i = 0; i < names; ++i)
		places.push_back( join( join( home, "Games" ), ZERO_HOUR_FOLDER_NAMES[i] ) );
	for (size_t i = 0; i < names; ++i)
		places.push_back( join( "/Applications", ZERO_HOUR_FOLDER_NAMES[i] ) );

	// Steam's own libraries (Linux, the Steam Deck): Zero Hour as Steam installs it for Proton, its base game
	// in a "Command & Conquer Generals" folder beside it, where the check looks
	const std::vector<std::string> libraries = steamLibraries( home );
	for (size_t l = 0; l < libraries.size(); ++l)
		for (size_t i = 0; i < names; ++i)
			places.push_back( join( join( libraries[l], "steamapps/common" ), ZERO_HOUR_FOLDER_NAMES[i] ) );

	// Wine prefixes the players on Macs use: CrossOver's and Whisky's bottles, each a Windows drive
	static const char *const bottles[] = {
		"Library/Application Support/CrossOver/Bottles/*/drive_c",
		"Library/Containers/com.isaacmarovitz.Whisky/Bottles/*/drive_c" };
	static const char *const inside[] = {
		"Program Files*/EA Games",
		"Program Files*/Origin Games",
		"Program Files*/Steam/steamapps/common",
		"GOG Games",
		"Program Files*/GOG Games",
		"Program Files*/Command & Conquer The First Decade",
		"Program Files*" };
	for (size_t b = 0; b < sizeof( bottles ) / sizeof( bottles[0] ); ++b)
		for (size_t f = 0; f < sizeof( inside ) / sizeof( inside[0] ); ++f)
			for (size_t n = 0; n < names; ++n)
			{
				const std::string pattern = join( join( join( home, bottles[b] ), inside[f] ), ZERO_HOUR_FOLDER_NAMES[n] );
				glob_t found;
				if (glob( pattern.c_str(), 0, NULL, &found ) == 0)
					for (size_t k = 0; k < found.gl_pathc; ++k)
						places.push_back( found.gl_pathv[k] );
				globfree( &found );
			}
	return places;
}

bool PosixChooseInstallRoot( const PosixInstallRequest &request, PosixInstallChoice &choice )
{
	choice = PosixInstallChoice();
	choice.writeInstallPath = false;
	choice.writeGeneralsInstallPath = false;

	// 0. -generals: an explicit base-game folder, when the launcher's second picker was used.
	std::string generalsArgument;
	const ArgumentRoot generalsRoot = argumentRoot( request.arguments, generalsArgument, "-generals" );
	if (generalsRoot == ARGUMENT_ROOT_WITHOUT_FOLDER || generalsRoot == ARGUMENT_ROOT_EMPTY)
	{
		choice.problem = "The -generals option needs the base game's folder after it: -generals <folder>.";
		return false;
	}
	if (generalsRoot == ARGUMENT_ROOT_OK)
	{
		if (!isFolder( generalsArgument ))
			choice.problem = "\"" + generalsArgument + "\" is not a folder.";
		else if (!isGeneralsFolder( generalsArgument ))
			choice.problem = "\"" + generalsArgument + "\" is not the original Command & Conquer Generals folder: "
				"it has no " + std::string( BASE_GAME_ARCHIVE ) + ".";
		if (!choice.problem.empty())
			return false;
		choice.generals = realOf( generalsArgument );
	}

	// 1. -root: what the caller named, and the only answer a start with one gets.  A broken -root ends
	//    the start with the reason instead of falling through to a folder the player did not name.
	std::string argument;
	const ArgumentRoot root = argumentRoot( request.arguments, argument );
	if (root != ARGUMENT_ROOT_ABSENT)
	{
		if (root == ARGUMENT_ROOT_WITHOUT_FOLDER)
			choice.problem = "The -root option needs the game's folder after it: -root <folder>.";
		else if (root == ARGUMENT_ROOT_EMPTY)
			choice.problem = "The -root option was given an empty folder.";
		else if (!isFolder( argument ))
			choice.problem = PosixInstallCheckMessage( INSTALL_NOT_A_FOLDER, argument );
		else if (zh_access( argument.c_str(), R_OK | X_OK ) != 0)
			choice.problem = "\"" + argument + "\" cannot be read: " + strerror( errno )
				+ ".  The game runs from the files in that folder.";
		else
		{
			// Android passes validateAgainstRegistry=false: the staged copy the launcher handed
			// over must hold the base game itself, exactly as GameFolderValidator required before
			// it was copied.  A registry entry from a desktop install would accept a staged copy
			// the engine cannot read.
			const std::string validationRegistry =
				request.validateAgainstRegistry ? request.registryFile : std::string();
			const PosixInstallCheck check = request.validateArgumentRoot
				? PosixCheckInstallFolderWith( argument, std::vector<std::string>(), validationRegistry,
					choice.generals )
				: INSTALL_OK;
			if (check != INSTALL_OK)
				choice.problem = PosixInstallCheckMessage( check, argument );
		}

		if (!choice.problem.empty())
		{
#if defined(ZH_PLATFORM_ANDROID)
			LOGE( "-root rejected: %s", choice.problem.c_str() );
#endif
			return false;
		}
		choice.root = argument;
		choice.source = ROOT_FROM_ARGUMENT;
		// The engine finds a separately chosen base game through Registry.ini's Generals\\InstallPath
		// (Win32BIGFileSystem::init), so record it when the launcher supplied one.
		choice.writeGeneralsInstallPath = !choice.generals.empty();
#if defined(ZH_PLATFORM_ANDROID)
		LOGI( "-root accepted: %s", choice.root.c_str() );
#endif
		return true;
	}

#if defined(ZH_PLATFORM_ANDROID)
	// Android: the launcher picked the folder, validated it and staged it into the app's own storage, and
	// hands that staged copy over as -root.  Nothing else knows where the game is - no known places, no
	// dialog, no remembered path - so a start without a usable -root stops here and says so.  It never
	// opens the obsolete picker, waits on a callback from the UI thread, or plays from an unrelated folder.
	choice.problem = "Zero Hour Reforged was started without its game folder.\n\nStart the game from the "
		"launcher, which is where the folder is chosen.";
	LOGE( "%s", choice.problem.c_str() );
	return false;
#else
	// 2. Registry.ini's InstallPath, while it still holds the game
	std::string registered;
	if (readRegistryValue( request.registryFile, "InstallPath", registered )
		&& PosixCheckInstallFolderWith( registered, request.forbidden, request.registryFile ) == INSTALL_OK)
	{
		choice.root = realOf( registered );
		choice.source = ROOT_FROM_REGISTRY;
		return true;
	}

	if (!request.insideAppBundle)
	{
		// 5. an unpacked build: the executable's directory, as always
		choice.root = request.executableDirectory;
		choice.source = ROOT_FROM_EXECUTABLE;
		return !choice.root.empty();
	}

	// 3. the known places, silently: nothing is written for a folder the player did not choose
	const std::vector<std::string> places = PosixKnownInstallPlaces( request.home );
	for (size_t i = 0; i < places.size(); ++i)
		if (PosixCheckInstallFolderWith( places[i], request.forbidden, request.registryFile ) == INSTALL_OK)
		{
			choice.root = realOf( places[i] );
			choice.source = ROOT_FROM_KNOWN_PLACE;
			return true;
		}

	// 4. the player's choice, asked again with the reason until it validates or they cancel
	if (request.chooser == NULL)
	{
		choice.problem = "The Zero Hour folder is not known, and there is no way to ask for it here: start the game with "
			"-root <folder>.";
		return false;
	}
	std::string why;
	for (;;)
	{
		std::string chosen;
		if (!request.chooser( CHOOSE_ZERO_HOUR, why, chosen, request.chooserContext ))
		{
			choice.problem = "No Zero Hour folder was chosen, so the game will close.\n\nStart it again to choose the "
				"folder where Command & Conquer Generals Zero Hour is installed.";
			return false;
		}
		const PosixInstallCheck check = PosixCheckInstallFolderWith( chosen, request.forbidden, request.registryFile );
		if (check == INSTALL_OK)
		{
			choice.root = realOf( chosen );
			choice.source = ROOT_FROM_CHOOSER;
			choice.writeInstallPath = true;
			return true;
		}
		if (check == INSTALL_NO_BASE_GAME)
		{
			// Zero Hour, with its base game somewhere the game does not look: ask for that folder too
			std::string generalsWhy = "\"" + chosen + "\" holds Zero Hour. It also needs the original Command & Conquer "
				"Generals, which is not inside it or beside it.\n\nChoose the folder Generals is installed in, the one "
				"with Textures.big in it.";
			for (;;)
			{
				std::string generals;
				if (!request.chooser( CHOOSE_GENERALS, generalsWhy, generals, request.chooserContext ))
				{
					choice.problem = "No Command & Conquer Generals folder was chosen, so the game will close.\n\nStart "
						"it again to choose the Zero Hour folder and then the Generals folder.";
					return false;
				}
				bool forbidden = false;
				for (size_t i = 0; i < request.forbidden.size(); ++i)
					forbidden = forbidden || isInside( realOf( generals ), realOf( request.forbidden[i] ) );
				if (!forbidden && isFolder( realOf( generals ) ) && isGeneralsFolder( realOf( generals ) ))
				{
					choice.root = realOf( chosen );
					choice.generals = realOf( generals );
					choice.source = ROOT_FROM_CHOOSER;
					choice.writeInstallPath = true;
					choice.writeGeneralsInstallPath = true;
					return true;
				}
				generalsWhy = forbidden ? PosixInstallCheckMessage( INSTALL_INSIDE_THE_APP, generals )
					: "\"" + generals + "\" is not the original Command & Conquer Generals folder: it has no "
					"Textures.big.\n\nChoose the folder Generals is installed in, the one with Textures.big in it.";
			}
		}
		why = PosixInstallCheckMessage( check, chosen );
	}
#endif
}

std::vector<std::string> PosixInstallArguments( int argc, char *const argv[] )
{
	std::vector<std::string> arguments;
	if (argv == NULL)
		return arguments;
	for (int i = 1; i < argc; ++i)
		arguments.push_back( argv[i] != NULL ? argv[i] : "" );
	return arguments;
}
