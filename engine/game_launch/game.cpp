/*
game.cpp -- executable to run Xash Engine
Copyright (C) 2011 Uncle Mike

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.
*/

#include "build.h"

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <stdarg.h>

#if XASH_POSIX
	#include <dlfcn.h>
	#include <strings.h>
	#if XASH_APPLE
		#define XASHLIB     "libxash.dylib"
		#define XASHLIB_DED "libxash_ded.dylib"
	#else // !XASH_APPLE
		#define XASHLIB     "libxash.so"
		#define XASHLIB_DED "libxash_ded.so"
	#endif // !XASH_APPLE

	typedef char libchar_t;
	typedef void *HINSTANCE;
#elif XASH_WIN32
	#define WIN32_LEAN_AND_MEAN
	#include <windows.h>
	#include <shellapi.h> // CommandLineToArgvW
	#define XASHLIB L"xash.dll"
	#define XASHLIB_DED L"xash_ded.dll"
	#define SDL2LIB L"SDL2.dll"
	#define strcasecmp _stricmp
	typedef wchar_t libchar_t;
	extern "C"
	{
	// Enable NVIDIA High Performance Graphics while using Integrated Graphics.
	__declspec(dllexport) DWORD NvOptimusEnablement = 0x00000001;

	// Enable AMD High Performance Graphics while using Integrated Graphics.
	__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
	}
#else
	#error // port me!
#endif

#ifndef XASH_GAMEDIR
	#define XASH_GAMEDIR "valve" // !!! Replace with your default (base) game directory !!!
#endif

#define XASH_WIDEN2( x ) L##x
#define XASH_WIDEN( x ) XASH_WIDEN2( x )
#define XASH_GAMEDIR_W XASH_WIDEN( XASH_GAMEDIR )

typedef void (*pfnChangeGame)( const char *progname );
typedef int  (*pfnInit)( int argc, char **argv, const char *progname, int bChangeGame, pfnChangeGame func );
typedef void (*pfnShutdown)( void );

typedef struct engine_s
{
	HINSTANCE hInstance;
	pfnInit Host_Main;
	pfnShutdown Host_Shutdown;
} engine_t;

static void Launch_Error( const char *szFmt, ... )
{
	static char	buffer[16384];	// must support > 1k messages
	va_list		args;

	va_start( args, szFmt );
	vsnprintf( buffer, sizeof(buffer), szFmt, args );
	va_end( args );

#if XASH_WIN32
	MessageBoxA( NULL, buffer, "Eyetek", MB_OK | MB_ICONERROR );
#else
	fprintf( stderr, "Xash Error: %s\n", buffer );
#endif

	exit( 1 );
}

#if XASH_WIN32
static const char *GetStringLastError()
{
	static char buf[1024];

	FormatMessageA( FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
		NULL, GetLastError(), MAKELANGID( LANG_ENGLISH, SUBLANG_DEFAULT ),
		buf, sizeof( buf ), NULL );

	return buf;
}
#endif

static bool Sys_TryLoadEngine( engine_t *engine, const libchar_t *name, char *error, size_t size )
{
#if XASH_WIN32
	// only the client engine depends on SDL2
	if( !wcscmp( name, XASHLIB ))
	{
		HMODULE hSDL = LoadLibraryExW( SDL2LIB, NULL, LOAD_LIBRARY_AS_DATAFILE );

		if( !hSDL )
		{
			snprintf( error, size, "Unable to load %ls: %s", SDL2LIB, GetStringLastError( ));
			return false;
		}

		FreeLibrary( hSDL );
	}

	engine->hInstance = LoadLibraryW( name );
	if( !engine->hInstance )
	{
		snprintf( error, size, "Unable to load %ls: %s", name, GetStringLastError( ));
		return false;
	}

	engine->Host_Main = (pfnInit)GetProcAddress( engine->hInstance, "Host_Main" );

	if( !engine->Host_Main )
	{
		snprintf( error, size, "%ls missed 'Host_Main' export: %s", name, GetStringLastError( ));
		FreeLibrary( engine->hInstance );
		engine->hInstance = NULL;
		return false;
	}

	engine->Host_Shutdown = (pfnShutdown)GetProcAddress( engine->hInstance, "Host_Shutdown" );
#elif XASH_POSIX
	// keep engine dependencies (SDL, etc.) out of the global scope so they never leak into game libraries
	engine->hInstance = dlopen( name, RTLD_NOW | RTLD_LOCAL );
	if( !engine->hInstance )
	{
		snprintf( error, size, "Unable to load %s: %s", name, dlerror( ));
		return false;
	}

	engine->Host_Main = (pfnInit)dlsym( engine->hInstance, "Host_Main" );

	if( !engine->Host_Main )
	{
		snprintf( error, size, "%s missed 'Host_Main' export: %s", name, dlerror( ));
		dlclose( engine->hInstance );
		engine->hInstance = NULL;
		return false;
	}

	engine->Host_Shutdown = (pfnShutdown)dlsym( engine->hInstance, "Host_Shutdown" );
#else
#error "port me!"
#endif
	return true;
}

