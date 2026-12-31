//========= SBO world screens: movies (docs/WORLD_SCREENS.md, "Movie screens") =========//
//
// A vgui_screen with "moviefilename" shows an Ogg Theora video from video/ on its rectangle or bound faces instead
// of a VGUI2 panel, for everyone who sees it, with its sound from the screen. The server sends the movie with the
// screen's DEFINE (name, flags, seconds since it started, volume, radius) and the start / stop as STATE; the clock
// is the client's time from that start, so every player (and one who joins later) sees the same frame.
//
// Per slot: the fullscreen player's decoder (video/video_decoder.cpp) on the file (loaded once per name, shared by
// the screens showing it). The picture is decoded only while a 3D view sees the screen (worldscreen.cpp calls
// UpdatePictures from WorldScreen_DrawWorld), on a worker thread, once for all screens showing the same file at the
// same frame; looked at again later, it seeks to the clock's position (keyframe index). The sound is decoded while the player is within the screen's radius and mixed by this file into one SDL2
// device of its own (video/video_audio.cpp): volume, linear falloff to the radius and left/right from the view.
//
// Plain C++ only (SBO world).
//==========================================================================================//

#ifndef SBO_WORLDSCREEN_VIDEO_H
#define SBO_WORLDSCREEN_VIDEO_H

namespace wsvideo
{
//! The slot shows movie (a name in video/). elapsed: seconds since it started (DEFINE). flags: WSCREEN_FLAG_*.
//! volume 0..10, radius in units. wide / tall: the picture size. False when the file is missing or no video (the
//! screen is then not shown; the console says why).
bool Define(int slot, const char *movie, float elapsed, int flags, int volume, int radius, int &wide, int &tall);
//! STATE: the screen's flags changed; becoming active starts the movie again from the beginning.
void SetFlags(int slot, int flags);
//! The slot is no movie screen any more (removed, new map).
void Remove(int slot);
void RemoveAll();
//! The slot shows a movie.
bool IsMovie(int slot);

//! WorldScreen_DrawWorld: the movie screens a 3D view sees, nearest first. Uploads the pictures decoded since the last
//! frame to their textures (also when a texture lost its picture: video mode change) and starts the next decodes
//! (screens showing the same file at the same frame share one; without a decode thread at most maxDecodes, the
//! nearest, run on the main thread). Once a frame per screen.
void UpdatePictures(const int *slots, int count, int maxDecodes);
//! HUD_Shutdown: stops the decode threads and the sound's (after Video_Shutdown).
void Shutdown();
//! WorldScreen_Frame, once a frame: the sound of every movie screen, from where it is (center).
void Frame(const float centers[][3], const bool active[], int count);

//! worldscreen_status: one line per movie screen.
void PrintStatus();
} // namespace wsvideo

#endif // SBO_WORLDSCREEN_VIDEO_H
