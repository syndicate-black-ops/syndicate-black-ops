//========= SBO world screens: movies (worldscreen_video.h, docs/WORLD_SCREENS.md "Movie screens") =========//
//
// Clock: the client's time (GetClientTime, which follows the server's) minus the seconds the server says the movie
// has played (DEFINE), or the time the screen became active (STATE). Looping movies wrap at their length (the last
// Theora page's frame number); a movie that does not loop keeps its last frame and goes silent at its end.
//
// Picture: decoded only for screens a 3D view sees, at most once a frame per screen, by worker threads (the main
// thread only uploads finished pictures, so the frame rate does not depend on how many screens play). A screen's
// decode is a job: posted in one frame, its picture uploaded in a later one (at most WORLDSCREEN_MAX_MOVIE_UPLOADS a
// frame, longest waiting first; the next job only after the upload); meanwhile the screen keeps its last picture.
// Screens that show the same file at the same frame share one decode: the one whose decoder is nearest that frame
// decodes, the others are drawn with its texture. When the clock is more than SEEK_GAP ahead of the decoded frame
// (the screen was not looked at, a late joiner, a loop wrap), the decoder seeks to the keyframe before the clock and
// decodes from there (CVideoDecoder::SeekTo). Without a worker thread the job runs at once.
//
// Sound: one SDL2 output for every movie screen (video/video_audio.cpp: VIDEOAUDIO_SCREENS), 44100 Hz stereo,
// kept MIX_AHEAD seconds ahead. A thread opens it when the map's first movie with sound arrives (while the player
// joins); until it is open the movies play without sound, which then starts where the clock is. It stays open for the
// next maps. Each audible screen adds its Vorbis sound (the video's track or its sound file),
// resampled to 44100 (nearest), with a gain: volume (0..10, "health" as ambient_generic's) x linear falloff to
// zero at the radius x the engine's "volume"; left / right from the direction to the screen against the view's right
// vector. Flag WSCREEN_FLAG_SOUND2D: the same gain everywhere, no falloff or panning; WSCREEN_FLAG_NOSOUND: none.
// A screen's sound follows the clock: out of reach it is not decoded, and when it is more than AUDIO_SLACK away
// from where the clock says (coming into reach, a seek), stb_vorbis seeks to it.
//
// SBO world: compiled with SBO's client include paths + sbo_compat.h.
//=====================================================================================================//

#include <vector> // before cl_util.h (min / max macros)
#include <string>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include "video/video_decoder.h"

#include "hud.h"
#include "cl_util.h"

#include <math.h>
#include <string.h>

#include "video/video_audio.h"
#include "video_shared.h"	// game_shared
#include "vgui_screen_shared.h"
#include "worldscreen.h"
#include "worldscreen_gl.h"
#include "worldscreen_video.h"

extern vec3_t v_origin, v_angles; // view.cpp: last view origin / aim angles

