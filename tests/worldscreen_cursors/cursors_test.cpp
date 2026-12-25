// Offline test of src/cl_dll/worldscreen/worldscreen_cursors.h (see run_test.sh).

#include "worldscreen_cursors.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include <algorithm>
#include <vector>

using namespace worldscreen;

static int s_iChecks = 0, s_iFailed = 0;

#define CHECK(ok, ...)                                                                                                 \
	do                                                                                                                 \
	{                                                                                                                  \
		s_iChecks++;                                                                                                   \
		if (!(ok))                                                                                                     \
		{                                                                                                              \
			s_iFailed++;                                                                                               \
			printf("FAIL line %d: ", __LINE__);                                                                        \
			printf(__VA_ARGS__);                                                                                       \
			printf("\n");                                                                                              \
		}                                                                                                              \
	} while (0)

static float Random(float lo, float hi)
{
	return lo + (hi - lo) * (float)rand() / (float)RAND_MAX;
}

// the engine's AngleVectors, forward only
static void Forward(const float *angles, float *fwd)
{
	const float p = angles[0] * (float)M_PI / 180, y = angles[1] * (float)M_PI / 180;
	fwd[0] = cosf(p) * cosf(y);
	fwd[1] = cosf(p) * sinf(y);
	fwd[2] = -sinf(p);
}

// as the server sends them: angles in 16 bits, origins in steps of 1/32 unit
static float SentAngle(float a)
{
	return (float)((int)lrintf(a * 65536 / 360) & 65535) * 360 / 65536;
}

static float SentOrigin(float o)
{
	return (float)(int)(o * 32) / 32;
}

// A screen of 64 x 64 units and 512 x 512 pixels in the plane x = 0, looked at from x < 0
static void Exactness()
{
	std::vector<float> off;
	for (int n = 0; n < 200000; n++)
	{
		const bool ducked = n & 1;
		const float origin[3] = { Random(-128, -20), Random(-60, 60), Random(-40, 20) };
		const float eye[3] = { origin[0], origin[1], origin[2] + (ducked ? EYE_DUCKED : EYE_STANDING) };
		const float aim[3] = { 0, Random(-32, 32), Random(-32, 32) };
		const float dx = aim[0] - eye[0], dy = aim[1] - eye[1], dz = aim[2] - eye[2];
		const float view[3] = { -atan2f(dz, sqrtf(dx * dx + dy * dy)) * 180 / (float)M_PI,
			atan2f(dy, dx) * 180 / (float)M_PI, 0 };

		// the entity: a third of the pitch, turned around
		const float entity[3] = { SentAngle(view[0] / -3), SentAngle(view[1]), 0 };
		float seen[3], fwd[3];
		ViewAngles(entity, seen);
		Forward(seen, fwd);
		PlayerEye e;
		const float from[3] = { SentOrigin(origin[0]), SentOrigin(origin[1]),
			EyeZ(e, SentOrigin(origin[2]), ducked, 1.0, 0.1) };
		const float t = -from[0] / fwd[0];
		const float y = from[1] + fwd[1] * t - aim[1], z = from[2] + fwd[2] * t - aim[2];
		off.push_back(sqrtf(y * y + z * z) * 512 / 64);
	}
	std::sort(off.begin(), off.end());
	const float usual = off[off.size() * 99 / 100], worst = off.back();
	printf("off by: 99 of 100 aims %.2f pixels at most, the worst %.2f\n", usual, worst);
	CHECK(usual < 1.0f, "99 of 100 aims within %.2f pixels", usual);
	CHECK(worst < 3.0f, "the worst aim is %.2f pixels off", worst);
}

