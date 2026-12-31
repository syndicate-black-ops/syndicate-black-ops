// The SDK initializes the same four background textures on every child panel.
// Keep the first forced load of each per layout, including after a video restart.
#pragma once

#include <string.h>

class WorldScreenCorners
{
public:
	WorldScreenCorners() : previous(active) { active = this; }
	~WorldScreenCorners() { active = previous; }
	WorldScreenCorners(const WorldScreenCorners &) = delete;
	WorldScreenCorners &operator=(const WorldScreenCorners &) = delete;

	// Called only for SDK defaults. Explicit Texture1..4 settings still reload.
	static bool Reuse(const char *name, int id)
	{
		if (!active || id < 0)
			return false;
		constexpr char prefix[] = SOURCE_SDK_GFX_PATH "/800corner";
		constexpr int length = sizeof(prefix) - 1;
		if (strncmp(name, prefix, length) || name[length] < '1' || name[length] > '4' || name[length + 1])
			return false;

		int &loaded = active->ids[name[length] - '1'];
		if (loaded == id)
			return true;
		loaded = id;
		return false;
	}

private:
	// VGUI constructs panels synchronously on the UI thread.
	inline static WorldScreenCorners *active = nullptr;
	WorldScreenCorners *previous;
	int ids[4] = { -1, -1, -1, -1 };
};