namespace
{
const double SEEK_GAP = 0.5;      // seconds the clock may run ahead of the picture before a seek
const double AUDIO_SLACK = 0.15;  // seconds the sound may be off the clock before it seeks
const int MIX_RATE = 44100;
const double MIX_AHEAD = 0.1;     // seconds of mixed sound kept queued
const int MIX_MAX = 4096;         // frames mixed in one go
const int DECODE_PER_FRAME = 6;   // video frames one screen decodes per client frame (catching up after a seek)

// a loaded movie file, shared by the screens showing it
struct File
{
	std::string name;
	byte *data = nullptr;
	int length = 0;
	int users = 0;
};
std::vector<File> s_Files;

struct Movie
{
	bool used = false;
	char name[VIDEO_MAX_PATH] = "";
	int file = -1;                 // s_Files index
	CVideoDecoder *dec = nullptr;
	double start = 0;              // client time the movie started
	int flags = 0;
	int volume = 10;
	int radius = 1250;
	double duration = 0;
	double pictureTime = -1;       // clock position the decoder was last sent to (-1: none yet, seek first)
	bool changed = false;          // a new picture not uploaded yet
	int lastFrame = -1;            // the frame counter it was updated in
	int picFrame = -1;             // the movie frame the decoder's picture is (-1: none, or stale after a seek)
	int texFrame = -1;             // the movie frame the slot's texture shows (-1: none)
	int uploadFrame = -1;          // the frame counter of its last upload (-1: none yet)
	double jobTarget = 0;          // the job: decode up to this clock position, seeking first if jobSeek
	bool jobSeek = false;
	bool audioSynced = false;      // the sound follows the clock (false: seek before mixing it again)
	int decodes = 0, seeks = 0, audioSeeks = 0; // status
};
Movie s_Movies[WORLDSCREEN_MAX];

// A slot's decode job. Main thread: IDLE -> QUEUED (post); the worker: QUEUED -> RUNNING -> DONE; main thread: DONE
// -> IDLE (takes the result). While QUEUED or RUNNING only the worker touches the slot's decoder picture state
// (dec's Theora side, changed, picFrame, decodes, seeks); the sound side of the decoder stays on the main thread.
enum { JOB_IDLE, JOB_QUEUED, JOB_RUNNING, JOB_DONE };
std::atomic<int> s_Job[WORLDSCREEN_MAX];

// The decode workers: MAX_WORKERS threads on a processor with 8 or more threads, else one (the engine, its sound and
// the system keep the others), started with the first job, stopped by Shutdown (HUD_Shutdown). Allocated and never
// freed before the join, so nothing is destroyed under a waiting thread when the library unloads.
const int MAX_WORKERS = 2;
struct Worker
{
	std::mutex lock;
	std::condition_variable wake;
	std::deque<int> queue;
	bool quit = false;
	std::thread threads[MAX_WORKERS];
};
Worker *s_pWorker = nullptr;
bool s_bNoWorker = false;          // no thread could start: jobs run on the main thread

int s_iFrame = 0;                  // WorldScreen_Frame counter (one picture update per screen per frame)
bool s_bSoundAsked = false;        // this map has asked for the sound output: a failure is tried again on the next map
bool s_bSoundAgain = false;        // this map has asked for a new one in place of a lost one
bool s_bSoundNews = false;         // the outcome is not in the console yet
bool s_bWarnedNoDevice = false;

int LoadFile(const char *path)
{
	for (size_t i = 0; i < s_Files.size(); i++)
	{
		if (s_Files[i].users > 0 && s_Files[i].name == path)
		{
			s_Files[i].users++;
			return (int)i;
		}
	}
	int length = 0;
	byte *data = gEngfuncs.COM_LoadFile((char *)path, 5, &length);
	if (!data)
		return -1;
	if (length <= 0 || length > CVideoDecoder::MAX_FILE_BYTES)
	{
		gEngfuncs.COM_FreeFile(data);
		return -1;
	}
	size_t i = 0;
	while (i < s_Files.size() && s_Files[i].users > 0)
		i++;
	if (i == s_Files.size())
		s_Files.push_back(File());
	s_Files[i].name = path;
	s_Files[i].data = data;
	s_Files[i].length = length;
	s_Files[i].users = 1;
	return (int)i;
}

void ReleaseFile(int i)
{
	if (i < 0 || i >= (int)s_Files.size() || s_Files[i].users <= 0)
		return;
	if (--s_Files[i].users == 0)
	{
		gEngfuncs.COM_FreeFile(s_Files[i].data);
		s_Files[i] = File();
	}
}

bool Active(const Movie &m)
{
	return m.used && m.dec && (m.flags & WSCREEN_FLAG_ACTIVE);
}

// The clock's position in the movie; ended: a movie that does not loop has played to its end
double Position(const Movie &m, bool &ended)
{
	ended = false;
	double t = gEngfuncs.GetClientTime() - m.start;
	if (t < 0)
		t = 0;
	if (m.duration > 0)
	{
		if (m.flags & WSCREEN_FLAG_LOOP)
			t = fmod(t, m.duration);
		else if (t >= m.duration)
		{
			ended = true;
			t = m.duration;
		}
	}
	return t;
}

// The job of a slot (worker thread, or the main thread without one)
void RunJob(int slot)
{
	Movie &m = s_Movies[slot];
	if (m.jobSeek)
	{
		m.dec->SeekTo(m.jobTarget);
		m.seeks++;
		m.picFrame = -1; // the picture is from before the seek until a frame from the keyframe on is decoded
	}
	const int before = m.dec->FramesDecoded();
	if (m.dec->DecodeToTime(m.jobTarget, DECODE_PER_FRAME))
	{
		m.changed = true;
		m.decodes++;
		m.picFrame = m.dec->FramesDecoded() - 1;
	}
	else if (m.picFrame >= 0 && m.dec->FramesDecoded() != before)
		m.picFrame = m.dec->FramesDecoded() - 1; // repeated (or broken) frames: the same picture
}

void WorkerMain(Worker *w)
{
	for (;;)
	{
		int slot;
		{
			std::unique_lock<std::mutex> l(w->lock);
			w->wake.wait(l, [w] { return w->quit || !w->queue.empty(); });
			if (w->quit)
				return;
			slot = w->queue.front();
			w->queue.pop_front();
		}
		s_Job[slot].store(JOB_RUNNING, std::memory_order_relaxed);
		RunJob(slot);
		s_Job[slot].store(JOB_DONE, std::memory_order_release);
	}
}

// Main thread: the slot's job runs (on the worker, or at once without one)
void PostJob(int slot, double target, bool seek)
{
	Movie &m = s_Movies[slot];
	m.jobTarget = target;
	m.jobSeek = seek;
	if (!s_pWorker && !s_bNoWorker)
	{
		Worker *w = new Worker;
		const unsigned int cpus = std::thread::hardware_concurrency();
		const int want = cpus >= 8 ? MAX_WORKERS : 1;
		int started = 0;
		try
		{
			for (; started < want; started++)
				w->threads[started] = std::thread(WorkerMain, w);
		}
		catch (...)
		{
		}
		if (started > 0)
		{
			s_pWorker = w;
			worldscreen::DebugPrintf("worldscreen: %d movie decode thread(s)\n", started);
		}
		else
		{
			delete w;
			s_bNoWorker = true;
			worldscreen::DebugPrintf("worldscreen: no decode thread: movie pictures are decoded on the main thread\n");
		}
	}
	if (!s_pWorker)
	{
		RunJob(slot);
		s_Job[slot].store(JOB_DONE, std::memory_order_relaxed);
		return;
	}
	s_Job[slot].store(JOB_QUEUED, std::memory_order_relaxed);
	{
		std::lock_guard<std::mutex> l(s_pWorker->lock);
		s_pWorker->queue.push_back(slot);
	}
	s_pWorker->wake.notify_one();
}

// Main thread: the slot's job is over (DONE becomes IDLE); before its decoder is changed or deleted
void WaitIdle(int slot)
{
	for (int j = s_Job[slot].load(std::memory_order_acquire); j == JOB_QUEUED || j == JOB_RUNNING;
	     j = s_Job[slot].load(std::memory_order_acquire))
		std::this_thread::sleep_for(std::chrono::milliseconds(1));
	s_Job[slot].store(JOB_IDLE, std::memory_order_relaxed);
}

// Main thread: the job is not queued or running (a DONE result is taken: IDLE)
bool Idle(int slot)
{
	const int j = s_Job[slot].load(std::memory_order_acquire);
	if (j == JOB_DONE)
		s_Job[slot].store(JOB_IDLE, std::memory_order_relaxed);
	return j == JOB_DONE || j == JOB_IDLE;
}

// The movie frame shown at clock position t
int FrameAt(const Movie &m, double t)
{
	const double f = t * m.dec->FrameRate();
	return f > 0 ? (int)f : 0;
}

// The clock position a screen's picture should show now (a movie that ended: its last frame)
double Target(const Movie &m)
{
	bool ended;
	const double t = Position(m, ended);
	return ended ? t - 0.5 / m.dec->FrameRate() : t;
}

// Main thread, the slot's job idle: its decoder's picture into its texture
void Upload(int slot)
{
	Movie &m = s_Movies[slot];
	if (wsgl::UploadPicture(slot, m.dec->RGBA(), m.dec->Width(), m.dec->Height()))
	{
		m.texFrame = m.picFrame;
		m.changed = false;
	}
	m.uploadFrame = s_iFrame;
}

// A movie with sound is there: the sound output, opened by its thread. Once a map
void AskForSound()
{
	if (s_bSoundAsked)
		return;
	s_bSoundAsked = true;
	const int state = VideoAudio_State(VIDEOAUDIO_SCREENS);
	if (state == VIDEOAUDIO_OPEN || state == VIDEOAUDIO_OPENING)
		return;
	s_bSoundNews = true;
	VideoAudio_Open(VIDEOAUDIO_SCREENS, MIX_RATE);
}

// The sound output can be used now. Says once what became of the request.
bool SoundReady()
{
	const int state = VideoAudio_State(VIDEOAUDIO_SCREENS);
	if (state == VIDEOAUDIO_OPENING)
		return false;
	if (s_bSoundNews)
	{
		s_bSoundNews = false;
		if (state == VIDEOAUDIO_OPEN)
			worldscreen::DebugPrintf("worldscreen: sound output open after %d ms (in the background)\n",
			    VideoAudio_OpenTime(VIDEOAUDIO_SCREENS));
		else if (!s_bWarnedNoDevice)
		{
			worldscreen::Printf("worldscreen: no sound device for the movie screens: %s\n", VideoAudio_Error(VIDEOAUDIO_SCREENS));
			s_bWarnedNoDevice = true;
		}
	}
	return state == VIDEOAUDIO_OPEN;
}

float VolumeCvar()
{
	float v = gEngfuncs.pfnGetCvarFloat("volume");
	return v < 0 ? 0 : (v > 1 ? 1 : v);
}
} // namespace