// Ducking and standing up, 100 frames a second: the drawn origin moves by 18 units with the hull, at once or over some
// frames, a little before or after the time the client expects; the eyes never jump
static void Duck()
{
	const double interp = 0.1;
	for (int late = -4; late <= 4; late++)
	{
		for (int frames = 1; frames <= 5; frames += 2)
		{
			PlayerEye e;
			float last = 0;
			for (int f = 0; f < 400; f++)
			{
				const bool ducked = f >= 100 && f < 250;
				const float down = fminf(fmaxf((f - 109 - late) / (float)frames, 0), 1);
				const float up = fminf(fmaxf((f - 259 - late) / (float)frames, 0), 1);
				const float z = EyeZ(e, -18 * (down - up), ducked, 5 + f * 0.01, interp);
				if (f > 0)
					CHECK(fabsf(z - last) <= EYE_SPEED * 0.01f + 0.01f, "%d frames late, frame %d: the eyes jump by %.2f",
					    late, f, z - last);
				if (f < 100 || f >= 300)
					CHECK(fabsf(z - 28) < 0.01f, "frame %d: standing eyes at %.2f", f, z);
				if (f >= 150 && f < 250)
					CHECK(fabsf(z + 6) < 0.01f, "frame %d: ducked eyes at %.2f", f, z);
				last = z;
			}
		}
	}

	// without a duck the eyes are where the origin is, however fast he goes (a lift, a fall, a teleport)
	PlayerEye e;
	for (int f = 0; f < 100; f++)
		CHECK(EyeZ(e, f * -20.0f, false, f * 0.01, interp) == f * -20.0f + 28, "frame %d: a fall", f);

	// a second view in the same frame (the spectator's inset) changes nothing
	PlayerEye a, b;
	for (int f = 0; f < 100; f++)
	{
		const double now = f * 0.02;
		const bool ducked = f >= 20;
		const float once = EyeZ(a, 0, ducked, now, interp);
		EyeZ(b, 0, ducked, now, interp);
		CHECK(EyeZ(b, 0, ducked, now, interp) == once, "frame %d: a second view moves the eyes", f);
	}

	// out of sight for a while, or a demo that jumps back: at the right height at once
	CHECK(EyeZ(e, 0, true, 100, interp) == 12, "back in sight, ducked");
	CHECK(EyeZ(e, 0, false, 3, interp) == 28, "back in time, standing");
}

static const float RIGHT[3] = { 0, -1, 0 }, DOWN[3] = { 0, 0, -1 };

static float Area(const std::vector<float> &uv)
{
	float sum = 0;
	const size_t n = uv.size() / 2;
	for (size_t i = 0; i < n; i++)
	{
		const size_t k = (i + 1) % n;
		sum += uv[i * 2] * uv[k * 2 + 1] - uv[k * 2] * uv[i * 2 + 1];
	}
	return fabsf(sum) / 2;
}

static void Cut()
{
	// 64 x 32 units in the plane x = 10, y from 32 (left) to -32 (right), z from 16 to -16, both directions around
	const float quad[2][12] = {
		{ 10, 32, 16, 10, -32, 16, 10, -32, -16, 10, 32, -16 },
		{ 10, 32, 16, 10, 32, -16, 10, -32, -16, 10, -32, 16 },
	};
	std::vector<float> xyz, uv;
	for (const auto &q : quad)
	{
		const float middle[3] = { 10, 0, 0 };
		CHECK(CutCursor(q, 4, middle, RIGHT, DOWN, 4, xyz, uv), "an arrow in the middle");
		CHECK(xyz.size() == 12 && fabsf(Area(uv) - 1) < 1e-4f, "the whole arrow in the middle");
		CHECK(xyz[0] == 10 && xyz[1] == 0 && xyz[2] == 0 && uv[0] == 0 && uv[1] == 0, "the tip at the aimed spot");

		const float nearRight[3] = { 10, -30, 0 };
		CHECK(CutCursor(q, 4, nearRight, RIGHT, DOWN, 4, xyz, uv), "an arrow near the right edge");
		CHECK(fabsf(Area(uv) - 0.5f) < 1e-3f, "half of it is left: %.3f", Area(uv));

		const float corner[3] = { 10, -31, -15 };
		CHECK(CutCursor(q, 4, corner, RIGHT, DOWN, 4, xyz, uv), "an arrow in the bottom right corner");
		CHECK(fabsf(Area(uv) - 0.0625f) < 1e-3f, "a sixteenth of it is left: %.4f", Area(uv));

		CHECK(CutCursor(q, 4, middle, RIGHT, DOWN, 500, xyz, uv), "an arrow from far away");
		float low = 0;
		for (size_t i = 2; i < xyz.size(); i += 3)
			low = fminf(low, xyz[i]);
		CHECK(fabsf(low + 32 * CURSOR_MAX_PART) < 0.01f, "not more than a third of the screen: %.2f", low);

		for (int n = 0; n < 20000; n++)
		{
			const float tip[3] = { 10, Random(-32, 32), Random(-16, 16) };
			if (!CutCursor(q, 4, tip, RIGHT, DOWN, Random(0.5f, 20), xyz, uv))
				continue;
			bool inside = xyz.size() / 3 == uv.size() / 2;
			for (size_t i = 0; i + 2 < xyz.size(); i += 3)
				inside = inside && fabsf(xyz[i] - 10) < 1e-3f && fabsf(xyz[i + 1]) < 32.001f && fabsf(xyz[i + 2]) < 16.001f;
			for (float c : uv)
				inside = inside && c > -1e-4f && c < 1.0001f;
			CHECK(inside, "an arrow at %.2f %.2f leaves the screen", tip[1], tip[2]);
		}
	}

	// a bound screen's face with six corners whose texture runs at an angle
	const float s = sqrtf(0.5f), r[3] = { 0, -s, -s }, d[3] = { 0, 0.3f / 1.044031f, -1 / 1.044031f };
	float hexagon[18];
	for (int i = 0; i < 6; i++)
	{
		hexagon[i * 3] = 10;
		hexagon[i * 3 + 1] = 20 * cosf(i * (float)M_PI / 3);
		hexagon[i * 3 + 2] = 20 * sinf(i * (float)M_PI / 3);
	}
	for (int n = 0; n < 20000; n++)
	{
		const float a = Random(0, 6.28f), len = Random(0, 17);
		const float tip[3] = { 10, len * cosf(a), len * sinf(a) };
		if (!CutCursor(hexagon, 6, tip, r, d, 5, xyz, uv))
			continue;
		bool inside = true;
		for (size_t i = 0; i + 2 < xyz.size(); i += 3)
		{
			for (int k = 0; k < 6; k++)
			{
				const float m = (k + 0.5f) * (float)M_PI / 3; // the middle of this side, 17.32 units out
				inside = inside && xyz[i + 1] * cosf(m) + xyz[i + 2] * sinf(m) < 17.33f;
			}
		}
		CHECK(inside, "an arrow at %.2f %.2f leaves the hexagon", tip[1], tip[2]);
	}

	const float tip[3] = { 10, 0, 0 };
	CHECK(!CutCursor(quad[0], 4, tip, RIGHT, RIGHT, 4, xyz, uv), "axes without a plane give no arrow");
	CHECK(!CutCursor(quad[0], 2, tip, RIGHT, DOWN, 4, xyz, uv), "two corners give no arrow");
	CHECK(!CutCursor(quad[0], 4, tip, RIGHT, DOWN, 0, xyz, uv), "no size, no arrow");
}

