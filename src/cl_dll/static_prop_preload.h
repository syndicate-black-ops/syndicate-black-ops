#pragma once

#include <string.h>

// Optional hints only. Recognize the quoted key/value format written by the
// map tools. Unknown syntax ends the scan and leaves normal delivery intact.
namespace prop_preload
{
inline void SkipSpace(const char *&p)
{
	while (*p && (unsigned char)*p <= ' ')
		++p;
}

inline bool Token(const char *&p, char (&out)[64])
{
	SkipSpace(p);
	if (*p != '"')
		return false;
	const char *begin = ++p;
	while (*p && *p != '"')
		++p;
	if (!*p)
		return false;
	size_t n = p++ - begin;
	if (n >= sizeof(out))
		n = 0; // never truncate a path
	memcpy(out, begin, n);
	out[n] = 0;
	return true;
}

inline bool ModelPath(const char *name)
{
	const size_t n = strlen(name);
	return n > 11 && !strncmp(name, "models/", 7) && strncmp(name, "models/editor/", 14) &&
	    !strcmp(name + n - 4, ".mdl") &&
	    name[n - 5] != '/' && !strstr(name, "//") &&
	    strspn(name, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-/") == n - 4;
}

template<int N>
int Collect(const char *p, char (&names)[N][64], int remaining)
{
	int count = 0;
	while (count < N && remaining > 0)
	{
		SkipSpace(p);
		if (*p != '{')
			break;
		++p;
		bool prop = false;
		char model[64] = {};
		for (;;)
		{
			SkipSpace(p);
			if (*p == '}')
				break;
			char key[64], value[64];
			if (!Token(p, key) || !Token(p, value))
				return count;
			if (!strcmp(key, "classname"))
				prop = !strcmp(value, "env_static");
			else if (!strcmp(key, "model"))
				strcpy(model, value);
		}
		++p;
		if (!prop)
			continue;
		--remaining;
		if (!ModelPath(model))
			continue;
		int i = 0;
		while (i < count && strcmp(model, names[i]))
			++i;
		if (i == count)
			strcpy(names[count++], model);
	}
	return count;
}
}