namespace wsvideo
{
bool Define(int slot, const char *movie, float elapsed, int flags, int volume, int radius, int &wide, int &tall)
{
	if (slot < 0 || slot >= WORLDSCREEN_MAX)
		return false;
	Movie &m = s_Movies[slot];

	char path[VIDEO_MAX_PATH];
	if (!VideoShared_MakePath(movie, true, path, sizeof(path)))
	{
		worldscreen::DebugPrintf("worldscreen: screen %d: movie name \"%s\" refused: %s\n", slot, movie ? movie : "",
			VideoShared_NameError(movie, true));
		Remove(slot);
		return false;
	}

	// a DEFINE again for the same movie (fullupdate): keep the decoder, take the new clock and settings
	WaitIdle(slot);
	if (!(m.used && m.dec && !strcmp(m.name, path)))
	{
		Remove(slot);
		const int file = LoadFile(path);
		if (file < 0)
		{
			worldscreen::DebugPrintf("worldscreen: screen %d: %s not found\n", slot, path);
			return false;
		}
		CVideoDecoder *dec = new CVideoDecoder;
		dec->SetBottomUp(true); // OpenGL's row order: one upload (wsgl::UploadPicture)
		if (!dec->Open(s_Files[file].data, (size_t)s_Files[file].length))
		{
			worldscreen::DebugPrintf("worldscreen: screen %d: %s: %s\n", slot, path, dec->Error() ? dec->Error() : "cannot be read");
			delete dec;
			ReleaseFile(file);
			return false;
		}
		m.used = true;
		strcpy(m.name, path);
		m.file = file;
		m.dec = dec;
		m.duration = dec->Duration();
		m.pictureTime = -1;
		m.changed = false;
		m.picFrame = m.texFrame = -1;
		m.decodes = m.seeks = m.audioSeeks = 0;
	}
	m.flags = flags;
	m.volume = volume < 0 ? 0 : (volume > 10 ? 10 : volume);
	m.radius = radius < 1 ? 1 : radius;
	m.start = gEngfuncs.GetClientTime() - (elapsed > 0 ? elapsed : 0);
	m.audioSynced = false;
	if (!(flags & WSCREEN_FLAG_NOSOUND) && m.dec->AudioRate())
		AskForSound();
	wide = m.dec->Width();
	tall = m.dec->Height();
	worldscreen::DebugPrintf("worldscreen: screen %d plays %s (%dx%d, %.2f fps, %.1f s, %s%s), at %.1f s\n", slot, path, wide,
	    tall, m.dec->FrameRate(), m.duration, (flags & WSCREEN_FLAG_LOOP) ? "loop, " : "",
	    (flags & WSCREEN_FLAG_NOSOUND) || !m.dec->AudioRate() ? "no sound" : ((flags & WSCREEN_FLAG_SOUND2D) ? "2D sound" : "3D sound"),
	    elapsed);
	return true;
}

void SetFlags(int slot, int flags)
{
	if (slot < 0 || slot >= WORLDSCREEN_MAX || !s_Movies[slot].used)
		return;
	Movie &m = s_Movies[slot];
	const bool wasActive = (m.flags & WSCREEN_FLAG_ACTIVE) != 0;
	m.flags = flags;
	if (!wasActive && (flags & WSCREEN_FLAG_ACTIVE))
	{
		m.start = gEngfuncs.GetClientTime(); // started (again): from the beginning
		m.pictureTime = -1; // the next job seeks (a running one only reads its own target)
		m.audioSynced = false;
		worldscreen::DebugPrintf("worldscreen: screen %d starts %s\n", slot, m.name);
	}
}

void Remove(int slot)
{
	if (slot < 0 || slot >= WORLDSCREEN_MAX)
		return;
	WaitIdle(slot);
	Movie &m = s_Movies[slot];
	const bool wasMovie = m.used;
	delete m.dec;
	ReleaseFile(m.file);
	m = Movie();
	// its texture goes, and so does every screen's link to it (ShowTextureOf), so the next map's screen in this
	// slot starts black instead of drawing another screen's picture
	if (wasMovie)
		wsgl::ResetTarget(slot);
}

void RemoveAll()
{
	for (int i = 0; i < WORLDSCREEN_MAX; i++)
		Remove(i);
	VideoAudio_Clear(VIDEOAUDIO_SCREENS); // nothing of the last map's sound in the next one; the output stays open
	s_bSoundAsked = s_bSoundAgain = false;
}

bool IsMovie(int slot)
{
	return slot >= 0 && slot < WORLDSCREEN_MAX && s_Movies[slot].used;
}

// Two screens show the same pictures: the same file, both looping or both not, started within half a video frame of
// each other. Screens started together get their start from separate messages (the seconds played, received at
// different client times), so their starts differ by a few milliseconds; comparing frame numbers instead split such
// a screen off its group whenever a frame boundary fell between the two starts, and each split cost a keyframe seek.
bool SameGroup(const Movie &a, const Movie &b)
{
	if (a.file != b.file || (a.flags & WSCREEN_FLAG_LOOP) != (b.flags & WSCREEN_FLAG_LOOP))
		return false;
	const double rate = a.dec->FrameRate();
	return rate > 0 && fabs(a.start - b.start) < 0.5 / rate;
}

void UpdatePictures(const int *slots, int count, int maxDecodes)
{
	// this frame's screens (each once a frame, also when several 3D views see it), their frame and job state
	int list[WORLDSCREEN_MAX], frame[WORLDSCREEN_MAX], n = 0;
	bool idle[WORLDSCREEN_MAX];
	for (int i = 0; i < count && n < WORLDSCREEN_MAX; i++)
	{
		const int slot = slots[i];
		if (slot < 0 || slot >= WORLDSCREEN_MAX || !Active(s_Movies[slot]) || s_Movies[slot].lastFrame == s_iFrame)
			continue;
		Movie &m = s_Movies[slot];
		m.lastFrame = s_iFrame;
		if (!wsgl::HasContent(slot))
			m.texFrame = -1; // the texture lost its picture (new GL context) or never had one
		list[n] = slot;
		frame[n] = FrameAt(m, Target(m));
		idle[n] = Idle(slot);
		n++;
	}

	// screens showing the same file from the same start (SameGroup) are one group; per group (in list order: nearest
	// first) one screen decodes: one with a job running, else the one whose picture is nearest the frame, else the
	// nearest
	bool done[WORLDSCREEN_MAX] = {};
	int leaders[WORLDSCREEN_MAX], nLeaders = 0;
	for (int i = 0; i < n; i++)
	{
		if (done[i])
			continue;
		const Movie &first = s_Movies[list[i]];
		int lead = -1;
		for (int k = i; k < n; k++)
		{
			const Movie &m = s_Movies[list[k]];
			if (done[k] || !SameGroup(m, first))
				continue;
			if (!idle[k])
			{
				lead = k;
				break;
			}
			if (m.picFrame >= 0 && m.picFrame <= frame[k] &&
			    (lead < 0 || s_Movies[list[lead]].picFrame < m.picFrame))
				lead = k;
		}
		if (lead < 0)
			lead = i;
		Movie &l = s_Movies[list[lead]];

		// the others of the group are drawn with the leader's texture (no upload of their own); their own decoders
		// fall behind: they seek if they have to decode again
		for (int k = i; k < n; k++)
		{
			Movie &m = s_Movies[list[k]];
			if (k == lead || done[k] || !SameGroup(m, first))
				continue;
			done[k] = true;
			if (idle[k] && l.texFrame >= 0 && wsgl::TextureSlot(list[k]) != list[lead])
			{
				wsgl::ShowTextureOf(list[k], list[lead]);
				m.texFrame = -1;
				m.pictureTime = -1;
			}
		}
		done[lead] = true;
		leaders[nLeaders++] = lead;
	}

	// finished pictures into the leaders' textures: at most WORLDSCREEN_MAX_MOVIE_UPLOADS a frame (each is a copy of
	// the whole picture on the main thread), the one that waited longest first
	int waiting[WORLDSCREEN_MAX], nWaiting = 0;
	for (int j = 0; j < nLeaders; j++)
	{
		const Movie &l = s_Movies[list[leaders[j]]];
		if (idle[leaders[j]] && l.picFrame >= 0 && l.dec->RGBA() && (l.changed || l.texFrame != l.picFrame))
			waiting[nWaiting++] = leaders[j];
	}
	for (int u = 0; u < nWaiting && u < WORLDSCREEN_MAX_MOVIE_UPLOADS; u++)
	{
		int best = u;
		for (int k = u + 1; k < nWaiting; k++)
		{
			if (s_Movies[list[waiting[k]]].uploadFrame < s_Movies[list[waiting[best]]].uploadFrame)
				best = k;
		}
		const int w = waiting[best];
		waiting[best] = waiting[u];
		waiting[u] = w;
		Upload(list[w]);
	}

	// the leaders' next jobs (not while a picture waits for its upload): up to the clock, from the keyframe before it
	// when it is behind by more than SEEK_GAP or the clock went back (loop wrap, restart); without a decode thread
	// they run here: at most maxDecodes a frame, the nearest
	int decodes = 0;
	for (int j = 0; j < nLeaders; j++)
	{
		const int lead = leaders[j];
		Movie &l = s_Movies[list[lead]];
		if (!idle[lead] || l.picFrame == frame[lead] || (s_bNoWorker && decodes >= maxDecodes))
			continue;
		if (l.picFrame >= 0 && (l.changed || l.texFrame != l.picFrame))
			continue;
		const double target = Target(l);
		const bool seek = l.pictureTime < 0 || target < l.pictureTime || target - l.pictureTime > SEEK_GAP ||
		                  l.dec->IsFinished();
		l.pictureTime = target;
		decodes++;
		PostJob(list[lead], target, seek);
	}
}

void Shutdown()
{
	for (int i = 0; i < WORLDSCREEN_MAX; i++)
		WaitIdle(i);
	if (s_pWorker)
	{
		{
			std::lock_guard<std::mutex> l(s_pWorker->lock);
			s_pWorker->quit = true;
		}
		s_pWorker->wake.notify_all();
		for (std::thread &t : s_pWorker->threads)
		{
			if (t.joinable())
				t.join();
		}
		delete s_pWorker;
		s_pWorker = nullptr;
	}
	VideoAudio_Shutdown(); // game_playvideo's output too: HUD_Shutdown has stopped its video before
	s_bSoundAsked = s_bSoundAgain = s_bSoundNews = false;
}

void Frame(const float centers[][3], const bool active[], int count)
{
	s_iFrame++;
	const bool ready = SoundReady();

	// the screens that can be heard now
	float forward[3], right[3], up[3];
	gEngfuncs.pfnAngleVectors(v_angles, forward, right, up);
	const float master = VolumeCvar();
	float gainL[WORLDSCREEN_MAX] = {}, gainR[WORLDSCREEN_MAX] = {};
	bool any = false;
	for (int i = 0; i < count && i < WORLDSCREEN_MAX; i++)
	{
		Movie &m = s_Movies[i];
		if (!active[i] || !Active(m) || (m.flags & WSCREEN_FLAG_NOSOUND) || !m.dec->AudioRate())
		{
			m.audioSynced = false;
			continue;
		}
		bool ended;
		Position(m, ended);
		if (ended)
			continue;
		float g = m.volume / 10.0f * master;
		float l = g, r = g;
		if (!(m.flags & WSCREEN_FLAG_SOUND2D))
		{
			float d[3] = { centers[i][0] - v_origin[0], centers[i][1] - v_origin[1], centers[i][2] - v_origin[2] };
			const float dist = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
			const float fall = 1.0f - dist / (float)m.radius;
			if (fall <= 0)
			{
				m.audioSynced = false; // out of reach: not decoded, seeks when it comes back
				continue;
			}
			g *= fall;
			// left / right: the side of the view it is on (at most 60 % quieter on the far ear)
			const float pan = dist > 1.0f ? (d[0] * right[0] + d[1] * right[1] + d[2] * right[2]) / dist : 0.0f;
			l = g * (pan > 0 ? 1.0f - 0.6f * pan : 1.0f);
			r = g * (pan < 0 ? 1.0f + 0.6f * pan : 1.0f);
		}
		gainL[i] = l;
		gainR[i] = r;
		any = true;
	}

	if (!any)
		return;
	if (!ready)
	{
		AskForSound();
		return; // no sound until it is open; it then seeks to the clock (AUDIO_SLACK)
	}
	if (VideoAudio_IsLost(VIDEOAUDIO_SCREENS))
	{
		if (!s_bSoundAgain)
		{
			s_bSoundAgain = s_bSoundNews = true;
			worldscreen::DebugPrintf("worldscreen: the sound output is lost, opening it again\n");
			VideoAudio_Open(VIDEOAUDIO_SCREENS, MIX_RATE, true);
		}
		return;
	}

	const int queued = VideoAudio_Queued(VIDEOAUDIO_SCREENS);
	int n = (int)(MIX_RATE * MIX_AHEAD) - queued;
	if (n < 256)
		return;
	if (n > MIX_MAX)
		n = MIX_MAX;
	const double latency = (double)queued / MIX_RATE; // what is queued plays before this block

	static int mix[MIX_MAX * 2];
	memset(mix, 0, sizeof(int) * n * 2);
	static short in[(MIX_MAX * 4 + 16) * 2];
	for (int i = 0; i < count && i < WORLDSCREEN_MAX; i++)
	{
		if (gainL[i] <= 0 && gainR[i] <= 0)
			continue;
		Movie &m = s_Movies[i];
		const int rate = m.dec->AudioRate();
		bool ended;
		double t = Position(m, ended) + latency;
		if (m.duration > 0 && (m.flags & WSCREEN_FLAG_LOOP))
			t = fmod(t, m.duration);
		if (!m.audioSynced || fabs(m.dec->AudioPosition() - t) > AUDIO_SLACK)
		{
			m.dec->SeekAudio(t);
			m.audioSynced = true;
			m.audioSeeks++;
		}
		// the source frames for n output frames (nearest resampling)
		int need = (int)((double)n * rate / MIX_RATE + 0.5);
		if (need < 1)
			need = 1;
		if (need > MIX_MAX * 4)
			need = MIX_MAX * 4;
		int got = 0;
		while (got < need)
		{
			const int r = m.dec->ReadAudio(in + got * 2, need - got);
			if (r > 0)
			{
				got += r;
				continue;
			}
			if (!(m.flags & WSCREEN_FLAG_LOOP) || !m.dec->SeekAudio(0))
				break; // the end: the rest is silence
		}
		const int gl = (int)(gainL[i] * 256), gr = (int)(gainR[i] * 256);
		for (int k = 0; k < n; k++)
		{
			const int src = (int)((long long)k * need / n);
			if (src >= got)
				break;
			mix[k * 2] += (in[src * 2] * gl) >> 8;
			mix[k * 2 + 1] += (in[src * 2 + 1] * gr) >> 8;
		}
	}

	static short out[MIX_MAX * 2];
	for (int k = 0; k < n * 2; k++)
		out[k] = (short)(mix[k] > 32767 ? 32767 : (mix[k] < -32768 ? -32768 : mix[k]));
	VideoAudio_Queue(VIDEOAUDIO_SCREENS, out, n);
}

void PrintStatus()
{
	if (s_pWorker || s_bNoWorker)
		worldscreen::Printf("  movie decode: %s\n", s_pWorker ? "worker threads" : "main thread (no thread could start)");
	for (int i = 0; i < WORLDSCREEN_MAX; i++)
	{
		const Movie &m = s_Movies[i];
		if (!m.used)
			continue;
		bool ended;
		const double t = Position(m, ended);
		const int shown = wsgl::TextureSlot(i);
		char from[48] = "";
		if (shown != i)
			snprintf(from, sizeof(from), ", drawn with screen %d's texture", shown);
		worldscreen::Printf("  movie %d: %s %s at %.2f / %.2f s%s, picture %.2f s, %d pictures, %d seeks, sound %d seeks%s%s\n",
		    i, m.name, Active(m) ? "playing" : "stopped", t, m.duration, ended ? " (ended)" : "", m.pictureTime,
		    m.decodes, m.seeks, m.audioSeeks,
		    VideoAudio_State(VIDEOAUDIO_SCREENS) == VIDEOAUDIO_OPEN ? "" : " (no device open)", from);
	}
}
} // namespace wsvideo
