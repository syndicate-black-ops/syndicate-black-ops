// The engine filesystem headers live on the SDK side of the client build.
#include <FileSystem.h>
#include <tier2/tier2.h>

unsigned StaticProp_ReadHeader(const char *path, void *header, int bytes)
{
	if (!g_pFullFileSystem)
		return 0;
	FileHandle_t file = g_pFullFileSystem->Open(path, "rb");
	if (file == FILESYSTEM_INVALID_HANDLE)
		return 0;
	unsigned size = g_pFullFileSystem->Size(file);
	if (g_pFullFileSystem->Read(header, bytes, file) != bytes)
		size = 0;
	g_pFullFileSystem->Close(file);
	return size;
}