static bool Sys_CheckParm( int argc, char **argv, const char *parm )
{
	for( int i = 1; i < argc; i++ )
	{
		if( !strcasecmp( argv[i], parm ))
			return true;
	}

	return false;
}

static void Sys_LoadEngine( engine_t *engine, int argc, char **argv )
{
	// -dedicated prefers the dedicated engine, either one is a fallback for the other
	const libchar_t *first = XASHLIB, *second = XASHLIB_DED;
	char error1[1024], error2[1024];

	error1[0] = error2[0] = 0;

#if !XASH_DEDICATED
	if( Sys_CheckParm( argc, argv, "-dedicated" ))
	{
		first  = XASHLIB_DED;
		second = XASHLIB;
	}
#else // !XASH_DEDICATED
	first = XASHLIB_DED;
	second = NULL;
#endif // !XASH_DEDICATED

	if( Sys_TryLoadEngine( engine, first, error1, sizeof( error1 )))
		return;

	if( second && Sys_TryLoadEngine( engine, second, error2, sizeof( error2 )))
		return;

	Launch_Error( "%s\n%s", error1, error2 );
}

static void Sys_UnloadEngine( engine_t *engine )
{
	if( engine->Host_Shutdown )
		engine->Host_Shutdown( );

#if XASH_POSIX
	if( engine->hInstance )
		dlclose( engine->hInstance );
#else
	if( engine->hInstance )
		FreeLibrary( engine->hInstance );
#endif
}

#if XASH_WIN32
// Eyetek: where the Half-Life content comes from. A "valve" folder next to the executable wins,
// otherwise it's read from the Steam installation, which is never written to.

static bool FileExists( const wchar_t *dir, const wchar_t *file )
{
	wchar_t path[MAX_PATH * 2];

	if( _snwprintf( path, MAX_PATH * 2 - 1, L"%ls\\%ls", dir, file ) < 0 )
		return false;
	path[MAX_PATH * 2 - 1] = 0;

	const DWORD attr = GetFileAttributesW( path );
	return attr != INVALID_FILE_ATTRIBUTES && !( attr & FILE_ATTRIBUTE_DIRECTORY );
}

static bool HasHalfLife( const wchar_t *dir )
{
	// pak0.pak is from the versions older than Steam
	return FileExists( dir, XASH_GAMEDIR_W L"\\halflife.wad" ) || FileExists( dir, XASH_GAMEDIR_W L"\\pak0.pak" );
}

static bool ReadRegistry( HKEY root, const wchar_t *key, const wchar_t *value, wchar_t *out, DWORD chars )
{
	DWORD size = ( chars - 1 ) * sizeof( wchar_t ), type = 0;
	HKEY hKey;

	if( RegOpenKeyExW( root, key, 0, KEY_READ, &hKey ) != ERROR_SUCCESS )
		return false;

	const LONG result = RegQueryValueExW( hKey, value, NULL, &type, (BYTE *)out, &size );
	RegCloseKey( hKey );

	if( result != ERROR_SUCCESS || type != REG_SZ )
		return false;

	out[size / sizeof( wchar_t )] = 0;
	return out[0] != 0;
}

static bool TryLibrary( const wchar_t *library, wchar_t *out, size_t chars )
{
	if( _snwprintf( out, chars - 1, L"%ls\\steamapps\\common\\Half-Life", library ) < 0 )
		return false;
	out[chars - 1] = 0;
	return HasHalfLife( out );
}

