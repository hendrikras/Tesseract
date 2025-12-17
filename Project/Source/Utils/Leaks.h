#pragma once

#ifdef _DEBUG
#ifdef _WIN32
#define MYDEBUG_NEW new (_NORMAL_BLOCK, __FILE__, __LINE__)
#else
#define MYDEBUG_NEW new
#endif
// Replace _NORMAL_BLOCK with _CLIENT_BLOCK if you want the
// allocations to be of _CLIENT_BLOCK type
#else
#define MYDEBUG_NEW new
#endif

#if defined(_WIN32)
#define _CRTDBG_MAP_ALLOC
#include <cstdlib>
#include <crtdbg.h>

#ifdef _DEBUG
#define new MYDEBUG_NEW
#endif

#else
#include <cstdlib>
#endif