static void Picture(const char *path)
{
	std::vector<unsigned char> file;
	FILE *f = fopen(path, "rb");
	CHECK(f != nullptr, "cannot read %s", path);
	if (!f)
		return;
	unsigned char buf[4096];
	for (size_t n; (n = fread(buf, 1, sizeof(buf), f)) > 0;)
		file.insert(file.end(), buf, buf + n);
	fclose(f);

	std::vector<unsigned char> rgba;
	int wide = 0, tall = 0;
	CHECK(ReadCursorPicture(file.data(), (int)file.size(), CURSOR_OPACITY, rgba, wide, tall), "the shipped picture");
	if (rgba.empty())
		return;
	int most = 0, seen = 0, left = wide, top = tall;
	for (int y = 0; y < tall; y++)
	{
		for (int x = 0; x < wide; x++)
		{
			const int a = rgba[(y * wide + x) * 4 + 3];
			most = a > most ? a : most;
			if (a <= 40)
				continue;
			seen++;
			left = x < left ? x : left;
			top = y < top ? y : top;
		}
	}
	printf("picture: %d x %d, %d pixels seen, from %d %d, opacity up to %d of 255\n", wide, tall, seen, left, top, most);
	CHECK(most >= 125 && most <= 155, "half transparent: %d of 255", most);
	CHECK(seen > 0 && left <= wide / 8 && top <= tall / 8, "the tip is in the top left corner: %d %d", left, top);

	// cut short, packed, other depth: refused without reading past the end
	for (size_t n = 0; n < file.size(); n += 97)
	{
		const std::vector<unsigned char> part(file.begin(), file.begin() + n);
		std::vector<unsigned char> out;
		int w, t;
		if (n < (size_t)(18 + file[0] + wide * tall * 4))
			CHECK(!ReadCursorPicture(part.data(), (int)n, 1, out, w, t), "%d bytes of the file", (int)n);
	}
	std::vector<unsigned char> other = file;
	other[2] = 10;
	CHECK(!ReadCursorPicture(other.data(), (int)other.size(), 1, rgba, wide, tall), "a packed picture");
	other = file;
	other[16] = 24;
	CHECK(!ReadCursorPicture(other.data(), (int)other.size(), 1, rgba, wide, tall), "24 bits a pixel");
	CHECK(!ReadCursorPicture(nullptr, 0, 1, rgba, wide, tall), "no file");
}

int main(int argc, char **argv)
{
	srand(1);
	Exactness();
	Duck();
	Cut();
	if (argc > 1)
		Picture(argv[1]);
	else
		CHECK(false, "the path of the arrow's picture is missing");
	printf("%s: %d of %d checks passed\n", s_iFailed ? "FAIL" : "OK", s_iChecks - s_iFailed, s_iChecks);
	return s_iFailed ? 1 : 0;
}
