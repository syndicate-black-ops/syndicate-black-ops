//========= SBO world screens: the arrows of the other players =========//
//
// Another player who aims at a world screen has an arrow on it, at the spot he aims at. Nothing is sent for it: his
// place, his angles and whether he is ducked are in his entity, as it is drawn (worldscreen.cpp). Here is what has to be
// worked out from them: the height of his eyes, and the arrow's square on the screen, cut off at the screen's edges.
//
// Plain C++ without the game's headers: also built by tests/worldscreen_cursors.
//===============================================================//

#ifndef SBO_WORLDSCREEN_CURSORS_H
#define SBO_WORLDSCREEN_CURSORS_H

#include <math.h>

#include <vector>

namespace worldscreen
{
const float CURSOR_VIEW_SIZE = 0.04f; // the arrow's size for each unit of its player's distance: about what his own arrow
                                      // covers in his view (32 of 1080 lines)
const float CURSOR_MAX_PART = 0.33f;  // of the screen's shorter side
const float CURSOR_LIFT = 0.1f;       // units in front of the screen
const float CURSOR_OPACITY = 0.55f;   // the player's own arrow, at the center of his view, is the solid one

// The angles a player looks along, from his entity's: the server sends a third of the pitch, turned around
inline void ViewAngles(const float *entity, float *view)
{
	view[0] = entity[0] * -3.0f;
	view[1] = entity[1];
	view[2] = 0;
}

// The height of a player's eyes. Others are only sent "ducked" or not, at the end of a duck, and with the newest state,
// while he is drawn where he was interp seconds ago. His origin jumps with it, by the hull's 18 units, in one frame or in
// several. So for the time of a duck the eyes go to their new height at a limited speed, however the two fall together.
struct PlayerEye
{
	bool known = false;
	bool ducked = false; // as received
	double changed = -1000, last = 0;
	float z = 0;
};

const float EYE_STANDING = 28.0f; // above the origin (VEC_VIEW, VEC_DUCK_VIEW)
const float EYE_DUCKED = 12.0f;
const float EYE_SPEED = 200.0f;   // units a second (a duck on the ground: 34 units)
const double EYE_TIME = 0.3;      // seconds from the change as he is drawn: the 34 units and some reserve

inline float EyeZ(PlayerEye &e, float originZ, bool ducked, double now, double interp)
{
	const double dt = now - e.last;
	const bool follows = e.known && dt >= 0 && dt <= 0.5; // else first seen, or back in sight
	if (!follows)
	{
		e = PlayerEye();
		e.known = true;
	}
	else if (ducked != e.ducked)
		e.changed = now;
	e.ducked = ducked;
	e.last = now;

	const bool drawn = now - e.changed < interp ? !ducked : ducked;
	const float z = originZ + (drawn ? EYE_DUCKED : EYE_STANDING);
	const float step = EYE_SPEED * (float)dt;
	if (now - e.changed < interp + EYE_TIME && fabsf(z - e.z) > step)
		e.z += z > e.z ? step : -step;
	else
		e.z = z;
	return e.z;
}

// The arrow's square on a flat, convex polygon (a screen's quad, or a bound screen's face): from the tip `size` units
// along right and down (unit vectors in its plane), not more than CURSOR_MAX_PART of the polygon, cut off at its edges.
// xyz: corners (3 floats each), uv: the picture's coordinates (2 each, from its top-left corner). False: nothing is left.
inline bool CutCursor(const float *poly, int count, const float *tip, const float *right, const float *down, float size,
    std::vector<float> &xyz, std::vector<float> &uv)
{
	xyz.clear();
	uv.clear();
	if (count < 3)
		return false;

	// in the arrow's own coordinates: a = along right, b = along down, from the tip (right and down can be at an angle:
	// a face's texture axes)
	const float rd = right[0] * down[0] + right[1] * down[1] + right[2] * down[2];
	const float det = 1.0f - rd * rd;
	if (det < 1e-4f)
		return false;
	std::vector<float> edge(count * 2);
	float mina = 0, maxa = 0, minb = 0, maxb = 0, ca = 0, cb = 0;
	for (int i = 0; i < count; i++)
	{
		float dr = 0, dd = 0;
		for (int k = 0; k < 3; k++)
		{
			const float d = poly[i * 3 + k] - tip[k];
			dr += d * right[k];
			dd += d * down[k];
		}
		const float a = (dr - dd * rd) / det, b = (dd - dr * rd) / det;
		edge[i * 2] = a;
		edge[i * 2 + 1] = b;
		if (i == 0 || a < mina) mina = a;
		if (i == 0 || a > maxa) maxa = a;
		if (i == 0 || b < minb) minb = b;
		if (i == 0 || b > maxb) maxb = b;
		ca += a / count;
		cb += b / count;
	}
	size = fminf(size, CURSOR_MAX_PART * fminf(maxa - mina, maxb - minb));
	if (size <= 0)
		return false;

	std::vector<float> in = { 0, 0, size, 0, size, size, 0, size }, out;
	for (int i = 0; i < count && !in.empty(); i++)
	{
		const float *p = &edge[i * 2], *q = &edge[((i + 1) % count) * 2];
		const float ex = q[0] - p[0], ey = q[1] - p[1];
		if (ex * ex + ey * ey < 1e-8f)
			continue;
		// positive on the side of the polygon's middle, whichever way its corners run
		const float sign = ex * (cb - p[1]) - ey * (ca - p[0]) < 0 ? -1.0f : 1.0f;
		out.clear();
		const size_t n = in.size() / 2;
		for (size_t k = 0; k < n; k++)
		{
			const float *u = &in[k * 2], *v = &in[((k + 1) % n) * 2];
			const float du = sign * (ex * (u[1] - p[1]) - ey * (u[0] - p[0]));
			const float dv = sign * (ex * (v[1] - p[1]) - ey * (v[0] - p[0]));
			if (du >= 0)
			{
				out.push_back(u[0]);
				out.push_back(u[1]);
			}
			if ((du >= 0) != (dv >= 0))
			{
				const float t = du / (du - dv);
				out.push_back(u[0] + (v[0] - u[0]) * t);
				out.push_back(u[1] + (v[1] - u[1]) * t);
			}
		}
		in.swap(out);
	}
	if (in.size() < 6)
		return false;

	for (size_t k = 0; k + 1 < in.size(); k += 2)
	{
		for (int i = 0; i < 3; i++)
			xyz.push_back(tip[i] + right[i] * in[k] + down[i] * in[k + 1]);
		uv.push_back(in[k] / size);
		uv.push_back(in[k + 1] / size);
	}
	return true;
}

// The arrow's picture, a TGA file: 32 bits a pixel, not packed. rgba: top row first, its alpha times opacity.
inline bool ReadCursorPicture(const unsigned char *data, int size, float opacity, std::vector<unsigned char> &rgba,
    int &wide, int &tall)
{
	const int HEADER = 18;
	if (!data || size < HEADER || data[1] != 0 || data[2] != 2 || data[16] != 32)
		return false;
	wide = data[12] | data[13] << 8;
	tall = data[14] | data[15] << 8;
	const int start = HEADER + data[0];
	if (wide <= 0 || tall <= 0 || wide > 512 || tall > 512 || size - start < wide * tall * 4)
		return false;
	const bool topFirst = (data[17] & 0x20) != 0;
	rgba.resize(wide * tall * 4);
	for (int y = 0; y < tall; y++)
	{
		const unsigned char *in = data + start + (topFirst ? y : tall - 1 - y) * wide * 4;
		unsigned char *out = &rgba[y * wide * 4];
		for (int x = 0; x < wide; x++, in += 4, out += 4)
		{
			out[0] = in[2];
			out[1] = in[1];
			out[2] = in[0];
			out[3] = (unsigned char)(in[3] * opacity + 0.5f);
		}
	}
	return true;
}
} // namespace worldscreen

#endif // SBO_WORLDSCREEN_CURSORS_H