static bool FindSteamHalfLife( wchar_t *out, size_t chars )
{
	wchar_t steam[MAX_PATH], path[MAX_PATH * 2];

	if( !ReadRegistry( HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"SteamPath", steam, MAX_PATH )
		&& !ReadRegistry( HKEY_LOCAL_MACHINE, L"SOFTWARE\\WOW6432Node\\Valve\\Steam", L"InstallPath", steam, MAX_PATH ))
		return false;

	if( TryLibrary( steam, out, chars ))
		return true;

	// games can be on other drives: "path"		"D:\\\\Steam"
	if( _snwprintf( path, MAX_PATH * 2 - 1, L"%ls\\steamapps\\libraryfolders.vdf", steam ) < 0 )
		return false;
	path[MAX_PATH * 2 - 1] = 0;

	FILE *f = _wfopen( path, L"rb" );
	if( !f )
		return false;

	char line[2048];
	bool found = false;
	while( !found && fgets( line, sizeof( line ), f ))
	{
		char *p = strstr( line, "\"path\"" );
		if( !p || !( p = strchr( p + 6, '"' )))
			continue;

		char value[1024];
		size_t len = 0;
		for( p++; *p && *p != '"' && len < sizeof( value ) - 1; p++ )
		{
			if( *p == '\\' && p[1] )
				p++;
			value[len++] = *p;
		}
		value[len] = 0;

		wchar_t library[MAX_PATH];
		if( MultiByteToWideChar( CP_UTF8, 0, value, -1, library, MAX_PATH ))
			found = TryLibrary( library, out, chars );
	}

	fclose( f );
	return found;
}

static void Sys_FindGameContent( int argc, char **argv )
{
	wchar_t dir[MAX_PATH], found[MAX_PATH * 2];

	// -game can also be something that doesn't need Half-Life, but then it has to be told explicitly
	if( Sys_CheckParm( argc, argv, "-rodir" ) || GetEnvironmentVariableW( L"XASH3D_RODIR", NULL, 0 ) > 0 )
		return;

	const DWORD len = GetModuleFileNameW( NULL, dir, MAX_PATH );
	if( !len || len >= MAX_PATH )
		return;
	wchar_t *slash = wcsrchr( dir, L'\\' );
	if( slash )
		*slash = 0;

	// shortcuts and other programs may start us from anywhere
	SetCurrentDirectoryW( dir );

	if( HasHalfLife( dir ))
		return;

	if( !FindSteamHalfLife( found, MAX_PATH * 2 ))
	{
		Launch_Error( "Half-Life was not found.\n\n"
			"Either install Half-Life with Steam, or copy the \"" XASH_GAMEDIR "\" folder of your Half-Life "
			"into the folder of Eyetek and let it merge with the one that is already there." );
	}

	// The engine expects UTF-8 and reads the variable in the ANSI code page. Short names have no such problem
	for( const wchar_t *c = found; *c; c++ )
	{
		if( *c > 127 )
		{
			wchar_t shortpath[MAX_PATH * 2];
			const DWORD shortlen = GetShortPathNameW( found, shortpath, MAX_PATH * 2 );
			if( shortlen && shortlen < MAX_PATH * 2 )
				wcscpy( found, shortpath );
			break;
		}
	}

	// Not a command line parameter: those with spaces don't survive the restart when a mod is picked in the menu
	SetEnvironmentVariableW( L"XASH3D_RODIR", found );
}
#endif // XASH_WIN32

static void Sys_ChangeGame( const char *progname )
{
	// presence of this function tells the engine to allow change game
	// but it's never called
	return;
}

static int Sys_Start( int argc, char **argv )
{
	engine_t engine = { 0 };
	int ret;

#if XASH_WIN32 && !XASH_DEDICATED
	Sys_FindGameContent( argc, argv );
#endif
	Sys_LoadEngine( &engine, argc, argv );
	ret = engine.Host_Main( argc, argv, XASH_GAMEDIR, 0, XASH_DISABLE_MENU_CHANGEGAME ? NULL : Sys_ChangeGame );
	Sys_UnloadEngine( &engine );

	return ret;
}

#if !XASH_WIN32
int main( int argc, char **argv )
{
	return Sys_Start( argc, argv );
}
#else
int __stdcall WinMain( HINSTANCE hInst, HINSTANCE hPrevInst, LPSTR cmdLine, int nShow )
{
	LPWSTR* lpArgv;
	int argc, ret, i;
	char **argv;

	lpArgv = CommandLineToArgvW( GetCommandLineW(), &argc );
	argv = ( char** )malloc( (argc + 2) * sizeof( char* ));

	for( i = 0; i < argc; ++i )
	{
		size_t size = wcslen(lpArgv[i]) + 1;

		// just in case, allocate some more memory
		argv[i] = ( char * )malloc( size * sizeof( wchar_t ));
		wcstombs( argv[i], lpArgv[i], size );
	}
	argv[argc] = 0;

	LocalFree( lpArgv );

	// Eyetek: the console is there for everybody, it opens with ~
	if( !Sys_CheckParm( argc, argv, "-console" ))
	{
		argv[argc++] = _strdup( "-console" );
		argv[argc] = 0;
	}

	ret = Sys_Start( argc, argv );

	for( i = 0; i < argc; ++i )
		free( argv[i] );
	free( argv );

	return ret;
}
#endif
